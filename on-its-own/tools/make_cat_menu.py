#!/usr/bin/env python3
"""Writes the cat menu (CatMenu.json: every coat, pattern, marking, eye and bow tie a hatched cat can
be rolled from, and how often each comes up) into the sketch as C++ tables for cat_roller.cpp.

    python3 standalone/tools/make_cat_menu.py [CatMenu.json] [out.h]
"""
import json
import pathlib
import sys

here = pathlib.Path(__file__).resolve().parent
src = pathlib.Path(sys.argv[1]) if len(sys.argv) > 1 else here.parents[1] / "ios/Lunagotchi/Cat/CatMenu.json"
out = pathlib.Path(sys.argv[2]) if len(sys.argv) > 2 else here.parent / "catwalk_egg/src/core/cat_menu_data.h"
m = json.loads(src.read_text())
assert m["v"] == 1, "a cat menu this script doesn't know"


def q(s):
    return "nullptr" if s is None else json.dumps(s)


def rgb(c):
    return "{%d, %d, %d}" % tuple(c)


def tones(ts):
    return "{" + ", ".join(rgb(t) for t in ts) + "}"


marks, choices, slots, coat_marks, coats, patterns = [], [], [], [], [], []
for p in m["patterns"]:
    coat_first = len(coats)
    for c in p["coats"]:
        coats.append("{%s, %d}" % (q(c["id"]), c["weight"]))
    cm_first = len(coat_marks)
    for coat, ss in p["marks"].items():
        slot_first = len(slots)
        for s in ss:
            if "fixed" in s:
                first = len(marks)
                for name, colour in s["fixed"]:
                    marks.append("{%s, %s}" % (q(name), q(colour)))
                slots.append("{nullptr, %d, %d}" % (first, len(s["fixed"])))
            else:
                ch_first = len(choices)
                for ch in s["choices"]:
                    first = len(marks)
                    for name, colour in ch["marks"]:
                        marks.append("{%s, %s}" % (q(name), q(colour)))
                    choices.append("{%s, %d, %d, %d}" % (q(ch["id"]), ch["weight"], first, len(ch["marks"])))
                slots.append("{%s, %d, %d}" % (q(s["group"]), ch_first, len(s["choices"])))
        coat_marks.append("{%s, %d, %d}" % (q(coat), slot_first, len(ss)))
    patterns.append("{%s, %d, %d, %d, %d, %d, %s, %s, %s}" % (
        q(p["id"]), p["weight"], coat_first, len(p["coats"]), cm_first, len(p["marks"]),
        "true" if p["seeded"] else "false", q(p["ears"]), q(p.get("eyes"))))


def table(kind, name, rows):
    return "constexpr %s %s[] = {\n%s\n};\n" % (kind, name, "\n".join("    %s," % r for r in rows))


def weighted(name, rows, ints):
    return table("WeightedInt" if ints else "Weighted", name,
                 ["{%s, %d}" % (r["id"] if ints else q(r["id"]), r["weight"]) for r in rows])


too_close = [(colour, eye) for colour, eyes in m["eyes_too_close"].items() for eye in eyes]
d = m["defaults"]
text = "\n".join([
    "// cat_menu_data.h: written by standalone/tools/make_cat_menu.py from CatMenu.json. Do not edit.",
    "// The cat menu, for cat_roller.cpp only (its tables are defined here).",
    "#pragma once",
    "",
    '#include "cat_roller.h"',
    "",
    "namespace luna {",
    "namespace menu {",
    "",
    table("Mark", "kMarks", marks),
    table("Choice", "kChoices", choices),
    table("Slot", "kSlots", slots),
    table("CoatMarks", "kCoatMarks", coat_marks),
    table("Weighted", "kCoats", coats),
    table("Pattern", "kPatterns", patterns),
    "constexpr int kSeedMin = %d, kSeedMax = %d;\n" % tuple(m["seeds"]),
    weighted("kEyeStyles", m["eye_styles"], False),
    weighted("kBodies", m["bodies"], True),
    weighted("kTails", m["tails"], True),
    weighted("kTailTrims", m["tail_trims"], True),
    "constexpr const char* kOddEyes[2] = {%s, %s};\nconstexpr const char* kOddEyesCoat = %s;\n" % (
        q(m["odd_eyes"]["eyes"][0]), q(m["odd_eyes"]["eyes"][1]), q(m["odd_eyes"]["coat"])),
    table("const char*", "kFaceMarkings", [q(f) for f in m["face_markings"]]),
    table("Colour", "kColours", ["{%s, %s, %s}" % (q(k), tones(v["tones"]), rgb(v["line"])) for k, v in m["colours"].items()]),
    table("Eye", "kEyes", ["{%s, %s}" % (q(e["id"]), tones(e["tones"])) for e in m["eyes"]]),
    table("TooClose", "kTooClose", ["{%s, %s}" % (q(c), q(e)) for c, e in too_close]),
    table("Bow", "kBows", ["{%s, %s}" % (q(b["id"]), tones(b["tones"])) for b in m["bows"]]),
    table("Trio", "kEars", ["{%s, %s}" % (q(k), tones(v)) for k, v in m["ears"].items()]),
    table("Trio", "kNoses", ["{%s, %s}" % (q(k), tones(v)) for k, v in m["noses"].items()]),
    "constexpr uint8_t kPupil[3] = %s;\nconstexpr uint8_t kWhiskers[3] = %s;\nconstexpr uint8_t kNoseShine[2][3] = %s;\n" % (
        rgb(d["pupil"]), rgb(d["whiskers"]), tones(d["nose_shine"])),
    "}  // namespace menu",
    "}  // namespace luna",
    "",
])
out.write_text(text)
print(f"{out}: {len(m['patterns'])} patterns, {len(marks)} markings, {len(m['bows'])} bow ties")
