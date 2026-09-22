# WATERMARK profile 3: measured temperature by default

Status: design approved 2026-09-22, not implemented.
Branch: `feature/watermark-profile3-temperature`, based on `feature/watermark-dual-prototype` (`b5aa5d7`).
Supersedes: the 24-byte profile 2 frame on FPort 10, which was never flashed to hardware.

## What changes

The dual-probe WATERMARK firmware acquires soil temperature from a DS18B20 instead of
compiling in a fixed 12.5 °C constant, reports MCU die temperature alongside it, and moves
to a 27-byte profile 3 frame on FPort 11. The constant survives only as the fallback when
no probe answers, and the payload now says which source was used.

Nine defects from the 2026-09-21 branch review land in the same pass, including the
watchdog hang that would otherwise reach the bench.

## Why the fixed constant had to go

Holding measured resistance constant and swapping only the temperature fed to the
IRROMETER equations, a fixed 12.5 °C against the true monthly soil temperature at
Reckenholz produces this error:

| R (Ω) | kPa at 12.5 °C | at 3.26 °C (Jan) | at 22.09 °C (Jul) | Jan error | Jul error |
|---|---|---|---|---|---|
| 3 000 | 16.7 | 14.7 | 19.5 | +14% | −14% |
| 9 000 | 43.1 | 33.9 | 52.9 | +27% | −19% |
| 12 700 | 61.9 | 48.2 | 76.7 | +28% | −19% |
| 28 000 | 151.9 | 115.0 | 193.3 | +32% | −21% |

Irrigation decisions on this fleet sit in the 20–80 kPa band, which is 3–13 kΩ. The
seasonal bias there exceeds the calibration error the whole bench programme exists to
chase. Monthly means come from `watermark/data/reckenholz-20cm-monthly-means.csv`;
the daily series behind them reproduces the committed 12.52107856556255 °C annual mean
across 3,653 days with no gaps.

## Temperature acquisition

Two independent reads run before the WATERMARK critical section, so neither executes with
interrupts masked.

**Soil temperature comes from a DS18B20 on PB3**, the stock slot-1 pin Dragino documents
for the LSN50 and the pin the OSI fleet already uses for `ext_temperature_c`. The slot is
selectable at compile time through `WM_DS18B20_SLOT` (default 1; slot 2 is PA9, slot 3 is
PA10). None of the three collide with PA0, PA1, PB12 or PB13.

The vendor driver `DS18B20_GetTemp_SkipRom` is used unmodified (the standing ruling to leave
vendor sources untouched holds), but it does **not** reliably reject either of its two known
failure artefacts, contrary to what this document originally claimed here. It retries three
times and returns a `3276.7` sentinel on failure, but:

- it handles a single 85.0 °C reading (the power-on reset value, the classic symptom of a
  conversion that never completed or of insufficient bus power) correctly, by retrying. It is
  the **second consecutive** 85.0 °C reading that it accepts: its `flag_ftem` reaches 2, the
  break it takes on that path skips the `read_status = 1` assignment, and `read_status` is left
  at the 0 that loop iteration's own top just reset it to, so 85.0 is returned as a valid
  reading.
- its scratchpad CRC check is not a safety property against a marginal or floating bus: the
  CRC is Dallas CRC-8 seeded at 0, so an all-zero scratchpad self-validates (CRC of eight zero
  bytes is 0x00) and 0.00 °C is returned as a valid reading.

`wm_ds18b20_to_centi_c` in `wm_core.c` rejects both exact values (`85.0f` and `0.0f`) itself,
in addition to the existing range/sentinel check. That closes both known artefacts but not the
category: a marginal bus could in principle still fabricate some other in-range, non-85/non-0
value that this function cannot distinguish from a real reading. That residual risk is not
software-closeable and belongs in the bench acceptance steps (`watermark/README.md`), not in
this function. A read costs about 770 ms of blocking `HAL_Delay`, worst case
2.3 s with retries, which fits inside the 28.3 s IWDG window (reload 4095, prescaler 256,
LSI near 37 kHz). At a 15-minute uplink interval that adds roughly 74 s of awake time per
day. The resulting current cost has not been measured and belongs in bench step 6 with the
rest of the power work; no battery-life claim is made here.

