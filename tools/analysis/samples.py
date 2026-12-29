#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Names the samples of a run (examples/sampler/) from the program's own symbols: which functions the threads were in.

    samples.py <samples.txt> <program.elf> [--top N] [--place N] [--thread REGEX] [--strip "ns::,other::"]

The ELF must be the very one that ran, with its symbols (the unstripped one from the link): another build's gives wrong names.
For each place and thread: the functions it was in (self), then the functions it was in or had been called from (with callers). "(system)" is
a system library. The file: "# place <n>", then lines "<count> <thread> 0x<offset of the instruction> 0x<of its caller> ... | <outermost callers>".
"""
import argparse, bisect, collections, mmap, re, shutil, struct, subprocess, sys


def functions(path):
    """(starts, ends, names, base) of the functions, by address; base: where __executable_start is"""
    with open(path, "rb") as f:
        m = mmap.mmap(f.fileno(), 0, access=mmap.ACCESS_READ)
    if m[:4] != b"\x7fELF" or m[4] != 2:
        sys.exit(path + ": not a 64-bit ELF")
    shoff, = struct.unpack_from("<Q", m, 40)
    size, count = struct.unpack_from("<HH", m, 58)
    sections = [struct.unpack_from("<IIQQQQIIQQ", m, shoff + i * size) for i in range(count)]
    table = next((s for s in sections if s[1] == 2), None)
    if not table:
        sys.exit(path + ": no symbol table. Is it the stripped one?")
    strings, base, found = sections[table[6]][4], 0, []
    for name, info, _, shndx, value, length in struct.iter_unpack("<IBBHQQ", m[table[4]:table[4] + table[5]]):
        if info & 15 == 2 and shndx:
            found.append((value, length, name))
        elif name and info & 15 in (0, 1) and m[strings + name:strings + name + 19] == b"__executable_start\0":
            base = value
    found.sort()
    starts, ends, names = [], [], []
    for value, length, name in found:
        if starts and starts[-1] == value:
            continue
        o = strings + name
        starts.append(value), ends.append(value + length), names.append(m[o:m.find(b"\0", o)].decode("utf-8", "replace"))
    return starts, ends, names, base


def demangled(names, strip=()):
    """{name: a short readable one}: no template arguments, no parameters"""
    tool = next((t for t in (shutil.which(x) for x in ("llvm-cxxfilt", "c++filt", "llvm-cxxfilt-18")) if t), None)
    clean = [re.sub(r"\.(llvm|cold|part|isra|constprop)[.\w]*$", "", n) for n in names]
    out = subprocess.run([tool], input="\n".join(clean), capture_output=True, text=True).stdout.split("\n") if tool else clean

    def short(s):
        for x in ("(anonymous namespace)::",) + tuple(strip):
            s = s.replace(x, "")
        while (t := re.sub(r"<[^<>]*>", "", s)) != s:
            s = t
        return re.sub(r"\(.*", "", s)[:90]
    return {n: short(o) or n for n, o in zip(names, out)}


class Names:
    """offsets -> names"""
    def __init__(self, elf, strip=()):
        self.starts, self.ends, self.names, self.base = functions(elf)
        self.strip, self.short = strip, {}

    def raw(self, at):
        if at == 0:
            return None
        if at == 0xffffffff:
            return "(system)"
        at += self.base
        i = bisect.bisect_right(self.starts, at) - 1
        return self.names[i] if i >= 0 and at < max(self.ends[i], self.starts[i] + 1) else "(?)"

    def learn(self, offsets):
        self.short = demangled(sorted({n for n in map(self.raw, offsets) if n and n[0] != "("}), self.strip)

    def of(self, at):
        n = self.raw(at)
        return self.short.get(n, n) if n else None


def lines(path):
    """(place, thread, count, [offsets from the instruction outwards], [outermost ones])"""
    place = 0
    for l in open(path, encoding="utf-8", errors="replace"):
        if l.startswith("#"):
            place = int(l.split()[-1])
        elif l[:1].isdigit():
            near, _, far = l.partition("|")
            w = near.split()
            if len(w) >= 3:
                yield place, w[1], int(w[0]), [int(x, 16) for x in w[2:]], [int(x, 16) for x in far.split()]


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("samples"), p.add_argument("elf"), p.add_argument("--top", type=int, default=25), p.add_argument("--place", type=int)
    p.add_argument("--thread", default=""), p.add_argument("--strip", default="")
    a = p.parse_args()
    rows = collections.OrderedDict()
    for place, thread, n, near, far in lines(a.samples):
        if (a.place is None or a.place == place) and re.search(a.thread, thread):
            rows.setdefault((place, thread), []).append((n, near + far))
    names = Names(a.elf, tuple(x for x in a.strip.split(",") if x))
    names.learn({x for r in rows.values() for _, c in r for x in c})
    for (place, thread), r in rows.items():
        total = sum(n for n, _ in r) or 1
        own, every = collections.Counter(), collections.Counter()
        for n, chain in r:
            chain = [c for c in map(names.of, chain) if c]
            if chain:
                own[chain[0]] += n
            for c in set(chain):
                every[c] += n
        print("\n==== place %d, %s: %d samples\n  self:" % (place, thread, total))
        for f, n in own.most_common(a.top):
            print("  %6.2f %%  %s" % (100 * n / total, f))
        print("  with callers:")
        for f, n in every.most_common(a.top):
            if n > own[f]:
                print("  %6.2f %%  %s" % (100 * n / total, f))


if __name__ == "__main__":
    main()
