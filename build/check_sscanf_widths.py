#!/usr/bin/env python3
"""Fail if any tiny_sscanf call in at.c writes more bytes than its destination holds.

On Cortex-M0+ a 32-bit store to a non-word-aligned address HardFaults. Under
arm-none-eabi-gcc -Os, `uint8_t x; tiny_sscanf(p, "%d", &x)` puts x at an odd
stack offset, so the command HardFaults, prints nothing, and the IWDG resets
the node 10-40 s later. Keil/ARMCC happened to place these bytes in aligned
slots, which is why stock Dragino firmware never showed it. This check pins
the fix: every conversion's length modifier must match the destination size.
"""
import re
import sys
from pathlib import Path

AT_C = Path(__file__).resolve().parent.parent / \
    "STM32CubeExpansion_LRWAN/Projects/Multi/Applications/LoRa/DRAGINO-LRWAN(AT)/src/at.c"
SIZE = {"uint8_t": 1, "int8_t": 1, "char": 1, "bool": 1, "uint16_t": 2, "int16_t": 2,
        "short": 2, "uint32_t": 4, "int32_t": 4, "int": 4, "long": 4, "unsigned": 4, "float": 4}
WRITES = {"hh": 1, "h": 2, "l": 4, "ll": 8, None: 4}

src = AT_C.read_text(encoding="latin1")
bad, checked = [], 0
for f in re.finditer(r"\nATEerror_t\s+(\w+)\s*\([^)]*\)\s*\{(.*?)\n\}", src, re.S):
    name, body = f.group(1), f.group(2)
    decls = {}
    for d in re.finditer(r"^\s*((?:unsigned\s+)?(?:uint8_t|int8_t|uint16_t|int16_t|uint32_t|"
                         r"int32_t|int|long|short|char|bool|float|unsigned))\s+([^;]+);", body, re.M):
        for v in d.group(2).split(","):
            m = re.match(r"\s*(\w+)\s*(\[)?", v)
            if m:
                decls[m.group(1)] = (d.group(1).split()[-1], bool(m.group(2)))
    for c in re.finditer(r'tiny_sscanf\s*\(\s*\w+\s*,\s*"([^"]*)"\s*,([^;]*?)\)\s*(?:!=|==)', body):
        args = [a.strip() for a in c.group(2).split(",")]
        specs = [s for s in re.finditer(r"%(\*?)(hh|h|ll|l)?([diuxXsc])", c.group(1)) if not s.group(1)]
        for s, arg in zip(specs, args):
            var = re.sub(r"[&\s]|\[.*", "", arg)
            if s.group(3) in "sc" or var not in decls or decls[var][1]:
                continue
            checked += 1
            have, want = WRITES[s.group(2)], SIZE.get(decls[var][0])
            if want is None or have != want:
                bad.append(f"{name}: '{s.group(0)}' writes {have} B into {decls[var][0]} {var}")

if bad:
    print("tiny_sscanf destination-width mismatch (HardFaults on Cortex-M0+ under GCC):")
    print("\n".join("  " + b for b in bad))
    sys.exit(1)
print(f"sscanf widths OK: {checked} destinations checked")
