#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""spv_to_header.py <in.spv> <out.h> <SYMBOL> [comment]: a SPIR-V binary as a uint32_t array to include. The same input gives the same bytes on every system."""
import struct, sys

if len(sys.argv) < 4:
    sys.exit(__doc__)
src, out, symbol, note = sys.argv[1], sys.argv[2], sys.argv[3], " ".join(sys.argv[4:]) or "made by spv_to_header.py"
data = open(src, "rb").read()
if len(data) % 4 or len(data) < 20 or struct.unpack_from("<I", data)[0] != 0x07230203:
    sys.exit(src + ": not SPIR-V")
words = struct.unpack("<%dI" % (len(data) // 4), data)
lines = ["// " + note, "#pragma once", "#include <stdint.h>", "static const uint32_t %s[] = {" % symbol]
lines += ["    " + ",".join("0x%08x" % w for w in words[i:i + 8]) + "," for i in range(0, len(words), 8)]
with open(out, "w", encoding="utf-8", newline="\n") as f:
    f.write("\n".join(lines + ["};"]) + "\n")
print("%s: %d words" % (out, len(words)))
