# WATERMARK dual-probe firmware experiment

This branch integrates the two-probe WATERMARK prototype into the existing Dragino application. It targets EU868 and the OSI-documented LSN50 v2.3a board, using PA0/PB12 and PA1/PB13. The default estimated soil temperature is 12.5 °C, based on Reckenholz 20 cm observations for 2016–2025.

**Experimental source only.** ADC operation with internal pulls enabled, electrical accuracy, sensor isolation and charge balance need bench validation. The decoder withholds soil-water-tension values until per-device calibration and bench acceptance are configured. No linked or hardware-tested WATERMARK binary is included. The inherited `.hex` folders contain upstream images, not this WATERMARK firmware.

See [the complete WATERMARK guide](watermark/README.md) for wiring, limitations, payload, calibration and acceptance checks. [Decoder](watermark/decoder.js), [validation record](watermark/VALIDATION.txt), [tests](watermark/tests), and [temperature provenance](watermark/data/temperature-provenance.json) are included.

## Build this branch

The source integration is already applied. Open the existing project at:

```text
STM32CubeExpansion_LRWAN/Projects/Multi/Applications/LoRa/DRAGINO-LRWAN(AT)/MDK-ARM/STM32L072CZ-Nucleo/Lora.uvprojx
```

It selects `REGION_EU868` and `USE_WATERMARK`. Keep `DEBUG` disabled: its GPIOs conflict with these probes. The original Keil project expects ARM Compiler 5.06 and the STM32L0 device pack. Full linking and on-device testing remain pending.

The canonical integrated driver is in that application's `src/wm_core.c`, `src/wm_stm32.c` and corresponding headers in `inc/`. The `watermark/` directory preserves the exact portable prototype package and its checksums. Its integration script and patch target a **clean upstream** checkout at `b87de798f7b224888cf01b03631ba40cd691e193`; do not run either on this already-integrated branch. The OSI base `ee1ac626d1747d76d3dc110319e3242f40c7784d` already includes the battery-reporting fix supplied by the portable patch.

## Check this branch

From the repository root:

```sh
mkdir -p /tmp/osi-watermark-check
APP='STM32CubeExpansion_LRWAN/Projects/Multi/Applications/LoRa/DRAGINO-LRWAN(AT)'
gcc -std=c99 -Wall -Wextra -Werror -I"$APP/inc" "$APP/src/wm_core.c" watermark/tests/test_core.c -o /tmp/osi-watermark-check/test_core
/tmp/osi-watermark-check/test_core
node watermark/tests/test_decoder.js
python3 watermark/tools/check_arm.py . --cc arm-none-eabi-gcc --out /tmp/osi-watermark-check/arm
(cd watermark && sha256sum -c SHA256SUMS)
```

The host C tests exercise the integrated driver core; the JavaScript tests exercise the supplied decoder. The ARM check compiles seven affected translation units, not a complete firmware link. See [the repository verification record](watermark-integration-validation.txt).
