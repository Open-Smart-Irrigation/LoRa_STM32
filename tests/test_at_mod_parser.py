#!/usr/bin/env python3
"""Catch AT+MOD parsing overwriting memory beyond its one-byte destination.

Use the production format string and real tiny_sscanf. Aligned host storage
makes the overwrite observable without requiring an ARM HardFault emulator.
"""
import json
import re
import subprocess
import tempfile
from pathlib import Path

root = Path(__file__).resolve().parent.parent
app = root / "STM32CubeExpansion_LRWAN/Projects/Multi/Applications/LoRa/DRAGINO-LRWAN(AT)"
source = (app / "src/at.c").read_text()
body = re.search(r"ATEerror_t at_MOD_set\([^)]*\)\s*\{(.*?)\n\}", source, re.S)
assert body, "at_MOD_set not found"
fmt = re.search(r'tiny_sscanf\(param,\s*"([^"]+)",\s*&workmode\)', body[1])
assert fmt, "AT+MOD parser call not found"
c = r'''#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "tiny_sscanf.h"
int main(void) {
    union { uint32_t alignment; unsigned char bytes[16]; } memory;
    memset(memory.bytes, 0xA5, sizeof memory.bytes);
    if (tiny_sscanf("3", FORMAT, memory.bytes + 4) != 1 || memory.bytes[4] != 3) {
        fputs("FAIL: AT+MOD failed to parse mode 3\n", stderr);
        return 1;
    }
    for (unsigned i = 0; i < sizeof memory.bytes; ++i) {
        if (i != 4 && memory.bytes[i] != 0xA5) {
            fprintf(stderr, "FAIL: AT+MOD overwrote adjacent byte %u\n", i);
            return 1;
        }
    }
    puts("PASS: AT+MOD parses 3 without overwriting adjacent memory");
    return 0;
}
'''.replace("FORMAT", json.dumps(fmt[1]))
with tempfile.TemporaryDirectory(prefix="at-mod-parser-") as temp:
    fixture = Path(temp) / "test.c"
    exe = Path(temp) / "test"
    fixture.write_text(c)
    subprocess.run(["cc", "-O0", "-D__va_list=va_list", "-I" + str(app / "inc"), str(fixture),
                    str(app / "src/tiny_sscanf.c"), "-o", str(exe)], check=True)
    raise SystemExit(subprocess.run([str(exe)]).returncode)
