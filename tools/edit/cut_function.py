#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Cuts real code out of a real source, so that a test can include it. No copy that goes stale.

    cut_function.py <source> <out.inc> --function NAME [--function NAME ...]
    cut_function.py <source> <out.inc> --between "start text" "end text" [--between ...]

--function finds the definition of a C or C++ function by its name and takes it to its closing brace (comments and strings are
understood). --between takes from the first text up to, not including, the second. Pieces are written in the order given, each with a
#line, so that a compiler message or a debugger points at the real source. A name or text that is missing or not unique is an error.
"""
import argparse, os, re, sys

COMMENT = r"//[^\n]*|/\*.*?\*/"
QUOTED = r"""(["'])(?:\\.|(?!\1)[^\\\n])*\1"""
NOT_CODE = re.compile(COMMENT + "|" + QUOTED, re.S)


def blank(text):
    """the text with comments and strings blanked, every character in its place"""
    return NOT_CODE.sub(lambda m: re.sub(r"[^\n]", " ", m.group()), text)


def closing(text, at, pair="{}"):
    """the place after the bracket that closes the one at `at`"""
    depth = 0
    for i in range(at, len(text)):
        if text[i] == pair[0]:
            depth += 1
        elif text[i] == pair[1]:
            depth -= 1
            if not depth:
                return i + 1
    raise ValueError("no closing bracket")


def find_function(text, plain, name):
    """(start, end) of a function's definition"""
    found = []
    for m in re.finditer(r"(?<![\w.>])%s\s*\(" % re.escape(name), plain):
        after = closing(plain, m.end() - 1, "()")
        tail = re.match(r"\s*(?:const|noexcept|override|final|->[^{;]*|\s)*\s*(:[^{;]*)?\{", plain[after:])
        if not tail:
            continue
        end = closing(plain, after + tail.end() - 1)
        start = max(plain.rfind(c, 0, m.start()) for c in ";}#") + 1        # after the last statement, block or directive
        if plain[:start].endswith("#"):
            start = plain.find("\n", start) + 1
        while text[start].isspace():
            start += 1
        found.append((start, end))
    if len(found) != 1:
        raise SystemExit("%s: %d definitions found, one expected" % (name, len(found)))
    return found[0]


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("source"), p.add_argument("out")
    class Piece(argparse.Action):                             # (both options into one list, in the order given)
        def __call__(self, parser, space, values, option=None):
            space.pieces = (getattr(space, "pieces", None) or []) + [values if isinstance(values, list) else [values]]
    p.add_argument("--function", action=Piece, metavar="NAME"), p.add_argument("--between", action=Piece, nargs=2, metavar=("START", "END"))
    a = p.parse_args()
    if not getattr(a, "pieces", None):
        p.error("nothing to cut")
    text = open(a.source, encoding="utf-8", newline="").read().replace("\r\n", "\n")
    plain, pieces = blank(text), []
    for what in a.pieces:
        if len(what) == 1:
            pieces.append(find_function(text, plain, what[0]))
            continue
        first, last = what
        if text.count(first) != 1:
            sys.exit("%r: %d places, one expected" % (first[:80], text.count(first)))
        start = text.index(first)
        end = text.find(last, start + len(first))
        if end < 0:
            sys.exit("%r: not found after the start" % last[:80])
        pieces.append((start, end))
    with open(a.out, "w", encoding="utf-8", newline="\n") as f:
        for start, end in pieces:
            f.write('#line %d "%s"\n%s\n' % (text.count("\n", 0, start) + 1, os.path.basename(a.source), text[start:end].rstrip()))
    print("%s: %d pieces, %d lines" % (a.out, len(pieces), sum(text.count("\n", s, e) + 1 for s, e in pieces)))


if __name__ == "__main__":
    main()
