#!/usr/bin/env python3
"""Writes the cat rig (CatRig.lrig, the labelling of Waymond's frames that the cat painter redraws)
into the sketch as C, so the egg carries it in its own flash and an Arduino build needs nothing else.

    python3 standalone/tools/make_rig_data.py [CatRig.lrig] [out.c]

The bytes go in one string literal (three-digit octal escapes for anything not printable), which
compilers read far faster than an array of numbers.
"""
import pathlib
import sys

here = pathlib.Path(__file__).resolve().parent
src = pathlib.Path(sys.argv[1]) if len(sys.argv) > 1 else here.parents[1] / "ios/Lunagotchi/Cat/CatRig.lrig"
out = pathlib.Path(sys.argv[2]) if len(sys.argv) > 2 else here.parent / "catwalk_egg/src/art/cat_rig_data.c"
data = src.read_bytes()

# Printable characters as themselves; every escape is three octal digits, so a digit after one is
# its own character.
safe = set(range(0x20, 0x7F)) - set(b"\\\"?")
lines = []
row = []
width = 0
for byte in data:
    piece = chr(byte) if byte in safe else "\\%03o" % byte
    row.append(piece)
    width += len(piece)
    if width >= 120:
        lines.append('"' + "".join(row) + '"')
        row, width = [], 0
if row:
    lines.append('"' + "".join(row) + '"')

text = f"""// cat_rig_data.c: written by standalone/tools/make_rig_data.py from CatRig.lrig. Do not edit.
// The cat rig: Waymond's 20 clips, every pixel labelled by part, which the cat painter (catpaint.c)
// redraws as any cat the menu rolls.
#include "cat_rig_data.h"

const size_t cat_rig_len = {len(data)};
__attribute__((aligned(8))) const uint8_t cat_rig[{len(data)}] =
""" + "\n".join(lines) + ";\n"
out.write_text(text)
print(f"{out}: {len(data)} bytes, {len(text)} characters")
