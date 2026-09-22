# WATERMARK dual-probe firmware experiment

This branch integrates the two-probe WATERMARK prototype into the existing Dragino application. It targets EU868 and the OSI-documented LSN50 v2.3a board, using PA0/PB12 and PA1/PB13. Soil temperature comes from a DS18B20 on PB3 by default; the estimated 12.5 °C Reckenholz constant is the fallback for when no probe answers, not the design.

**Experimental source only.** ADC operation with internal pulls enabled, electrical accuracy, sensor isolation and charge balance need bench validation. DS18B20 accuracy and MCU die-temperature accuracy are also unverified on hardware. The decoder withholds soil-water-tension values until per-device calibration and bench acceptance are configured. No linked or hardware-tested WATERMARK binary is included. The inherited `.hex` folders contain upstream images, not this WATERMARK firmware.

See [the complete WATERMARK guide](watermark/README.md) for wiring, limitations, payload, calibration and acceptance checks. [Decoder](watermark/decoder.js), [validation record](watermark/VALIDATION.txt), [tests](watermark/tests), and [temperature provenance](watermark/data/temperature-provenance.json) are included.

## Build this branch

The source integration is already applied. Open the existing project at:

```text
STM32CubeExpansion_LRWAN/Projects/Multi/Applications/LoRa/DRAGINO-LRWAN(AT)/MDK-ARM/STM32L072CZ-Nucleo/Lora.uvprojx
```

It selects `REGION_EU868` and `USE_WATERMARK`. Keep `DEBUG` disabled: its GPIOs conflict with these probes. The original Keil project expects ARM Compiler 5.06 and the STM32L0 device pack. Full linking and on-device testing remain pending.

The canonical integrated driver is in that application's `src/wm_core.c`, `src/wm_stm32.c`, `src/wm_temp.c` and corresponding headers in `inc/`. The `watermark/` directory preserves the exact portable prototype package and its checksums. Its integration script and patch target a **clean upstream** checkout at `b87de798f7b224888cf01b03631ba40cd691e193`; do not run either on this already-integrated branch. The OSI base `ee1ac626d1747d76d3dc110319e3242f40c7784d` already includes the battery-reporting fix supplied by the portable patch.

**The portable package under `watermark/` now carries this branch's watchdog fix.** Clean upstream's `GetLSIFrequency()` in `iwdg.c` spins unbounded on `while(uwCaptureNumber != 2){}` waiting for the LSI capture interrupt. If that interrupt never fires, the loop never exits, and the node hangs before the independent watchdog can reset it: the hang happens upstream of `iwdg_init()` ever arming the IWDG. This branch fixes that in commit `89b0308` (`fix: bound watchdog LSI startup wait`), which adds a 100 ms timeout and an LSI fallback frequency, cherry-picked from `1ee0970` on `feature/chameleon-v1.7-switched-5v-soft-i2c`. The package targets exactly one pinned upstream commit, so that fix applies directly against it: both `integrate.py` and `dragino-watermark.patch` now touch `iwdg.c`/`iwdg.h`, and integrating from the `watermark/` package produces `iwdg.c`/`iwdg.h` byte-identical to this branch's integrated source.

With that fix in place, the IWDG times out at about 28.3 s (prescaler 256, reload 4095, LSI ≈ 37 kHz). Both the console and uplink paths depend on the same 18 s software `IWDGRefreshTimer`, serviced from the main loop, and both can be delayed by the same longest blocking operation: the DS18B20 read, up to 2.3 s. `AT+GETSENSORVALUE` (`BSP_sensor_Read` in `bsp.c`) returns at line 131, before it ever reaches the stock `IWDG_Refresh()` call at line 163, so the console path has no explicit refresh of its own; its worst case is about 20.3 s, leaving roughly 8 s of margin. The uplink path's `Send()` in `main.c` calls `IWDG_Refresh()` immediately after that same read, right before transmitting, so it is no tighter than the console path, not looser. Check this margin before adding any more blocking work to `AT+GETSENSORVALUE`.

## Check this branch

From the repository root:

```sh
mkdir -p /tmp/osi-watermark-check
APP='STM32CubeExpansion_LRWAN/Projects/Multi/Applications/LoRa/DRAGINO-LRWAN(AT)'
gcc -std=c99 -Wall -Wextra -Werror -I"$APP/inc" "$APP/src/wm_core.c" watermark/tests/test_core.c -o /tmp/osi-watermark-check/test_core
/tmp/osi-watermark-check/test_core
gcc -std=c99 -Wall -Wextra -Werror watermark/tests/test_iwdg_guard.c -o /tmp/osi-watermark-check/test_iwdg_guard
/tmp/osi-watermark-check/test_iwdg_guard
node watermark/tests/test_decoder.js
python3 watermark/tools/check_arm.py . --cc arm-none-eabi-gcc --out /tmp/osi-watermark-check/arm
(cd watermark && sha256sum -c SHA256SUMS)
```

The host C tests exercise the integrated driver core; the `test_iwdg_guard` check scans `iwdg.c`/`iwdg.h` for the bounded-capture guard rather than compiling against a target; the JavaScript tests exercise the supplied decoder. The ARM check compiles ten affected translation units (`wm_core.c`, `wm_stm32.c`, `wm_temp.c`, `main.c`, `bsp.c`, `stm32l0xx_hw.c`, `vcom.c`, `debug.c`, `ds18b20.c`, `iwdg.c`), not a complete firmware link. See [the repository verification record](watermark-integration-validation.txt).