**Die temperature comes from ADC channel 18 with VREFINT**, computed as signed centi-degrees
from the factory `TEMPSENSOR_CAL1_ADDR` and `TEMPSENSOR_CAL2_ADDR` pair. The stock
`HW_GetTemperatureLevel()` is not reused because it returns `uint16_t` and cannot express a
sub-zero reading. `HAL_ADC_ConfigChannel` already sets `ADC_CCR_TSEN` and honours the 10 µs
sensor startup delay, so no register work is needed beyond the conversion.

Die temperature is never soil temperature. It measures the board inside an above-ground
enclosure. It is in the frame because the internal pull-up and pull-down are MOSFETs whose
resistance moves with die temperature and supply, and a one-time bench calibration at one
temperature will not hold in the field. Characterising that drift needs the measurement;
correcting for it does not happen in this change.

### Precedence

The value the IRROMETER equations consume is chosen in this order:

1. DS18B20 reading inside −55…125 °C, used as measured, decoded `temperature_source: 'probe'`
2. otherwise `WM_DEFAULT_TEMP_CENTI_C`, still 1250, decoded `'firmware_estimate'`
3. the decoder variable `soil_temperature_c`, decoded `'server_estimate'`, which fills the
   gap only when the firmware value is not a measurement

Status-byte codes 2, 1 and 0 map onto rows 1, 2 and "no usable value" respectively; the
decoder turns them into the `temperature_source` strings above, which already exist.

Rule 3 reverses today's behaviour, where the server variable overrides unconditionally.
Fitting a probe should retire a stale server estimate rather than be shadowed by it. An
operator who distrusts a probe fixes the probe; there is no override-the-measurement path.

## Payload: profile 3 on FPort 11, 27 bytes

FPort 10 is already spoken for by AQUASCOPE_LORAIN on the OSI edge, which accepts both
FPort 10 and legacy FPort 2. FPort 11 is unclaimed for an uplink decoder: 2 and 5 are LSN50
sensor and config, 12 and 13 are the STREGA Gen1 clock and ML3, 14 through 21 and 25 are the
STREGA scheduler. FPort 11 is also used on the OSI edge for a STREGA interval-config
**downlink** — a different device and the opposite direction from this firmware's uplink, so
there is no decoder collision and no change to this firmware is needed, but the inventory
above was incomplete without saying so.

| Bytes | Field |
|---|---|
| 0 | Protocol tag `0xA2` |
| 1 | Circuit profile `3` |
| 2–3 | Supply (VDDA) in mV, uint16 big-endian |
| 4–5 | Soil temperature, centi-°C, int16 big-endian, `-32768` unknown |
| 6–7 | Die temperature, centi-°C, int16 big-endian, `-32768` unknown |
| 8 | Status byte |
| 9–17 | Probe 1: flags, forward early, forward late, reverse early, reverse late |
| 18–26 | Probe 2, same layout |

All multi-byte words stay big-endian. Invalid ADC samples stay `0xFFFF`. At 27 bytes the
frame fits EU868 DR0, whose application payload limit is 51 bytes.

Bytes 2–3 carry no new cost: Dragino's `batteryLevel_mV` is already derived from VREFINT
against `VDDA_VREFINT_CAL`, so it is VDDA, which is exactly the quantity the pull-drift
work needs. A separate VDDA field would duplicate it.

### Status byte

| Bits | Meaning |
|---|---|
| 0–1 | Soil temperature source: 0 unknown, 1 firmware constant, 2 DS18B20 measured, 3 reserved |
| 2 | DS18B20 read attempted and yielded no valid value |
| 3 | Die temperature invalid |
| 4–7 | Reserved, must be zero |

