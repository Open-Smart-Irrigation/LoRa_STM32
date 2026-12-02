#!/usr/bin/env python3
"""Structural check of the IM6 diagnostic image's startup path (review round 2,
finding 2). main.c and stm32l0xx_hw.c cannot be built on the host, so this reads
the sources. Under CHAMELEON_IM6_DIAG main() must take a dedicated startup that
never reads the saved EEPROM mode: no HW_Init (it runs EEPROM_Read_Config and the
mode-driven BSP_sensor_Init, which can switch 5 V on), no EEPROM access, and the
order switched-5V-off, watchdog armed, I2C opened, diag loop."""
import os
import re
import sys

PROJ = os.path.join(os.path.dirname(os.path.abspath(__file__)), "../STM32CubeExpansion_LRWAN/Projects/Multi/Applications/LoRa/"
        "DRAGINO-LRWAN(AT)/src/")


def read(name):
    with open(PROJ + name) as f:
        return f.read()


def func_body(src, name):
    m = re.search(r"\n(?:static\s+)?\w[\w\s\*]*\b" + name + r"\s*\([^)]*\)\s*\{", src)
    if not m:
        sys.exit("FAIL: function %s not found" % name)
    i = m.end()
    depth = 1
    while depth:
        c = src[i]
        depth += (c == "{") - (c == "}")
        i += 1
    return src[m.end():i - 1]


def strip_comments(s):
    s = re.sub(r"/\*.*?\*/", "", s, flags=re.S)
    return re.sub(r"//[^\n]*", "", s)


def diag_branch(body):
    """The text of main() compiled under CHAMELEON_IM6_DIAG: the #ifdef branch,
    and everything outside any #if."""
    out, stack = [], []
    for line in body.split("\n"):
        t = line.strip()
        if t.startswith("#if"):
            stack.append("diag" if "CHAMELEON_IM6_DIAG" in t and not t.startswith("#ifndef") else
                         "nodiag" if t.startswith("#ifndef") and "CHAMELEON_IM6_DIAG" in t else "other")
            continue
        if t.startswith("#else"):
            if stack and stack[-1] == "diag":
                stack[-1] = "nodiag"
            elif stack and stack[-1] == "nodiag":
                stack[-1] = "diag"
            continue
        if t.startswith("#endif"):
            stack.pop()
            continue
        if "nodiag" in stack:
            continue
        out.append(line)
    return strip_comments("\n".join(out))


def calls(text):
    return [m.group(1) for m in re.finditer(r"\b(\w+)\s*\(", text)]


def main():
    mainsrc = read("main.c")
    hwsrc = read("stm32l0xx_hw.c")
    path = calls(diag_branch(func_body(mainsrc, "main")))
    # main() ends the diag path at via_chameleon_im6_diag_main (never returns).
    assert "via_chameleon_im6_diag_main" in path, "main() never reaches the diag loop"
    path = path[:path.index("via_chameleon_im6_diag_main") + 1]
    diag_init = calls(strip_comments(func_body(hwsrc, "HW_DiagInit")))
    reach = path + diag_init

    forbidden = ["HW_Init", "EEPROM_Read_Config", "BSP_sensor_Init", "LORA_Init",
                 "Flash_copy_key_to_EEPROM", "new_firmware_update", "FLASH_program",
                 "FLASH_erase", "EEPROM_erase_one_page", "FLASH_program_on_addr",
                 "HW_AdcInit"]
    bad = [f for f in forbidden if f in reach]
    assert not bad, "diag startup reaches %s" % bad

    for need in ["HW_DiagInit", "iwdg_init", "via_chameleon_im6_diag_main"]:
        assert need in path, "main() diag path lacks %s" % need
    for need in ["HW_RTC_Init", "TraceInit", "pwr_control_IoInit"]:
        assert need in diag_init, "HW_DiagInit lacks %s" % need
    assert path.index("HW_DiagInit") < path.index("iwdg_init") < path.index("via_chameleon_im6_diag_main"), \
        "order must be HW_DiagInit (5 V off), iwdg_init, diag loop"
    # 5 V is switched off before anything is initialised that could hang.
    assert diag_init.index("pwr_control_IoInit") < diag_init.index("TraceInit"), \
        "switched 5 V must be off first"
    # The watchdog is armed without waiting for TIM21 captures.
    with open(os.path.join(PROJ, "../../../../../../Drivers/BSP/Components/iwdg/iwdg.c")) as f:
        wdg = calls(diag_branch(func_body(f.read(), "iwdg_init")))
    assert "GetLSIFrequency" not in wdg, "diag iwdg_init waits for TIM21"
    assert "HAL_IWDG_Init" in wdg, "diag iwdg_init does not arm the watchdog"
    # Register values print signed (0x01 can be negative).
    tr = func_body(read("bsp.c"), "chameleon_board_diag_try")
    assert "IM6 %s %lu %ld %lu" in tr, "diag register values must print signed"
    print("test_im6_diag_startup OK")


if __name__ == "__main__":
    main()
