#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""What is in an ARM64 module, before you write a line of a lifter. (docs/03 and docs/04)

    elf_census.py <module.elf> [...] [--imports] [--decode] [--json out.json]
    elf_census.py <image.bin> --raw --base 0x80000000 [--code START:END]     a flat image of your own dump, addresses in hex

Counts instructions by group, everything that needs care in a translation (atomics, pointer authentication, system registers, exclusive
pairs, dot products, half floats, SVE), direct and indirect calls, jump tables, and the functions known from symbols, unwind data and call
targets. --decode asks capstone, if it is installed, which words it cannot name. --imports groups imported symbols by their first names:
that list is the work list for the host (docs/05). Needs only Python.
"""
import argparse, collections, json, mmap, re, shutil, struct, subprocess, sys

SYSREG = {0x5E82: "TPIDR_EL0", 0x5E83: "TPIDRRO_EL0", 0x5F02: "CNTVCT_EL0", 0x5F01: "CNTPCT_EL0", 0x5F00: "CNTFRQ_EL0", 0x5A20: "FPCR", 0x5A21: "FPSR",
          0x5A10: "NZCV", 0x5807: "DCZID_EL0", 0x5801: "CTR_EL0"}
HINT = {0: "nop", 1: "yield", 2: "wfe", 3: "wfi", 4: "sev", 5: "sevl"}
MEANS = [
    ("LSE atomic", "one host atomic for each; do not turn them into load + store"),
    ("CAS", "compare-and-swap forms: one host cmpxchg"),
    ("exclusive pair", "LDXR/STXR loops: compare-and-swap on the value read, or find the loop and use one host atomic"),
    ("RCpc load", "LDAPR/LDAPUR: an ordinary load on x86"),
    ("pointer auth", "sign and check become moves; returns with authentication are returns"),
    ("SVE", "scalable vectors: is this path taken on the console? Look for the feature test before you translate it"),
    ("half float", "FP16 arithmetic: needs F16C and care with rounding"),
    ("dot product", "SDOT/UDOT: no host instruction before AVX-VNNI on Zen 2, write it out"),
    ("svc", "supervisor calls in the module: SDK code that talks to the kernel. Replace the functions around them"),
]


def group(w):
    k = w >> 25 & 15
    if w >> 16 == 0:
        return "zero or udf"
    if k in (8, 9):
        return "data, immediate"
    if k in (10, 11):
        return "branch and system"
    if k & 5 == 4:
        return "load and store"
    if k & 7 == 5:
        return "data, register"
    if k & 7 == 7:
        return "float and vector"
    return "SVE" if k == 2 else "SME" if k == 0 and w >> 31 else "unallocated"


def special(w):
    """names of what needs care in this word"""
    if w & 0x3F000000 == 0x08000000:
        o2, o1, hi = w >> 23 & 1, w >> 21 & 1, w >> 31
        return "CAS" if o2 and o1 or (o1 and not hi) else "acquire/release" if o2 else "exclusive pair"
    if w & 0x3F200C00 == 0x38200000:
        return "RCpc load" if w & 0x3FFFFC00 == 0x38BFC000 else "LSE atomic"
    if w & 0x3F200C00 == 0x19000000:
        return "RCpc load"
    if w & 0xFFFFF01F == 0xD503201F:
        n = w >> 5 & 127
        return HINT.get(n) or ("bti" if n in (32, 34, 36, 38) else "pointer auth" if 7 <= n <= 31 else "hint")
    if w & 0xFFFF8000 == 0xDAC10000 or w in (0xD65F0BFF, 0xD65F0FFF) or w & 0xFEDFF800 == 0xD61F0800 or w & 0xFF200400 == 0xF8200400:
        return "pointer auth"
    if w & 0xFFFFF01F == 0xD503301F:
        return {2: "clrex", 4: "dsb", 5: "dmb", 6: "isb"}.get(w >> 5 & 7, "barrier")
    if w & 0xFFD00000 == 0xD5100000:
        r = w >> 5 & 0x7FFF
        return ("mrs " if w >> 21 & 1 else "msr ") + SYSREG.get(r, "S%d_%d_C%d_C%d_%d" % (2 + (r >> 14), r >> 11 & 7, r >> 7 & 15, r >> 3 & 15, r & 7))
    if w & 0xFFFFFFE0 == 0xD50B7420:
        return "dc zva"
    if w & 0xFFE0001F == 0xD4000001:
        return "svc"
    if w & 0xFFE0001F == 0xD4200000:
        return "brk"
    if w & 0x9F20FC00 == 0x0E009400 or w & 0x9F00F400 == 0x0F00E000:
        return "dot product"
    if w & 0xFFFF0C00 in (0x4E280800, 0x5E280800) or w & 0xFFE08C00 == 0x5E000000:
        return "crypto"
    if w & 0x7FE0E000 == 0x1AC04000:
        return "crc32"
    if w & 0x5F200000 == 0x1E200000 and w >> 22 & 3 == 3 or w & 0x9F60C400 == 0x0E400400:
        return "half float"
    return None


def is_table(words, i):
    """a BR that looks like a switch: an address made from a table load a few instructions before"""
    reg, load, add = words[i] >> 5 & 31, False, False
    for w in words[max(0, i - 12):i][::-1]:
        if w & 0x7F200000 == 0x0B000000 or w & 0x7FE00000 == 0x0B200000:       # ADD (shifted or extended register)
            add |= w & 31 == reg
        if w & 0x3B200C00 == 0x38200800 and w >> 22 & 3 or w & 0x3B000000 == 0x39000000 and w >> 22 & 3:   # a load, indexed or with an offset
            load = True
        if load and add:
            return True
    return False


class Module:
    def __init__(self, path, raw=False, base=0, code=None):
        with open(path, "rb") as f:
            m = self.m = mmap.mmap(f.fileno(), 0, access=mmap.ACCESS_READ)
        self.funcs, self.unwind, self.needs, self.relocs = set(), set(), [], 0
        if raw:
            a, b = code or (base, base + len(m))
            self.code = [(a, m[a - base:b - base])]
            return
        if m[:4] != b"\x7fELF" or m[4] != 2:
            sys.exit(path + ": not a 64-bit ELF (a flat image: --raw --base)")
        if struct.unpack_from("<H", m, 18)[0] != 183:
            sys.exit(path + ": not ARM64")
        phoff, shoff = struct.unpack_from("<QQ", m, 32)
        phsize, phnum, shsize, shnum = struct.unpack_from("<HHHH", m, 54)
        seg = [struct.unpack_from("<IIQQQQQQ", m, phoff + i * phsize) for i in range(phnum)]
        sec = [struct.unpack_from("<IIQQQQIIQQ", m, shoff + i * shsize) for i in range(shnum)] if shoff else []
        self.code = [(s[3], m[s[2]:s[2] + s[5]]) for s in seg if s[0] == 1 and s[1] & 1] or [(s[3], m[s[4]:s[4] + s[5]]) for s in sec if s[1] == 1 and s[2] & 4]
        for s in sec:
            if s[1] in (2, 11):
                strings = sec[s[6]][4]
                for name, info, _, shndx, value, size in struct.iter_unpack("<IBBHQQ", m[s[4]:s[4] + s[5]]):
                    if shndx and info & 15 == 2:
                        self.funcs.add(value)
                    elif not shndx and name and s[1] == 11:
                        self.needs.append(m[strings + name:m.find(b"\0", strings + name)].decode("utf-8", "replace"))
            elif s[1] == 4:
                self.relocs += s[5] // 24
        for s in seg:                       # (the unwind table's index: sorted function starts)
            if s[0] == 0x6474E550 and m[s[2]] == 1 and m[s[2] + 1] == 0x1B and m[s[2] + 2] == 3 and m[s[2] + 3] == 0x3B:
                n, = struct.unpack_from("<I", m, s[2] + 8)
                for i in range(n):
                    self.unwind.add(s[3] + struct.unpack_from("<i", m, s[2] + 12 + i * 8)[0])


def census(mod):
    r = dict(instructions=0, groups=collections.Counter(), special=collections.Counter(), flow=collections.Counter())
    calls, distinct = set(), collections.Counter()
    for base, data in mod.code:
        words = struct.unpack("<%dI" % (len(data) // 4), data[:len(data) & ~3])
        lo, hi = base, base + len(words) * 4
        distinct.update(words)
        for i, w in enumerate(words):
            if w & 0xFC000000 == 0x94000000:
                t = base + i * 4 + ((w & 0x3FFFFFF) - ((w & 0x2000000) << 1)) * 4
                r["flow"]["direct calls"] += 1
                if lo <= t < hi:
                    calls.add(t)
            elif w & 0xFFDFFC1F == 0xD61F0000 or w & 0xFEDFF800 == 0xD61F0800:       # BR, BLR and their forms with authentication
                if w >> 21 & 1:
                    r["flow"]["indirect calls"] += 1
                elif w >> 5 & 31 in (16, 17) and any(x & 0x9F00001F == 0x90000010 for x in words[max(0, i - 4):i]):
                    r["flow"]["import stubs"] += 1
                else:
                    r["flow"]["jump tables, by their look" if is_table(words, i) else "other indirect jumps"] += 1
            elif w & 0xFFFFFC1F == 0xD65F0000 or w in (0xD65F0BFF, 0xD65F0FFF):
                r["flow"]["returns"] += 1
    for w, n in distinct.items():
        r["instructions"] += n
        r["groups"][group(w)] += n
        s = special(w)
        if s:
            r["special"][s] += n
    r["functions"] = {"symbols": len(mod.funcs), "unwind table": len(mod.unwind), "call targets": len(calls), "all together": len(mod.funcs | mod.unwind | calls)}
    r["distinct words"], r["relocations"] = len(distinct), mod.relocs
    return r, distinct


def undecoded(distinct):
    try:
        import capstone
    except ImportError:
        return None
    md = capstone.Cs(capstone.CS_ARCH_ARM64, capstone.CS_MODE_ARM)
    out = collections.Counter()
    for w, n in distinct.items():
        if w >> 16 and not next(md.disasm_lite(struct.pack("<I", w), 0), None):
            out["%s  %08x" % (group(w), w & 0xFFE0FC00)] += n
    return out


def families(names):
    tool = next((t for t in ("llvm-cxxfilt", "c++filt", "llvm-cxxfilt-18") if shutil.which(t)), None)
    if tool:
        names = subprocess.run([tool], input="\n".join(names), capture_output=True, text=True).stdout.split("\n")
    out = collections.Counter()
    for n in names:
        n = re.sub(r"^(?:vtable|typeinfo|typeinfo name|VTT|guard variable) for ", "", n)
        parts = re.sub(r"[(<].*", "", n).split("::")
        out["::".join(parts[:2]) if len(parts) > 2 else parts[0] if len(parts) > 1 else "(plain C) " + (re.match(r"_*[a-z]+|.", n) or [""])[0] if n else ""] += 1
    out.pop("", 0)
    return out


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("modules", nargs="+"), p.add_argument("--raw", action="store_true"), p.add_argument("--base", type=lambda s: int(s, 16), default=0)
    p.add_argument("--code"), p.add_argument("--imports", action="store_true"), p.add_argument("--decode", action="store_true"), p.add_argument("--json")
    a = p.parse_args()
    out = {}
    for path in a.modules:
        code = tuple(int(x, 16) for x in a.code.split(":")) if a.code else None
        mod = Module(path, a.raw, a.base, code)
        r, distinct = census(mod)
        out[path] = r
        print("\n== %s: %d instructions, %d distinct words, %d relocations" % (path, r["instructions"], r["distinct words"], r["relocations"]))
        for title in ("functions", "groups", "flow", "special"):
            rows = r[title].items() if title == "functions" else r[title].most_common()
            print("  " + title + ":")
            for k, n in rows:
                print("    %-32s %10d%s" % (k, n, "   %5.2f %%" % (100 * n / max(r["instructions"], 1)) if title == "groups" else ""))
        notes = [(k, t) for k, t in MEANS if r["special"].get(k) or r["groups"].get(k)]
        if notes:
            print("  what that means:")
            for k, t in notes:
                print("    %-16s %s" % (k, t))
        if a.decode:
            u = undecoded(distinct)
            if u is None:
                print("  (--decode: capstone is not installed: pip install capstone)")
            else:
                print("  words capstone cannot name: %d of %d kinds" % (sum(u.values()), len(u)))
                for k, n in u.most_common(20):
                    print("    %10d  %s" % (n, k))
        if a.imports:
            print("  imported symbols: %d" % len(mod.needs))
            for k, n in families(sorted(mod.needs)).most_common(40):
                print("    %6d  %s" % (n, k))
    if a.json:
        json.dump(out, open(a.json, "w", encoding="utf-8"), indent=1)


if __name__ == "__main__":
    main()