Bit 2 cannot distinguish an absent probe from a broken one, because a missing presence
pulse looks the same either way. It reports what is known: a read was attempted and did
not produce a usable number.

### Per-probe flags

| Bit | Meaning |
|---|---|
| `0x01` | ADC error |
| `0x02` | Timing error |
| `0x04` | Unsettled |
| `0x08` | Setup or clock error |
| `0x10` | Charge imbalance (new) |
| `0x20` | Experimental circuit, always set |

`0x40 assumed temperature` leaves the per-probe flags. Temperature provenance is a property
of the frame, not of a probe, and it now lives in the status byte alone. The decoder rejects
any frame with `0x40` or `0x80` set on a probe.

## Module layout

Three files, each answerable in one sentence.

`wm_core.c` stays pure and host-testable: the acquisition state machine, the temperature
precedence selector, and packing. It gains `wm_select_temperature()` and a widened
`wm_pack()` signature that takes a `wm_temperature_t` rather than a bare `int16_t`.

`wm_temp.c` is new and owns both hardware temperature reads plus unit conversion. It
depends on `ds18b20.h` and the HAL, and holds no policy: precedence lives in `wm_core.c`
where it can be tested without a target.

`wm_stm32.c` keeps its single job, the ADC and GPIO excitation, and gains the interrupt
fence described below.

## Decoder

`watermark/decoder.js` accepts profile 3 on FPort 11 at 27 bytes and nothing else. Profile 2
is rejected by length and tag, the same way the older 11-byte single-probe packet already is.

Changes beyond the new layout:

- `data.protocol` reports `0xA2`. It currently reports `2`, which is the profile, not the
  protocol tag.
- A distinct `unsettled` status reports `resistance_forward_ohm` and `resistance_reverse_ohm`
  and suppresses only `tension_kpa`. Today `0x04` collapses into `invalid` and discards both
  resistances, which would turn the long-cable and wet-soil bench runs into a wall of
  `invalid` at exactly the moment the data is wanted.
- Fatal mask for tension becomes `0x1B`, which is ADC, timing, setup and charge imbalance.
  A charge-imbalance frame means the pulse timing itself is untrustworthy, so the sample
  is discarded rather than reported with a caveat.
- Short detection uses `||` to match open detection, which already does. The thresholds
  (`adc_forward <= 4`, `adc_reverse >= 4091`) only trip below roughly 60 Ω, so no legitimate
  saturated reading is at risk: at 550 Ω the forward code is 34 to 88 across the full
  25–65 kΩ pull range.
- `ok` and `ok_estimated_temperature` are separate statuses, so the edge can render the
  difference instead of hiding it behind a configuration flag.
- `die_temperature_c` joins the decoded output, and `temperature_source` gains `probe` as a
  reachable value for the first time. Calibration and bench-validation gates are unchanged:
  no tension without per-device pull values inside 25,000–65,000 Ω and an explicit
  `watermark_bench_validated`.

## Review findings absorbed

| Finding | Fix |
|---|---|
| Unbounded LSI capture spin in `iwdg.c:161` hangs before the watchdog can act | Cherry-pick the `iwdg.c` and `iwdg.h` hunks of `1ee0970` from `feature/chameleon-v1.7-switched-5v-soft-i2c`; port its source-scanning guard test into `watermark/tests/` |
| `WM_InitPins()` and the `cleanup:` idle do non-atomic read-modify-writes on `GPIOA->MODER` and `PUPDR` with interrupts enabled, while GPIOA carries the radio SPI pins | Fence both in the same critical section the acquisition already uses |
| A failed `wait_until(WM_PHASE_US)` truncates the forward phase while the reverse may run full length, leaving net DC across the electrodes | Mirror the reverse phase to the measured forward duration. A correctly mirrored truncation raises `WM_TIMING_ERROR` alone; `0x10` (`WM_CHARGE_IMBALANCE`) fires only when the two achieved phase lengths still differ by more than tolerance, e.g. a second fault during the reverse phase itself |
| `hadc.Init.LowPowerFrequencyMode` hardcoded to `DISABLE`, correct only at 32 MHz, and the guard that checks the clock covers only the WATERMARK path | Derive it from `HAL_RCC_GetPCLK1Freq()` at init |
| `data.protocol` reports the profile | Report `0xA2` |
| `0x04 unsettled` discards both resistance estimates | Own status, resistances retained |
| Short detection uses `&&` where open uses `||` | Symmetric `||` |
| FPort 10 collides with AQUASCOPE_LORAIN | FPort 11 |
| Fixed 12.5 °C soil temperature | This document |

