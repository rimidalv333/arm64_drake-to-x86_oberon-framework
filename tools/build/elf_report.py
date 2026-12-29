#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Looks at a linked 64-bit ELF before anybody copies it to a console. Only Python, no binutils.

    elf_report.py <file.elf> [--bss-limit MB] [--tls-align N] [--tls-size KB] [--imports list.txt] [--write-imports list.txt] [--top N]

Prints segments and sections with their sizes, the zero-filled memory (.bss), thread-local storage and the imported symbols.
Fails (exit 1) when
  - zero-filled data is over --bss-limit (default 176 MB: it comes out of the console's small *flexible* memory at load time),
  - a TLS segment asks for more than --tls-align (default 32: the loader refuses more),
  - the TLS block of a thread is over --tls-size (default 64 KB: every guest thread carries one),
  - a symbol is imported that is not in the --imports list of the last good build.
--top N names the largest symbols of .bss, .data and .text: where to look when a limit is hit.
"""
import argparse, collections, mmap, struct, sys

SHT = {1: "bits", 2: "symtab", 3: "strtab", 4: "rela", 6: "dynamic", 7: "note", 8: "nobits", 11: "dynsym", 14: "init", 15: "fini"}


class Elf:
    def __init__(self, path):
        with open(path, "rb") as f:
            self.m = m = mmap.mmap(f.fileno(), 0, access=mmap.ACCESS_READ)
        if m[:4] != b"\x7fELF" or m[4] != 2 or m[5] != 1:
            sys.exit(path + ": not a 64-bit little-endian ELF")
        self.machine, = struct.unpack_from("<H", m, 18)
        phoff, shoff = struct.unpack_from("<QQ", m, 32)
        phsize, phnum, shsize, shnum, shstr = struct.unpack_from("<HHHHH", m, 54)
        self.segments = [struct.unpack_from("<IIQQQQQQ", m, phoff + i * phsize) for i in range(phnum)]
        raw = [struct.unpack_from("<IIQQQQIIQQ", m, shoff + i * shsize) for i in range(shnum)]
        names = raw[shstr][4] if raw and shstr < len(raw) else 0
        self.sections = [(self.text(names + s[0]),) + s[1:] for s in raw]

    def text(self, at):
        return self.m[at:self.m.find(b"\0", at)].decode("utf-8", "replace")

    def symbols(self, kind=2):
        """(name, value, size, type, section index) of the symbol table (2) or the dynamic one (11)"""
        for s in self.sections:
            if s[1] == kind and s[5]:
                strings = self.sections[s[6]][4]
                for name, info, _, shndx, value, size in struct.iter_unpack("<IBBHQQ", self.m[s[4]:s[4] + s[5]]):
                    yield self.text(strings + name) if name else "", value, size, info & 15, shndx


def mb(n):
    return "%.1f MB" % (n / 1048576) if n >= 1048576 else "%.1f KB" % (n / 1024) if n >= 1024 else "%d B" % n


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("elf"), p.add_argument("--bss-limit", type=float, default=176), p.add_argument("--tls-align", type=int, default=32)
    p.add_argument("--tls-size", type=float, default=64), p.add_argument("--imports"), p.add_argument("--write-imports"), p.add_argument("--top", type=int, default=0)
    a = p.parse_args()
    e, bad = Elf(a.elf), []
    print("%s: machine %s, %d sections" % (a.elf, {62: "x86-64", 183: "AArch64"}.get(e.machine, e.machine), len(e.sections)))
    for s in e.sections:
        if s[5] and s[2] & 2:       # (allocated)
            print("  %-22s %-11s %10s" % (s[0][:22], SHT.get(s[1], "%#x" % s[1]), mb(s[5])))
    bss = sum(max(0, x[6] - x[5]) for x in e.segments if x[0] == 1) or sum(s[5] for s in e.sections if s[1] == 8 and s[2] & 2 and not s[2] & 0x400)
    print("zero-filled at load: %s (limit %g MB)" % (mb(bss), a.bss_limit))
    if bss > a.bss_limit * 1048576:
        bad.append("zero-filled data %s is over %g MB: the console may refuse to load the title" % (mb(bss), a.bss_limit))
    for x in e.segments:
        if x[0] == 7:
            print("thread-local: %s a thread, %d of it with values, alignment %d" % (mb(x[6]), x[5], x[7]))
            if x[7] > a.tls_align:
                bad.append("thread-local alignment %d, the loader takes at most %d" % (x[7], a.tls_align))
            if x[6] > a.tls_size * 1024:
                bad.append("thread-local block %s, over %g KB: every thread carries it" % (mb(x[6]), a.tls_size))
    dyn = {n for n, _, _, _, shndx in e.symbols(11) if n and not shndx}
    used = dyn or {n for n, _, _, _, shndx in e.symbols(2) if n and not shndx}
    print("imported symbols: %d" % len(used))
    if a.imports:
        known = {l.strip() for l in open(a.imports, encoding="utf-8") if l.strip()}
        new = sorted(used - known)
        if new:
            bad.append("%d new imports: %s" % (len(new), ", ".join(new[:12])))
        gone = sorted(known - used)
        if gone:
            print("no longer imported: %d (%s)" % (len(gone), ", ".join(gone[:6])))
    if a.write_imports:
        open(a.write_imports, "w", encoding="utf-8", newline="\n").write("".join(n + "\n" for n in sorted(used)))
    if a.top:
        by = collections.defaultdict(list)
        for n, _, size, kind, shndx in e.symbols(2):
            if size and kind in (1, 2, 6) and 0 < shndx < len(e.sections):
                by[e.sections[shndx][0]].append((size, n))
        for sec in sorted(by, key=lambda k: -sum(x[0] for x in by[k]))[:4]:
            print("largest in", sec)
            for size, n in sorted(by[sec], reverse=True)[:a.top]:
                print("  %10s  %s" % (mb(size), n[:100]))
    for b in bad:
        print("FAILED:", b)
    sys.exit(bool(bad))


if __name__ == "__main__":
    main()