## Verification

Every gate that is green on the base branch must stay green, and each must run against the
integrated source under `STM32CubeExpansion_LRWAN/.../src`, not only the package copy under
`watermark/firmware`.

```sh
A='STM32CubeExpansion_LRWAN/Projects/Multi/Applications/LoRa/DRAGINO-LRWAN(AT)'
gcc -std=c99 -Wall -Wextra -Werror -I"$A/inc" "$A/src/wm_core.c" watermark/tests/test_core.c -o build/test_core
./build/test_core
node watermark/tests/test_decoder.js
python3 watermark/tools/check_arm.py . --cc arm-none-eabi-gcc --out build/arm
(cd watermark && sha256sum -c SHA256SUMS)
```

New coverage required before the change is considered done:

- `test_core.c`: the 27-byte layout with a golden frame, the status byte encoding, every
  row of the precedence table, the charge-imbalance path where only the forward wait fails,
  and DS18B20 sentinel rejection.
- `test_decoder.js`: profile 3 acceptance and profile 2 rejection, the `unsettled` status
  retaining resistances, override precedence against a measured value, symmetric short
  detection, status-byte reserved-bit rejection, and the die-temperature field.
- `test_iwdg_guard.c` ported into `watermark/tests/`, wired into the documented check block.
- `check_arm.py` gains `ds18b20.c` and `wm_temp.c` as translation units.

Package hygiene: regenerate `dragino-watermark.patch` against the pinned upstream
`b87de798f7b224888cf01b03631ba40cd691e193`, verify it applies forward on a clean clone and
reverses on an integrated one, keep `watermark/firmware/*` byte-identical to the integrated
copies, and regenerate `SHA256SUMS`. `integrate.py` needs anchors for the DS18B20 include,
the die-temperature helper and the `LowPowerFrequencyMode` change.

Documentation to rewrite for the new wiring, payload and temperature model:
`README-watermark.md`, `watermark/README.md`, `watermark/VALIDATION.txt`,
`watermark-integration-validation.txt`.

## Out of scope

No pull-compensation curve. The die temperature and supply voltage go into the frame so the
drift can be measured; deriving a correction without bench data would break the same
discipline the calibration gates currently enforce.

No reconciliation of the two test harnesses beyond the ported iwdg guard. This branch uses
the WATERMARK package's runner; `feature/chameleon-v1.7-switched-5v-soft-i2c` uses a
`tests/Makefile` with fourteen native suites. Merging them is separate work.

No board modifications, and no change to the probe wiring: probe 1 stays PA0 and PB12,
probe 2 stays PA1 and PB13.

## Hardware questions this does not answer

The premise remains unverified: whether an STM32L0 ADC reads a real divided voltage while
the pin is a digital input with an internal pull enabled. RM0376 §9.3.12 prescribes analog
mode, which disables the pulls. Bench gate 2 in `watermark/README.md` settles it in minutes
with no probe attached, and it should run before any of the rest. If it fails, the fallback
is one 10 kΩ 0.1% resistor per channel at the screw terminals, which is a wired-in component
rather than a board change and would also remove the pull-drift problem entirely.

The DS18B20 terminal position on the v2.3a board needs the same treatment the rest of this
package gives board evidence: verified against the physical unit, not inferred from the
published v2.3 schematic.
