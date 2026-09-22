# WATERMARK profile 3 temperature Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Replace the compiled-in 12.5 °C soil temperature with a DS18B20 measurement, add MCU die temperature for internal-pull drift work, and move to a 27-byte profile 3 frame on FPort 11.

**Architecture:** Pure logic (unit conversion, temperature precedence, acquisition state machine, packing) lives in `wm_core.c` and is tested on the host with gcc. Hardware glue (DS18B20 vendor driver, ADC channel 18 + VREFINT) lives in a new `wm_temp.c` that holds no policy. `wm_stm32.c` keeps its single job, the GPIO/ADC excitation. The decoder mirrors the frame in JavaScript and is tested with node.

**Tech Stack:** C99 for STM32L072CZ (Cortex-M0+), ST HAL, Dragino LSN50 application, vendored `ds18b20.c`; JavaScript decoder for ChirpStack/TTN; gcc + node + arm-none-eabi-gcc + python3 for verification. No build system beyond the Keil project and the package's own scripts.

**Spec:** `docs/superpowers/specs/2026-09-22-watermark-profile3-temperature-design.md`

## Global Constants

Copy these values verbatim; several tasks depend on them agreeing.

| Name | Value |
|---|---|
| `WM_PORT` | `11u` (was 10) |
| `WM_PROFILE` | `3u` (was 2) |
| `WM_PAYLOAD_BYTES` | `27u` (was 24) |
| `WM_PROTOCOL` | `0xA2u` (unchanged) |
| `WM_SENSOR_COUNT` | `2u` (unchanged) |
| `WM_INVALID_ADC` | `0xFFFFu` (unchanged) |
| `WM_UNKNOWN_TEMP_CENTI_C` | `(-32768)` (unchanged) |
| `WM_DEFAULT_TEMP_CENTI_C` | `1250` (unchanged; now a fallback, not the only source) |
| `WM_PHASE_US` | `100u` (unchanged) |
| `WM_PHASE_TOLERANCE_US` | `5u` (new) |
| `WM_DS18B20_SLOT` | `1u` (new; 1 = PB3, 2 = PA9, 3 = PA10) |
| Probe flags | `0x01` ADC, `0x02` timing, `0x04` unsettled, `0x08` setup, `0x10` charge imbalance, `0x20` experimental |
| Probe flag mask | `0x3F`; a frame with `0x40` or `0x80` set on a probe is rejected |
| Fatal-for-tension mask | `0x1B` (ADC, timing, setup, charge imbalance) |
| Status source codes | `0` unknown, `1` firmware constant, `2` DS18B20 measured |
| Status bits | `0x03` source mask, `0x04` probe read failed, `0x08` die invalid, `0xF0` reserved must be zero |

`WM_ASSUMED_TEMPERATURE` (`0x40`) is **deleted**. Any reference to it left in the tree is a bug.

Verification commands, run from the worktree root, all four must stay green:

```sh
A='STM32CubeExpansion_LRWAN/Projects/Multi/Applications/LoRa/DRAGINO-LRWAN(AT)'
mkdir -p build
gcc -std=c99 -Wall -Wextra -Werror -I"$A/inc" "$A/src/wm_core.c" watermark/tests/test_core.c -o build/test_core && ./build/test_core
node watermark/tests/test_decoder.js
python3 watermark/tools/check_arm.py . --cc arm-none-eabi-gcc --out build/arm
(cd watermark && sha256sum -c SHA256SUMS)
```

The `watermark/firmware/*.c` and `*.h` files are a mirror of the integrated copies under
`$A/src` and `$A/inc`. **Edit the integrated copy, then copy it over the mirror**, never the
other way. Task 9 regenerates `SHA256SUMS`; until then `sha256sum -c` is expected to fail on
any file you touched, and that is the only gate allowed to be red mid-plan.

---

### Task 1: Bound the watchdog LSI capture wait

Independent of everything else. Do it first so it cannot be dropped.

**Files:**
- Modify: `STM32CubeExpansion_LRWAN/Drivers/BSP/Components/iwdg/iwdg.c`
- Modify: `STM32CubeExpansion_LRWAN/Drivers/BSP/Components/iwdg/iwdg.h`
- Create: `watermark/tests/test_iwdg_guard.c`

**Interfaces:**
- Consumes: nothing
- Produces: nothing other tasks reference

- [ ] **Step 1: Read the reference fix**

```bash
git show 1ee09709f8b6a645b9ccffeb40f5a5354ec11ad1 -- \
  'STM32CubeExpansion_LRWAN/Drivers/BSP/Components/iwdg/iwdg.c' \
  'STM32CubeExpansion_LRWAN/Drivers/BSP/Components/iwdg/iwdg.h'
git show 1ee09709f8b6a645b9ccffeb40f5a5354ec11ad1:tests/test_iwdg_guard.c > /tmp/test_iwdg_guard_ref.c
```

- [ ] **Step 2: Apply the source fix**

In `iwdg.c`, add `#include "timeServer.h"` after `#include "iwdg.h"`, add these defines beside the other private defines:

```c
#define LSI_FALLBACK_HZ          37000U
#define LSI_CAPTURE_TIMEOUT_MS   100U
```

add `static uint32_t GetLSIFrequency(void);` to the private prototypes, and replace the
capture spin:

```c
  /* Wait until the TIM21 get 2 LSI edges */
  uint32_t captureStart = TimerGetCurrentTime();
  while(uwCaptureNumber != 2U)
  {
    if(TimerGetElapsedTime(captureStart) >= LSI_CAPTURE_TIMEOUT_MS)
    {
      HAL_TIM_IC_Stop_IT(&Input_Handle, TIM_CHANNEL_1);
      HAL_TIM_IC_DeInit(&Input_Handle);
      uwCaptureNumber = 0U;
      return LSI_FALLBACK_HZ;
    }
  }
```

In `iwdg.h`, delete the line `static uint32_t GetLSIFrequency(void);` (a static prototype in a
header is what forced the hard error).

- [ ] **Step 3: Port the guard test**

Copy `/tmp/test_iwdg_guard_ref.c` to `watermark/tests/test_iwdg_guard.c`. It is a
source-scanning test that reads `iwdg.c`/`iwdg.h` from one of two path prefixes. Adjust the
`prefixes[]` array so the first entry is `"STM32CubeExpansion_LRWAN/Drivers/BSP/Components/iwdg/"`
(run from the worktree root) and keep the `"../"`-prefixed entry as the fallback. Change
nothing else.

- [ ] **Step 4: Build and run the guard test**

```bash
gcc -std=c99 -Wall -Wextra -Werror watermark/tests/test_iwdg_guard.c -o build/test_iwdg_guard
./build/test_iwdg_guard
```

Expected: PASS. If it fails, the source edit in Step 2 does not match what the test scans for —
re-read the reference commit rather than loosening the test.

- [ ] **Step 5: Confirm the ARM compile still passes**

```bash
python3 watermark/tools/check_arm.py . --cc arm-none-eabi-gcc --out build/arm
```

Expected: `PASS: 7 target translation units`.

- [ ] **Step 6: Commit**

```bash
git add 'STM32CubeExpansion_LRWAN/Drivers/BSP/Components/iwdg/' watermark/tests/test_iwdg_guard.c
git commit -m "fix: bound watchdog LSI startup wait

Cherry-picks the source fix from 1ee0970 on the chameleon branch. The
unbounded spin hangs before the IWDG can act, so it must not reach a
bench or field build."
```

---

### Task 2: Temperature types and pure conversions in wm_core

**Files:**
- Modify: `STM32CubeExpansion_LRWAN/Projects/Multi/Applications/LoRa/DRAGINO-LRWAN(AT)/inc/wm_core.h`
- Modify: `STM32CubeExpansion_LRWAN/Projects/Multi/Applications/LoRa/DRAGINO-LRWAN(AT)/src/wm_core.c`
- Test: `watermark/tests/test_core.c`

**Interfaces:**
- Consumes: nothing
- Produces: `wm_temperature_t`, `wm_ds18b20_to_centi_c()`, `wm_die_to_centi_c()`,
  `wm_select_temperature()`, and the constants in Global Constants. Tasks 4, 5 and 7 use these.

- [ ] **Step 1: Write the failing tests**

Append to `watermark/tests/test_core.c`, inside `main()`, before the final `puts`:

```c
    /* DS18B20 float to centi-degree conversion, including the 3276.7 sentinel */
    assert(wm_ds18b20_to_centi_c(12.5f) == 1250);
    assert(wm_ds18b20_to_centi_c(-0.0625f) == -6);
    assert(wm_ds18b20_to_centi_c(25.0625f) == 2506);
    assert(wm_ds18b20_to_centi_c(-55.0f) == -5500);
    assert(wm_ds18b20_to_centi_c(125.0f) == 12500);
    assert(wm_ds18b20_to_centi_c(3276.7f) == WM_UNKNOWN_TEMP_CENTI_C);
    assert(wm_ds18b20_to_centi_c(125.1f) == WM_UNKNOWN_TEMP_CENTI_C);
    assert(wm_ds18b20_to_centi_c(-55.1f) == WM_UNKNOWN_TEMP_CENTI_C);

    /* Die temperature from raw counts; vrefint_cal 1655, ts_cal 680/900 */
    assert(wm_die_to_centi_c(680, 1655, 1655, 680, 900) == 3000);
    assert(wm_die_to_centi_c(900, 1655, 1655, 680, 900) == 13000);
    assert(wm_die_to_centi_c(592, 1655, 1655, 680, 900) == -1000);
    assert(wm_die_to_centi_c(680, 0, 1655, 680, 900) == WM_UNKNOWN_TEMP_CENTI_C);
    assert(wm_die_to_centi_c(680, 1655, 1655, 700, 700) == WM_UNKNOWN_TEMP_CENTI_C);
    assert(wm_die_to_centi_c(1200, 1655, 1655, 680, 900) == WM_UNKNOWN_TEMP_CENTI_C);
    /* Raw registers out of their physical envelope must be rejected before
     * they reach a multiply, not silently converted. */
    assert(wm_die_to_centi_c(680, 1, 1655, 680, 900) == WM_UNKNOWN_TEMP_CENTI_C);
    assert(wm_die_to_centi_c(680, 65535, 1655, 680, 900) == WM_UNKNOWN_TEMP_CENTI_C);
    assert(wm_die_to_centi_c(5000, 1655, 1655, 680, 900) == WM_UNKNOWN_TEMP_CENTI_C);
    /* A real supply of 2.61 V still converts, and moves the right way: the
     * same raw code as TS_CAL1 at a lower VDDA means a lower true temperature. */
    assert(wm_die_to_centi_c(680, 1900, 1655, 680, 900) == -1000);

    /* Precedence: a probe reading wins and sets source 2 */
    {
        wm_temperature_t t;
        wm_select_temperature(&t, 1873, 2345, 1);
        assert(t.soil_centi_c == 1873);
        assert(t.die_centi_c == 2345);
        assert((t.status & WM_STATUS_SOURCE_MASK) == WM_STATUS_SOURCE_PROBE);
        assert(!(t.status & WM_STATUS_PROBE_FAILED));
        assert(!(t.status & WM_STATUS_DIE_INVALID));
        assert(!(t.status & WM_STATUS_RESERVED_MASK));

        /* Probe attempted, no valid value: fall back to the constant and say so */
        wm_select_temperature(&t, WM_UNKNOWN_TEMP_CENTI_C, 2345, 1);
        assert(t.soil_centi_c == WM_DEFAULT_TEMP_CENTI_C);
        assert((t.status & WM_STATUS_SOURCE_MASK) == WM_STATUS_SOURCE_CONSTANT);
        assert(t.status & WM_STATUS_PROBE_FAILED);

        /* Probe not attempted: constant, but no failure claim */
        wm_select_temperature(&t, WM_UNKNOWN_TEMP_CENTI_C, 2345, 0);
        assert((t.status & WM_STATUS_SOURCE_MASK) == WM_STATUS_SOURCE_CONSTANT);
        assert(!(t.status & WM_STATUS_PROBE_FAILED));

        /* Die temperature invalid is reported independently of the soil source */
        wm_select_temperature(&t, 1873, WM_UNKNOWN_TEMP_CENTI_C, 1);
        assert(t.die_centi_c == WM_UNKNOWN_TEMP_CENTI_C);
        assert(t.status & WM_STATUS_DIE_INVALID);
        assert((t.status & WM_STATUS_SOURCE_MASK) == WM_STATUS_SOURCE_PROBE);
    }
```

- [ ] **Step 2: Run to verify it fails**

```bash
A='STM32CubeExpansion_LRWAN/Projects/Multi/Applications/LoRa/DRAGINO-LRWAN(AT)'
gcc -std=c99 -Wall -Wextra -Werror -I"$A/inc" "$A/src/wm_core.c" watermark/tests/test_core.c -o build/test_core
```

Expected: FAIL to compile, `implicit declaration of function 'wm_ds18b20_to_centi_c'` and
`unknown type name 'wm_temperature_t'`.

- [ ] **Step 3: Update the header**

In `inc/wm_core.h`: change `WM_PORT` to `11u`, `WM_PROFILE` to `3u`, `WM_PAYLOAD_BYTES` to
`27u`. Delete `#define WM_ASSUMED_TEMPERATURE 0x40u`. Add after `WM_SETUP_ERROR`:

```c
#define WM_CHARGE_IMBALANCE 0x10u
```

Keep `WM_EXPERIMENTAL 0x20u`. Add after `WM_PHASE_US`:

```c
#define WM_PHASE_TOLERANCE_US 5u

/* Frame status byte. Temperature provenance is a property of the frame, not of
 * a probe, so it lives here rather than in the per-probe flags. */
#define WM_STATUS_SOURCE_MASK     0x03u
#define WM_STATUS_SOURCE_UNKNOWN  0x00u
#define WM_STATUS_SOURCE_CONSTANT 0x01u
#define WM_STATUS_SOURCE_PROBE    0x02u
#define WM_STATUS_PROBE_FAILED    0x04u
#define WM_STATUS_DIE_INVALID     0x08u
#define WM_STATUS_RESERVED_MASK   0xF0u

typedef struct {
    int16_t soil_centi_c;   /* value the tension equations consume */
    int16_t die_centi_c;    /* MCU die; never soil temperature */
    uint8_t status;
} wm_temperature_t;
```

Add the prototypes beside the existing ones:

```c
int32_t wm_ds18b20_to_centi_c(float celsius);
int32_t wm_die_to_centi_c(uint16_t ts_data, uint16_t vrefint_data,
                          uint16_t vrefint_cal, uint16_t ts_cal1, uint16_t ts_cal2);
void wm_select_temperature(wm_temperature_t *t, int32_t probe_centi_c,
                           int32_t die_centi_c, int probe_attempted);
```

Change the `wm_pack` prototype to take the struct (implemented in Task 4):

```c
void wm_pack(uint8_t out[WM_PAYLOAD_BYTES], uint16_t supply_mv,
             const wm_result_t r[WM_SENSOR_COUNT], const wm_temperature_t *t);
```

- [ ] **Step 4: Implement the conversions**

In `src/wm_core.c`, add at the top `#include <math.h>` is **not** needed; use no floating
point beyond the single `float` parameter. Add these functions above `wm_pack`:

```c
/* The vendor DS18B20 driver returns 3276.7 as its failure sentinel and clamps
 * to -55..125 on success, so a range test rejects both the sentinel and NaN. */
int32_t wm_ds18b20_to_centi_c(float celsius)
{
    float scaled;
    if (!(celsius >= -55.0f) || !(celsius <= 125.0f))
        return WM_UNKNOWN_TEMP_CENTI_C;
    scaled = celsius * 100.0f + (celsius >= 0.0f ? 0.5f : -0.5f);
    return (int32_t)scaled;
}

/* ST RM0376 / DS10689 factory calibration: TS_CAL1 at 30 C and TS_CAL2 at
 * 130 C, both taken at VDDA = 3.0 V, so the raw count is scaled to 3.0 V
 * first. Both inputs are raw ADC registers, so both are range-checked before
 * they reach a multiply: a glitched vrefint_data of 1 would otherwise give
 * vdda_mv near 2e8 and overflow the product. With vdda_mv bounded to the
 * STM32L0 supply range and ts_data to 12 bits, the widest intermediate is
 * about 1.5e7. */
int32_t wm_die_to_centi_c(uint16_t ts_data, uint16_t vrefint_data,
                          uint16_t vrefint_cal, uint16_t ts_cal1, uint16_t ts_cal2)
{
    int32_t vdda_mv, ts_scaled, centi;
    if (vrefint_data == 0u || ts_cal2 == ts_cal1 || ts_data > 4095u)
        return WM_UNKNOWN_TEMP_CENTI_C;
    vdda_mv = (3000L * (int32_t)vrefint_cal) / (int32_t)vrefint_data;
    if (vdda_mv < 1600L || vdda_mv > 3700L)
        return WM_UNKNOWN_TEMP_CENTI_C;
    ts_scaled = ((int32_t)ts_data * vdda_mv) / 3000L;
    centi = ((ts_scaled - (int32_t)ts_cal1) * 100L * 100L)
            / ((int32_t)ts_cal2 - (int32_t)ts_cal1) + 3000L;
    if (centi < -5500L || centi > 15000L)
        return WM_UNKNOWN_TEMP_CENTI_C;
    return centi;
}

void wm_select_temperature(wm_temperature_t *t, int32_t probe_centi_c,
                           int32_t die_centi_c, int probe_attempted)
{
    t->status = 0u;
    if (die_centi_c == WM_UNKNOWN_TEMP_CENTI_C) {
        t->die_centi_c = WM_UNKNOWN_TEMP_CENTI_C;
        t->status |= WM_STATUS_DIE_INVALID;
    } else {
        t->die_centi_c = (int16_t)die_centi_c;
    }
    if (probe_centi_c != WM_UNKNOWN_TEMP_CENTI_C) {
        t->soil_centi_c = (int16_t)probe_centi_c;
        t->status |= WM_STATUS_SOURCE_PROBE;
        return;
    }
    if (probe_attempted)
        t->status |= WM_STATUS_PROBE_FAILED;
    t->soil_centi_c = (int16_t)WM_DEFAULT_TEMP_CENTI_C;
    t->status |= (WM_DEFAULT_TEMP_CENTI_C == WM_UNKNOWN_TEMP_CENTI_C)
                 ? WM_STATUS_SOURCE_UNKNOWN : WM_STATUS_SOURCE_CONSTANT;
}
```

Also change `wm_result_init` so it no longer sets the deleted flag:

```c
    r->flags = WM_EXPERIMENTAL;
```

- [ ] **Step 5: Write the final wm_pack body and fix the test's call sites**

Replace `wm_pack`'s definition in `src/wm_core.c` with the 27-byte layout. This is the final
form; Task 4 only adds the golden-frame assertions for it.

```c
void wm_pack(uint8_t out[WM_PAYLOAD_BYTES], uint16_t supply_mv,
             const wm_result_t r[WM_SENSOR_COUNT], const wm_temperature_t *t)
{
    unsigned i;
    out[0] = WM_PROTOCOL;
    out[1] = WM_PROFILE;
    put_u16(out + 2, supply_mv);
    put_u16(out + 4, (uint16_t)t->soil_centi_c);
    put_u16(out + 6, (uint16_t)t->die_centi_c);
    out[8] = t->status;
    for (i = 0; i < WM_SENSOR_COUNT; ++i) {
        uint8_t *p = out + 9u + 9u * i;
        p[0] = r[i].flags;
        put_u16(p + 1, r[i].early[0]);
        put_u16(p + 3, r[i].late[0]);
        put_u16(p + 5, r[i].early[1]);
        put_u16(p + 7, r[i].late[1]);
    }
}
```

Now make `test_core.c` compile against the new API. `WM_ASSUMED_TEMPERATURE` no longer exists,
so **every** reference to it is a compile error. There are two, both comparing `r.flags`:

```c
    assert(r.flags == (WM_ASSUMED_TEMPERATURE | WM_EXPERIMENTAL));   /* near the top of main() */
    ...
    assert(r.late[0] == 0 && r.flags == (WM_ASSUMED_TEMPERATURE | WM_EXPERIMENTAL)); /* all-zero codes */
```

Change both to compare against `WM_EXPERIMENTAL` alone. Confirm none survive:

```bash
grep -n "WM_ASSUMED_TEMPERATURE" watermark/tests/test_core.c
```

Expected: no output.

Then replace the old 24-byte `golden[]` array and the three `wm_pack(payload, ...)` calls that
passed a bare `int16_t` with a single placeholder block. Task 4 replaces this with the full
golden frame:

```c
    {
        wm_temperature_t t;
        wm_select_temperature(&t, 1250, 2345, 1);
        wm_pack(payload, 3300, pair, &t);
        assert(payload[4] == 0x04 && payload[5] == 0xE2);
        assert(payload[6] == 0x09 && payload[7] == 0x29);
        assert(payload[8] == WM_STATUS_SOURCE_PROBE);
    }
```

The old assertions `payload[4] == 0xFB && payload[5] == 0x2E` (temperature `-1234`) and
`payload[4] == 0x80 && payload[5] == 0x00` (the unknown sentinel) are deleted here and return
in Task 4 driven through `wm_select_temperature`.

- [ ] **Step 6: Run the tests**

```bash
A='STM32CubeExpansion_LRWAN/Projects/Multi/Applications/LoRa/DRAGINO-LRWAN(AT)'
gcc -std=c99 -Wall -Wextra -Werror -I"$A/inc" "$A/src/wm_core.c" watermark/tests/test_core.c -o build/test_core && ./build/test_core
```

Expected: PASS.

- [ ] **Step 7: Commit**

```bash
git add 'STM32CubeExpansion_LRWAN/Projects/Multi/Applications/LoRa/DRAGINO-LRWAN(AT)/inc/wm_core.h' \
        'STM32CubeExpansion_LRWAN/Projects/Multi/Applications/LoRa/DRAGINO-LRWAN(AT)/src/wm_core.c' \
        watermark/tests/test_core.c
git commit -m "feat: add temperature types and pure conversions to wm_core

DS18B20 float and STM32L0 die-sensor raw counts convert to signed
centi-degrees; precedence puts a probe reading ahead of the compiled-in
constant and records which was used in the frame status byte."
```

---

### Task 3: Charge-balanced error path in wm_acquire

**Files:**
- Modify: `STM32CubeExpansion_LRWAN/Projects/Multi/Applications/LoRa/DRAGINO-LRWAN(AT)/src/wm_core.c`
- Test: `watermark/tests/test_core.c`

**Interfaces:**
- Consumes: `WM_CHARGE_IMBALANCE`, `WM_PHASE_TOLERANCE_US` from Task 2
- Produces: no new symbols; changes `wm_acquire` behaviour on the timing-failure path

Today a failed forward `wait_until(WM_PHASE_US)` truncates the forward phase while the reverse
still runs its full 100 µs, leaving net DC across the electrodes. Discarding the samples does
not undo that. The fix mirrors the forward phase's measured length onto the reverse.

- [ ] **Step 1: Write the failing test**

Add two mock knobs and a test. In the `mock_t` struct add `int fail_wait_at, fail_wait_dir;`
and in `wait_until` replace the body with:

```c
/* fail_wait_at names a deadline to refuse; fail_wait_dir narrows the refusal to
 * one direction (0 = both, 1 = forward, 2 = reverse), which is the only way to
 * produce a forward phase and a reverse phase of different lengths. */
static int wait_until(void *p, uint16_t target)
{
    mock_t *m = p;
    if (m->fail_wait) return 0;
    if (m->fail_wait_at != 0 && (int)target == m->fail_wait_at &&
        (m->fail_wait_dir == 0 || m->fail_wait_dir == (int)m->direction + 1))
        return 0;
    if (m->now < target) m->now = target;
    return 1;
}
```

Then inside `main()`, before the final `puts`:

```c
    /* Forward phase truncated by a timer fault: the reverse is truncated to
     * match, so the electrodes still see balanced charge and only the timing
     * error is raised. */
    m = normal(); m.fail_wait_at = 100; r = run(&m);
    assert(r.flags & WM_TIMING_ERROR);
    assert(m.durations[0] == m.durations[1]);
    assert(!(r.flags & WM_CHARGE_IMBALANCE));

    /* A full forward phase followed by a truncated reverse is the case the flag
     * exists for. This is the only positive test for WM_CHARGE_IMBALANCE; if it
     * ever stops failing the phase lengths, the flag is dead code. */
    m = normal(); m.fail_wait_at = 100; m.fail_wait_dir = 2; r = run(&m);
    assert(r.flags & WM_TIMING_ERROR);
    assert(m.durations[0] == 100);
    assert(m.durations[1] < m.durations[0]);
    assert(m.durations[0] - m.durations[1] > WM_PHASE_TOLERANCE_US);
    assert(r.flags & WM_CHARGE_IMBALANCE);

    /* Forward-only timer fault. This is the test that isolates the mirroring
     * from the flag bookkeeping: an implementation that computed the difference
     * and raised the flag but still drove the reverse for a full WM_PHASE_US
     * would produce durations (82, 100) here and fail, while passing every
     * other case in this file. */
    m = normal(); m.fail_wait_at = 100; m.fail_wait_dir = 1; r = run(&m);
    assert(r.flags & WM_TIMING_ERROR);
    assert(m.durations[0] == m.durations[1]);
    assert(!(r.flags & WM_CHARGE_IMBALANCE));
    assert(r.late[1] == WM_INVALID_ADC); /* reverse took no samples */

    /* An ADC failure truncates nothing: both phases still run their full
     * length, so this is an error without an imbalance. */
    m = normal(); m.fail_read = 3; r = run(&m);
    assert(r.flags & WM_ADC_ERROR);
    assert(m.durations[0] == 100 && m.durations[1] == 100);
    assert(!(r.flags & WM_CHARGE_IMBALANCE));

    /* Nominal: both phases 100 us, no imbalance flag */
    m = normal(); r = run(&m);
    assert(!(r.flags & WM_CHARGE_IMBALANCE));
    assert(m.durations[0] == 100 && m.durations[1] == 100);
```

- [ ] **Step 2: Run to verify it fails**

```bash
A='STM32CubeExpansion_LRWAN/Projects/Multi/Applications/LoRa/DRAGINO-LRWAN(AT)'
gcc -std=c99 -Wall -Wextra -Werror -I"$A/inc" "$A/src/wm_core.c" watermark/tests/test_core.c -o build/test_core && ./build/test_core
```

Expected: assertion failure on `m.durations[0] == m.durations[1]` — the reverse currently runs
to 100 µs regardless.

- [ ] **Step 3: Rewrite wm_acquire**

Replace the whole function body with:

```c
void wm_acquire(const wm_io_t *io, wm_result_t *r)
{
    unsigned d;
    uint16_t phase_len[2];
    unsigned difference;
    phase_len[0] = phase_len[1] = 0u;
    wm_result_init(r);
    io->idle(io->ctx);
    for (d = 0; d < 2; ++d) {
        /* The reverse phase is driven for exactly as long as the forward one
         * actually lasted, so a timer fault cannot leave net DC on the probe. */
        uint16_t limit = (d == 0u) ? (uint16_t)WM_PHASE_US : phase_len[0];
        int sample = limit >= WM_PHASE_US;
        int ok = sample;
        io->excite(io->ctx, d);
        if (sample) {
            if (!io->wait_until(io->ctx, 20)) {
                r->flags |= WM_TIMING_ERROR;
                ok = 0;
            }
            if (ok && (!io->adc(io->ctx, &r->early[d]) || r->early[d] > 4095u)) {
                r->flags |= WM_ADC_ERROR;
                ok = 0;
            }
            if (ok && !io->wait_until(io->ctx, 60)) {
                r->flags |= WM_TIMING_ERROR;
                ok = 0;
            }
            if (ok && (!io->adc(io->ctx, &r->late[d]) || r->late[d] > 4095u)) {
                r->flags |= WM_ADC_ERROR;
                ok = 0;
            }
            if (io->elapsed(io->ctx) >= 95) {
                r->flags |= WM_TIMING_ERROR;
                ok = 0;
            }
        }
        /* Even a failed ADC read gets the reverse pulse. Never leave a sink on. */
        if (!io->wait_until(io->ctx, limit)) {
            r->flags |= WM_TIMING_ERROR;
            ok = 0;
        }
        phase_len[d] = io->elapsed(io->ctx);
        io->idle(io->ctx);
        if (!ok) {
            r->early[d] = r->late[d] = WM_INVALID_ADC;
        } else {
            unsigned a = r->early[d], b = r->late[d];
            unsigned diff = a > b ? a - b : b - a;
            /* Reverse code is near full-scale when wet. Compare the voltage
             * across the sensor in both directions, not the absolute code. */
            unsigned signal = d == 0u ? b : 4095u - b;
            unsigned tolerance = signal / 50u; /* 2%, at least 6 counts */
            if (tolerance < 6u) tolerance = 6u;
            if (diff > tolerance) r->flags |= WM_UNSETTLED;
        }
    }
    difference = phase_len[0] > phase_len[1]
                 ? (unsigned)(phase_len[0] - phase_len[1])
                 : (unsigned)(phase_len[1] - phase_len[0]);
    if (difference > WM_PHASE_TOLERANCE_US) r->flags |= WM_CHARGE_IMBALANCE;
    io->idle(io->ctx);
}
```

- [ ] **Step 4: Run the tests**

```bash
gcc -std=c99 -Wall -Wextra -Werror -I"$A/inc" "$A/src/wm_core.c" watermark/tests/test_core.c -o build/test_core && ./build/test_core
```

Expected: PASS. The pre-existing `fail_wait` case (every wait fails) now produces
`phase_len[0] == phase_len[1] == 0`, so it must not raise `WM_CHARGE_IMBALANCE`; if it does,
the `difference` computation is wrong.

- [ ] **Step 5: Commit**

```bash
git add 'STM32CubeExpansion_LRWAN/Projects/Multi/Applications/LoRa/DRAGINO-LRWAN(AT)/src/wm_core.c' \
        watermark/tests/test_core.c
git commit -m "fix: mirror the forward phase length onto the reverse

A timer fault used to truncate the forward excitation while the reverse
ran its full 100 us, leaving net DC across the electrodes. Discarding
the samples did not undo that."
```

---

### Task 4: Golden frame for the 27-byte layout

**Files:**
- Test: `watermark/tests/test_core.c`

**Interfaces:**
- Consumes: `wm_pack`, `wm_select_temperature`, `wm_temperature_t` from Task 2
- Produces: the byte layout every decoder test in Task 8 must agree with

- [ ] **Step 1: Write the failing test**

Replace the short packing assertions added in Task 2 Step 5 with a full golden frame:

```c
    {
        wm_temperature_t t;
        const uint8_t golden[] = {
            0xA2, 0x03,             /* protocol, profile               */
            0x0C, 0xE4,             /* supply 3300 mV                  */
            0x04, 0xE2,             /* soil  12.50 C                   */
            0x09, 0x29,             /* die   23.45 C                   */
            0x02,                   /* status: source = DS18B20 probe  */
            0x20, 8,0, 8,0, 8,0, 8,0,          /* probe 1, all 2048    */
            0x21, 0xFF,0xFF, 0xFF,0xFF, 8,0, 8,0 /* probe 2, fwd failed */
        };
        wm_select_temperature(&t, 1250, 2345, 1);
        wm_pack(payload, 3300, pair, &t);
        assert(sizeof golden == sizeof payload);
        assert(sizeof payload == WM_PAYLOAD_BYTES);
        assert(WM_PAYLOAD_BYTES == 27u);
        assert(!memcmp(payload, golden, sizeof payload));

        /* Negative soil temperature and the unknown sentinel round-trip */
        wm_select_temperature(&t, -1234, WM_UNKNOWN_TEMP_CENTI_C, 1);
        wm_pack(payload, 2500, pair, &t);
        assert(payload[4] == 0xFB && payload[5] == 0x2E);
        assert(payload[6] == 0x80 && payload[7] == 0x00);
        assert(payload[8] == (WM_STATUS_SOURCE_PROBE | WM_STATUS_DIE_INVALID));

        /* No probe: the constant is packed and the status says so */
        wm_select_temperature(&t, WM_UNKNOWN_TEMP_CENTI_C, 2345, 1);
        wm_pack(payload, 3300, pair, &t);
        assert(payload[4] == 0x04 && payload[5] == 0xE2);
        assert(payload[8] == (WM_STATUS_SOURCE_CONSTANT | WM_STATUS_PROBE_FAILED));
    }
```

Also update the `uint8_t payload[WM_PAYLOAD_BYTES];` declaration if it was hardcoded to 24,
and assert the experimental flag is still set while the deleted one is gone:

```c
    assert(r.flags == WM_EXPERIMENTAL);
    assert(!(pair[0].flags & 0x40u));
```

- [ ] **Step 2: Run to verify it fails or passes**

```bash
gcc -std=c99 -Wall -Wextra -Werror -I"$A/inc" "$A/src/wm_core.c" watermark/tests/test_core.c -o build/test_core && ./build/test_core
```

Expected: PASS, because Task 2 Step 5 already wrote the final `wm_pack`. If it fails, the
mismatch is in `wm_pack`'s offsets: header is 9 bytes, each probe block is 9 bytes at
`9 + 9*i`.

- [ ] **Step 3: Update the PASS banner**

Change the final `puts` to name the new coverage:

```c
    puts("PASS: reversal, bounded failures, charge balance, temperature precedence, 27-byte packet");
```

- [ ] **Step 4: Commit**

```bash
git add watermark/tests/test_core.c
git commit -m "test: pin the 27-byte profile 3 frame layout"
```

---

### Task 5: Hardware temperature acquisition (wm_temp)

**Files:**
- Create: `STM32CubeExpansion_LRWAN/Projects/Multi/Applications/LoRa/DRAGINO-LRWAN(AT)/inc/wm_temp.h`
- Create: `STM32CubeExpansion_LRWAN/Projects/Multi/Applications/LoRa/DRAGINO-LRWAN(AT)/src/wm_temp.c`
- Modify: `watermark/tools/check_arm.py`

**Interfaces:**
- Consumes: `wm_temperature_t`, `wm_ds18b20_to_centi_c`, `wm_die_to_centi_c`,
  `wm_select_temperature` from Task 2
- Produces: `void WM_ReadTemperature(wm_temperature_t *t);` — Task 7 calls this

This file holds no policy. It reads hardware, converts with the pure functions, and hands the
result to `wm_select_temperature`.

- [ ] **Step 1: Write the header**

```c
#ifndef WM_TEMP_H
#define WM_TEMP_H
#include "wm_core.h"

/* Slot 1 = PB3, slot 2 = PA9, slot 3 = PA10 (stm32l0xx_hw_conf.h). None of the
 * three collide with the WATERMARK pins PA0, PA1, PB12, PB13. */
#ifndef WM_DS18B20_SLOT
#define WM_DS18B20_SLOT 1u
#endif
#if WM_DS18B20_SLOT < 1u || WM_DS18B20_SLOT > 3u
#error "WM_DS18B20_SLOT must be 1, 2 or 3"
#endif

/* Reads the DS18B20 and the MCU die sensor, then applies the precedence rule.
 * Must run with interrupts enabled: the vendor DS18B20 driver blocks on
 * HAL_Delay for about 770 ms per attempt. */
void WM_ReadTemperature(wm_temperature_t *t);
#endif
```

- [ ] **Step 2: Write the implementation**

```c
#include "wm_temp.h"
#include "hw.h"
#include "ds18b20.h"
#include "stm32l0xx_ll_adc.h"

/* Die temperature is the board inside an above-ground enclosure. It is never
 * soil temperature. It is transmitted so the internal pull-up and pull-down
 * drift, which is what the divider calibration actually depends on, can be
 * characterised against die temperature and supply on the bench. */
static int32_t read_die_centi_c(void)
{
    uint16_t vrefint = HW_AdcReadChannel(ADC_CHANNEL_VREFINT);
    uint16_t ts = HW_AdcReadChannel(ADC_CHANNEL_TEMPSENSOR);
    if (vrefint == 0u || ts == 0u)
        return WM_UNKNOWN_TEMP_CENTI_C;
    return wm_die_to_centi_c(ts, vrefint, *VREFINT_CAL_ADDR,
                             *TEMPSENSOR_CAL1_ADDR, *TEMPSENSOR_CAL2_ADDR);
}

void WM_ReadTemperature(wm_temperature_t *t)
{
    int32_t probe = wm_ds18b20_to_centi_c(DS18B20_GetTemp_SkipRom(WM_DS18B20_SLOT));
    int32_t die = read_die_centi_c();
    wm_select_temperature(t, probe, die, 1);
}
```

`HAL_ADC_ConfigChannel` already sets `ADC_CCR_TSEN` and waits the 10 µs sensor startup, so no
register work is needed here. `DS18B20_GetTemp_SkipRom` calls `DS18B20_IoDeInit` itself, so the
1-Wire pin is released on every path.

- [ ] **Step 3: Add the new translation units to the ARM check**

In `watermark/tools/check_arm.py`, the loop over `['wm_core.c', 'wm_stm32.c', 'main.c', ...]`
resolves each name under the application's `src` directory. `ds18b20.c` lives elsewhere, so
change the loop to accept explicit relative paths:

```python
APP_SOURCES = ['wm_core.c', 'wm_stm32.c', 'wm_temp.c', 'main.c', 'bsp.c',
               'stm32l0xx_hw.c', 'vcom.c', 'debug.c']
EXTRA_SOURCES = ['STM32CubeExpansion_LRWAN/Drivers/BSP/Components/ds18b20/ds18b20.c',
                 'STM32CubeExpansion_LRWAN/Drivers/BSP/Components/iwdg/iwdg.c']
```

`iwdg.c` is in this list because Task 1 modified it and nothing in the tree type-checked the
result: the guard test scans source text, it does not compile. Adding it here means the
bounded-wait fix is compiled for the target at least once.

and build the source list as the application sources resolved under `project.parent.parent.parent / 'src'`
plus the extra sources resolved under `a.checkout.resolve()`. Keep `-Werror` for names starting
with `wm_`. Update the final print to `'PASS: %d target translation units. No linked or hardware-tested image produced.' % len(sources)`.

- [ ] **Step 4: Run the ARM compile**

```bash
python3 watermark/tools/check_arm.py . --cc arm-none-eabi-gcc --out build/arm
```

Expected: `ARM compile OK: wm_temp.c` among the list and `PASS: 10 target translation units`.
`wm_temp.c` must compile under `-Werror`. If `VREFINT_CAL_ADDR` is undefined, the
`stm32l0xx_ll_adc.h` include is missing — `stm32l0xx_hal_adc.h` does not pull it in.

- [ ] **Step 5: Commit**

```bash
git add 'STM32CubeExpansion_LRWAN/Projects/Multi/Applications/LoRa/DRAGINO-LRWAN(AT)/inc/wm_temp.h' \
        'STM32CubeExpansion_LRWAN/Projects/Multi/Applications/LoRa/DRAGINO-LRWAN(AT)/src/wm_temp.c' \
        watermark/tools/check_arm.py
git commit -m "feat: acquire DS18B20 and die temperature

Thin HAL glue over the vendor 1-Wire driver and ADC channel 18; the
precedence rule and all arithmetic stay in host-tested wm_core."
```

---

### Task 6: Interrupt fence and ADC clock coupling

**Files:**
- Modify: `STM32CubeExpansion_LRWAN/Projects/Multi/Applications/LoRa/DRAGINO-LRWAN(AT)/src/wm_stm32.c`
- Modify: `STM32CubeExpansion_LRWAN/Projects/Multi/Applications/LoRa/DRAGINO-LRWAN(AT)/src/stm32l0xx_hw.c`

**Interfaces:**
- Consumes: nothing new
- Produces: nothing new

- [ ] **Step 1: Fence the GPIO read-modify-writes**

`GPIOA->MODER` and `PUPDR` have no atomic set/clear alias, and GPIOA carries the radio SPI
pins. `WM_InitPins()` and the `cleanup:` label's `idle(0)` currently run with interrupts
enabled. In `wm_stm32.c`, add a fenced wrapper and use it at both sites:

```c
static void idle_fenced(void)
{
    uint32_t primask = __get_PRIMASK();
    __disable_irq();
    idle(0);
    __set_PRIMASK(primask);
}
```

In `WM_InitPins`, replace `idle(0);` with `idle_fenced();` and wrap the three register writes
that follow in the same fence:

```c
void WM_InitPins(void)
{
    uint32_t primask;
    __HAL_RCC_GPIOA_CLK_ENABLE();
    __HAL_RCC_GPIOB_CLK_ENABLE();
    primask = __get_PRIMASK();
    __disable_irq();
    idle(0);
    GPIOB->OTYPER &= ~WM_B_PINS;
    GPIOB->OSPEEDR &= ~WM_B_MASK;
    GPIOB->BSRR = ((uint32_t)WM_B_PINS << 16);
    __set_PRIMASK(primask);
}
```

At the `cleanup:` label, replace `idle(0);` with `idle_fenced();`. In `WM_ReadADC`, replace the
trailing `idle(0);` with `idle_fenced();`. Leave the `idle(0)` calls inside `wm_acquire`'s
callbacks and at line 122 alone: those already run inside the acquisition's critical section,
and nesting the fence there would be redundant.

- [ ] **Step 2: Derive LowPowerFrequencyMode from the actual clock**

In `stm32l0xx_hw.c`, replace the `#ifdef USE_WATERMARK` block around
`hadc.Init.LowPowerFrequencyMode` with a clock-derived value. ST requires the low-frequency
mode when the ADC clock is below 3.5 MHz; the prescaler is `ADC_CLOCK_SYNC_PCLK_DIV4`:

```c
    /* ST: low-frequency mode is required below 3.5 MHz ADC clock and must be
     * off above it. Deriving it from PCLK keeps the stock battery path correct
     * whatever the clock tree does, instead of assuming 32 MHz. */
    hadc.Init.LowPowerFrequencyMode =
        (HAL_RCC_GetPCLK1Freq() / 4U < 3500000U) ? ENABLE : DISABLE;
```

Delete the `#ifdef USE_WATERMARK` / `#else` / `#endif` scaffolding around it entirely; the new
line is correct for both builds.

- [ ] **Step 3: Verify**

```bash
python3 watermark/tools/check_arm.py . --cc arm-none-eabi-gcc --out build/arm
grep -n "USE_WATERMARK" 'STM32CubeExpansion_LRWAN/Projects/Multi/Applications/LoRa/DRAGINO-LRWAN(AT)/src/stm32l0xx_hw.c'
```

Expected: ARM compile PASS. The grep should show only the `#include "wm_stm32.h"` guard and the
`HW_WatermarkRead` guard, not the ADC init.

- [ ] **Step 4: Commit**

```bash
git add 'STM32CubeExpansion_LRWAN/Projects/Multi/Applications/LoRa/DRAGINO-LRWAN(AT)/src/wm_stm32.c' \
        'STM32CubeExpansion_LRWAN/Projects/Multi/Applications/LoRa/DRAGINO-LRWAN(AT)/src/stm32l0xx_hw.c'
git commit -m "fix: fence GPIO register writes and derive the ADC low-frequency mode

MODER and PUPDR have no atomic alias and GPIOA carries the radio SPI
pins. LowPowerFrequencyMode was hardcoded for a 32 MHz clock that only
the WATERMARK path verified."
```

---

### Task 7: Wire temperature into the application

**Files:**
- Modify: `STM32CubeExpansion_LRWAN/Projects/Multi/Applications/LoRa/DRAGINO-LRWAN(AT)/src/main.c`
- Modify: `STM32CubeExpansion_LRWAN/Projects/Multi/Applications/LoRa/DRAGINO-LRWAN(AT)/src/bsp.c`
- Modify: `STM32CubeExpansion_LRWAN/Projects/Multi/Applications/LoRa/DRAGINO-LRWAN(AT)/MDK-ARM/STM32L072CZ-Nucleo/Lora.uvprojx`

**Interfaces:**
- Consumes: `WM_ReadTemperature` (Task 5), `wm_pack`, `wm_temperature_t` (Task 2)
- Produces: the FPort 11 uplink and the `AT+GETSENSORVALUE=0` console output

Ordering matters: `HW_GetBatteryLevel()` sets `batteryLevel_mV` from VREFINT, which is VDDA.
`WM_ReadTemperature` blocks for up to 2.3 s on `HAL_Delay` and must run with interrupts
enabled. `HW_WatermarkRead` masks interrupts for about 200 µs per probe. Keep them in that
order and never nest them.

- [ ] **Step 1: Update the uplink path in main.c**

Replace the `#ifdef USE_WATERMARK` block inside `Send()` with:

```c
#ifdef USE_WATERMARK
  {
    wm_result_t wm[WM_SENSOR_COUNT];
    wm_temperature_t wmt;
    HW_GetBatteryLevel();
    WM_ReadTemperature(&wmt);
    HW_WatermarkRead(wm);
    wm_pack(AppData.Buff, batteryLevel_mV, wm, &wmt);
    AppData.Port = WM_PORT;
    AppData.BuffSize = WM_PAYLOAD_BYTES;
    payloadlens = WM_PAYLOAD_BYTES;
    message_flags = 0;
    IWDG_Refresh();
    LORA_send(&AppData, unconfirmed_uplink_change_to_confirmed_uplink_status
              ? LORAWAN_CONFIRMED_MSG : lora_config_reqack_get());
    return;
  }
#endif
```

Change the include guard near the top of `main.c` from `#include "wm_stm32.h"` to include both:

```c
#ifdef USE_WATERMARK
#include "wm_stm32.h"
#include "wm_temp.h"
#endif
```

`AppData.Buff` is `AppDataBuff[256]`, so 27 bytes fits with room to spare.

- [ ] **Step 2: Update the console path in bsp.c**

Replace the `#ifdef USE_WATERMARK` block inside `BSP_sensor_Read` with:

```c
#ifdef USE_WATERMARK
  {
    wm_result_t wm[WM_SENSOR_COUNT];
    wm_temperature_t wmt;
    unsigned i;
    memset(sensor_data, 0, sizeof(*sensor_data));
    HW_GetBatteryLevel();
    WM_ReadTemperature(&wmt);
    HW_WatermarkRead(wm);
    if (message) {
      PPRINTF("WATERMARK soil x100 C:%d source:%u die x100 C:%d status:0x%02X\r\n",
              (int)wmt.soil_centi_c,
              (unsigned)(wmt.status & WM_STATUS_SOURCE_MASK),
              (int)wmt.die_centi_c, (unsigned)wmt.status);
      for (i = 0; i < WM_SENSOR_COUNT; ++i)
        PPRINTF("WM%u flags=0x%02X forward=%u,%u reverse=%u,%u\r\n",
          i + 1u, (unsigned)wm[i].flags,
          (unsigned)wm[i].early[0], (unsigned)wm[i].late[0],
          (unsigned)wm[i].early[1], (unsigned)wm[i].late[1]);
    }
    return;
  }
#endif
```

Apply the same two-header include change as Step 1.

- [ ] **Step 3: Add wm_temp.c to the Keil project**

In `Lora.uvprojx`, beside the existing `wm_core.c` and `wm_stm32.c` entries in the
`Projects/End_Node` group, add:

```xml
            <File><FileName>wm_temp.c</FileName><FileType>1</FileType><FilePath>..\..\src\wm_temp.c</FilePath></File>
```

Check whether `ds18b20.c` already has an entry in the project. The stock LSN50 target compiles
it, so it very likely does; if it does not, add it with `FilePath` pointing at
`..\..\..\..\..\..\..\Drivers\BSP\Components\ds18b20\ds18b20.c`. Verify with:

```bash
grep -c "ds18b20.c" 'STM32CubeExpansion_LRWAN/Projects/Multi/Applications/LoRa/DRAGINO-LRWAN(AT)/MDK-ARM/STM32L072CZ-Nucleo/Lora.uvprojx'
```

- [ ] **Step 4: Verify**

```bash
python3 watermark/tools/check_arm.py . --cc arm-none-eabi-gcc --out build/arm
```

Expected: PASS on all 10 translation units. The two pre-existing vendor warnings in `bsp.c`
(`-Wenum-compare` at line 596) and `vcom.c` (`responsetemp[0]` uninitialised at line 402) are
unchanged and expected; do not fix them, they are outside this change.

- [ ] **Step 5: Commit**

```bash
git add 'STM32CubeExpansion_LRWAN/Projects/Multi/Applications/LoRa/DRAGINO-LRWAN(AT)/src/main.c' \
        'STM32CubeExpansion_LRWAN/Projects/Multi/Applications/LoRa/DRAGINO-LRWAN(AT)/src/bsp.c' \
        'STM32CubeExpansion_LRWAN/Projects/Multi/Applications/LoRa/DRAGINO-LRWAN(AT)/MDK-ARM/STM32L072CZ-Nucleo/Lora.uvprojx'
git commit -m "feat: send measured temperature on FPort 11

Battery, then the blocking DS18B20 and die reads with interrupts on,
then the 200 us masked acquisition per probe."
```

---

### Task 8: Decoder rework

**Files:**
- Modify: `watermark/decoder.js`
- Test: `watermark/tests/test_decoder.js`

**Interfaces:**
- Consumes: the frame layout pinned by Task 4's golden frame
- Produces: `decodeUplink` accepting FPort 11 / profile 3 / 27 bytes

- [ ] **Step 1: Write the failing tests**

Rewrite the fixture helpers at the top of `test_decoder.js`:

```js
const sample = (r, up=45000, down=60000, flags=0x20) => {
  const a=Math.round(4095*r/(r+up)), b=Math.round(4095*down/(r+down));
  return [flags,...word(a),...word(a),...word(b),...word(b)];
};
const packet = (one=sample(10000), two=sample(5000,30000,65000),
                soil=1250, status=0x02, die=2345, variables=config) =>
  ({fPort:11, bytes:[0xA2,3,...word(3300),...word(soil),...word(die),status,...one,...two],
    variables});
```

`word()` already emits two's complement for negatives: `word(-32768)` gives `[0x80, 0x00]`.

Every existing test that indexes `bytes` by a literal offset must be remapped, because the
header grew from 6 bytes to 9. Probe 1 moved from offset 6 to 9, probe 2 from 15 to 18. Apply
this table before adding anything new:

| Existing line | Old index | New index | Field |
|---|---|---|---|
| `p.bytes[channel===1?6:15] \|= flag` | 6, 15 | 9, 18 | probe flags |
| `mismatch.bytes[13]=8; mismatch.bytes[14]=0;` | 13, 14 | 16, 17 | probe 1 reverse late |
| `sentinel.bytes[9]=255; sentinel.bytes[10]=255;` | 9, 10 | 12, 13 | probe 1 forward late |
| malformed list `[6,0x80]` | 6 | 9 | probe 1 flags |
| malformed list `[15,0x10]` | 15 | 18 | probe 2 flags |
| malformed list `[7,-1],[8,256],[9,0.5],[10,NaN]` | any | unchanged | byte-validity only |
| malformed list `[1,1]` | 1 | unchanged | profile 1 is still invalid |

Two existing cases also change meaning, not just position:

- The fatal-flag loop `for (const flag of [1,2,4,8])` must become `[1,2,8,0x10]`. Flag `0x04`
  is no longer fatal: it is the new `unsettled` status, asserted separately below. Flag `0x10`
  is the new charge-imbalance bit.
- `sample()`'s default `flags` argument changes from `0x60` to `0x20`, because
  `WM_ASSUMED_TEMPERATURE` (`0x40`) no longer exists and a frame carrying it is now rejected.

Then add these cases, keeping every existing calibration, validation and divider case:

```js
// Profile 3 on FPort 11 only
assert.ok(decodeUplink({...packet(), fPort:10}).errors);
const p2 = packet(); p2.bytes[1] = 2;
assert.ok(decodeUplink(p2).errors);
assert.ok(decodeUplink({fPort:11, bytes:packet().bytes.slice(0,24)}).errors);

// Measured temperature wins over the server variable
const measured = packet(undefined, undefined, 1873, 0x02);
measured.variables = {...config, soil_temperature_c: 5};
assert.equal(run(measured).temperature_c, 18.73);
assert.equal(run(measured).temperature_source, 'probe');
assert.equal(run(measured).sensor_1.status, 'ok');

// The server variable fills the gap only when the firmware value is a constant
const estimated = packet(undefined, undefined, 1250, 0x05); // constant + probe failed
assert.equal(run(estimated).temperature_source, 'firmware_estimate');
assert.equal(run(estimated).sensor_1.status, 'ok_estimated_temperature');
assert.equal(run(estimated).probe_read_failed, true);
const overridden = packet(undefined, undefined, 1250, 0x01);
overridden.variables = {...config, soil_temperature_c: 5};
assert.equal(run(overridden).temperature_c, 5);
assert.equal(run(overridden).temperature_source, 'server_estimate');

// Die temperature and its invalid sentinel
assert.equal(run(packet()).die_temperature_c, 23.45);
const noDie = packet(undefined, undefined, 1250, 0x0A, -32768);
assert.equal(run(noDie).die_temperature_c, null);

// Unsettled keeps both resistance estimates and suppresses only tension
const uns = packet(sample(10000, 45000, 60000, 0x24));
assert.equal(run(uns).sensor_1.status, 'unsettled');
assert.ok(Math.abs(run(uns).sensor_1.resistance_forward_ohm - 10000) < 60);
assert.ok(Math.abs(run(uns).sensor_1.resistance_reverse_ohm - 10000) < 60);
assert.equal(run(uns).sensor_1.tension_kpa, null);
assert.equal(run(uns).sensor_2.status, 'ok');

// Charge imbalance is fatal
const imb = packet(sample(10000, 45000, 60000, 0x30));
assert.equal(run(imb).sensor_1.status, 'invalid');
assert.equal(run(imb).sensor_1.resistance_ohm, null);

// Reserved bits are rejected, in the probe flags and in the status byte
for (const bad of [[9,0x60],[18,0xA0]]) {
  const p=packet(); p.bytes[bad[0]]=bad[1]; assert.ok(decodeUplink(p).errors);
}
const resv = packet(undefined, undefined, 1250, 0x12);
assert.ok(decodeUplink(resv).errors);

// Symmetric short detection: either polarity alone is enough
const shortFwd = packet(); shortFwd.bytes[12]=0; shortFwd.bytes[13]=2;
assert.equal(run(shortFwd).sensor_1.status, 'short_or_abnormally_low');

// Protocol tag is reported, not the profile
assert.equal(run(packet()).protocol, 0xA2);
assert.equal(run(packet()).profile, 3);
```

- [ ] **Step 2: Run to verify it fails**

```bash
node watermark/tests/test_decoder.js
```

Expected: fails at the first FPort assertion, since the decoder still requires `fPort === 10`.

- [ ] **Step 3: Rewrite the decoder**

Changes to `watermark/decoder.js`, keeping `tensionKpa` and the calibration/validation gates
exactly as they are:

Replace the header guard in `decodeUplink`:

```js
  if (!input || input.fPort !== 11) return { errors: ['Not a WATERMARK FPort 11 packet'] };
  var b = input.bytes;
  if (!b || b.length !== 27) return { errors: ['Expected 27 bytes for the profile 3 protocol'] };
  for (var n = 0; n < b.length; n++)
    if (typeof b[n] !== 'number' || !isFinite(b[n]) || Math.floor(b[n]) !== b[n] || b[n] < 0 || b[n] > 255)
      return { errors: ['Invalid byte'] };
  if (b[0] !== 0xA2 || b[1] !== 3)
    return { errors: ['Unsupported WATERMARK protocol or circuit profile'] };
  if (b[8] & 0xF0) return { errors: ['Unknown firmware status bits'] };
  if ((b[8] & 0x03) === 0x03) return { errors: ['Unknown temperature source'] };
  if ((b[9] & ~0x3F) || (b[18] & ~0x3F)) return { errors: ['Unknown firmware status flags'] };
```

Replace the temperature block:

```js
  var status = b[8];
  var source = status & 0x03;
  var t = (b[4] << 8) | b[5]; if (t & 0x8000) t -= 65536;
  var die = (b[6] << 8) | b[7]; if (die & 0x8000) die -= 65536;
  var measured = source === 2 && t !== -32768;
  var temperature = measured
    ? { value: t / 100, assumed: false, source: 'probe' }
    : selectTemperature({variables: variables}, t, true);
```

`selectTemperature` keeps its current body; it is now reached only when the firmware value is
not a measurement, which is exactly the precedence rule.

Replace the returned `data` object:

```js
  var data = { protocol: 0xA2, profile: 3, supply_mv: (b[2] << 8) | b[3],
    temperature_c: temperature.value,
    temperature_assumed: !measured,
    temperature_source: temperature.source,
    firmware_temperature_c: t === -32768 ? null : t / 100,
    die_temperature_c: die === -32768 ? null : die / 100,
    probe_read_failed: (status & 0x04) !== 0,
    die_temperature_valid: (status & 0x08) === 0,
    experimental: true,
    sensor_1: decodeSensor(b, 9, 1, variables, temperature, measured),
    sensor_2: decodeSensor(b, 18, 2, variables, temperature, measured) };
  var warnings = ['Experimental input-mode ADC circuit; calibration and bench validation required'];
  if (!measured) warnings.push('Soil temperature is an estimate, not a measurement');
  if (status & 0x04) warnings.push('DS18B20 read attempted and returned no valid value');
  return { data: data, warnings: warnings };
```

In `decodeSensor`, take the extra `measured` parameter, change the fatal mask and the short
test, and add the unsettled branch:

```js
function decodeSensor(b, offset, number, variables, temperature, measured) {
  var word = function(i) { return (b[i] << 8) | b[i + 1]; };
  var d = { flags: b[offset],
    adc_forward_early: word(offset + 1), adc_forward: word(offset + 3),
    adc_reverse_early: word(offset + 5), adc_reverse: word(offset + 7),
    resistance_ohm: null, tension_kpa: null, status: 'invalid' };
  // ADC, timing, setup and charge imbalance make the sample untrustworthy.
  // Unsettled does not: the resistances are still worth reporting on the bench.
  if ((d.flags & 0x1B) || d.adc_forward > 4095 || d.adc_reverse > 4095 ||
      d.adc_forward_early > 4095 || d.adc_reverse_early > 4095) return d;
  if (d.adc_forward >= 4087 || d.adc_reverse <= 8) {
    d.status = 'open_or_overrange'; return d;
  }
  if (d.adc_forward <= 4 || d.adc_reverse >= 4091) {
    d.status = 'short_or_abnormally_low'; return d;
  }
```

then, after the calibration block computes `ra`, `rb`, `r` and `disagreement`, replace the
status ladder's tail:

```js
  if (r < 300) d.status = 'short_or_abnormally_low';
  else if (disagreement > 15) d.status = 'polarity_mismatch';
  else if (d.flags & 0x04) d.status = 'unsettled';
  else if (variables.watermark_bench_validated !== true &&
           variables.watermark_bench_validated !== 'true') d.status = 'bench_validation_required';
  else if (temperature.source === 'configuration_invalid') d.status = 'temperature_configuration_invalid';
  else if (temperature.value === null) d.status = 'temperature_missing';
  else if (temperature.value < 0 || temperature.value > 50) d.status = 'temperature_out_of_range';
  else {
    var kpa = tensionKpa(r, temperature.value);
    if (kpa === null) d.status = 'outside_200ss_range';
    else {
      d.tension_kpa = Math.round(kpa * 10) / 10;
      d.status = r <= 550 ? 'saturated' : (measured ? 'ok' : 'ok_estimated_temperature');
    }
  }
  return d;
}
```

The `unsettled` branch sits above the validation gate deliberately: an unsettled sample never
produces tension, so it never needs the bench flag, and putting it first keeps the resistances
visible during the characterisation runs that produce that flag.

- [ ] **Step 4: Run the tests**

```bash
node watermark/tests/test_decoder.js
```

Expected: PASS, with the divider-case count unchanged at 24,192.

- [ ] **Step 5: Update the PASS banner**

```js
console.log('PASS: profile 3, temperature precedence, unsettled retention, channel isolation, calibration gates, malformed packets, '+count+' divider cases');
```

- [ ] **Step 6: Commit**

```bash
git add watermark/decoder.js watermark/tests/test_decoder.js
git commit -m "feat: decode profile 3 with measured temperature

FPort 11, 27 bytes, protocol tag reported correctly. A measured soil
temperature now outranks the server variable, unsettled samples keep
their resistance estimates, and short detection is symmetric with open."
```

---

### Task 9: Package hygiene

**Files:**
- Modify: `watermark/firmware/wm_core.c`, `wm_core.h`, `wm_stm32.c`, `wm_stm32.h`
- Create: `watermark/firmware/wm_temp.c`, `watermark/firmware/wm_temp.h`
- Modify: `watermark/tools/integrate.py`
- Modify: `watermark/dragino-watermark.patch`
- Modify: `watermark/SHA256SUMS`

**Interfaces:**
- Consumes: the final source files from Tasks 1 through 8
- Produces: a package whose checksums verify and whose patch applies to the pinned upstream

- [ ] **Step 1: Mirror the integrated sources into the package**

```bash
A='STM32CubeExpansion_LRWAN/Projects/Multi/Applications/LoRa/DRAGINO-LRWAN(AT)'
for f in wm_core.c wm_stm32.c wm_temp.c; do cp "$A/src/$f" watermark/firmware/$f; done
for f in wm_core.h wm_stm32.h wm_temp.h; do cp "$A/inc/$f" watermark/firmware/$f; done
for f in wm_core.c wm_stm32.c wm_temp.c; do cmp "$A/src/$f" watermark/firmware/$f; done
for f in wm_core.h wm_stm32.h wm_temp.h; do cmp "$A/inc/$f" watermark/firmware/$f; done
```

All six `cmp` calls must be silent.

- [ ] **Step 2: Update integrate.py anchors**

`integrate.py` applies the package to a clean clone of upstream
`b87de798f7b224888cf01b03631ba40cd691e193`, and every `edit()` asserts its anchor appears
exactly once. Update:

- the three `#include "hw.h"` edits: `main.c` and `bsp.c` now need both `wm_stm32.h` and
  `wm_temp.h`; `stm32l0xx_hw.c` needs only `wm_stm32.h`. Split the loop accordingly.
- the `Send()` edit: replace its replacement text with the Task 7 Step 1 block verbatim.
- the `BSP_sensor_Read` edit: replace with the Task 7 Step 2 block verbatim.
- the `LowPowerFrequencyMode` edit: the anchor `hadc.Init.LowPowerFrequencyMode = ENABLE;` is
  still correct on upstream, but the replacement is now the unconditional clock-derived line
  from Task 6 Step 2.
- the `uvprojx` file-entry loop: add `wm_temp.c` to the `['wm_core.c', 'wm_stm32.c']` list.
- the final `print` lines: replace the FPort 10 / 12.5 °C wording with FPort 11, profile 3 and
  the DS18B20 default.

The battery-typo edits stay as they are: they are still needed against clean upstream, which
lacks the OSI fix.

- [ ] **Step 3: Regenerate the patch against clean upstream**

```bash
rm -rf /tmp/wm-upstream
git clone https://github.com/dragino/LoRa_STM32.git /tmp/wm-upstream
git -C /tmp/wm-upstream checkout b87de798f7b224888cf01b03631ba40cd691e193
python3 watermark/tools/integrate.py /tmp/wm-upstream
git -C /tmp/wm-upstream add -A
git -C /tmp/wm-upstream diff --cached --binary > watermark/dragino-watermark.patch
```

- [ ] **Step 4: Verify the patch both ways**

```bash
rm -rf /tmp/wm-fwd
git clone https://github.com/dragino/LoRa_STM32.git /tmp/wm-fwd
git -C /tmp/wm-fwd checkout b87de798f7b224888cf01b03631ba40cd691e193
git -C /tmp/wm-fwd apply --check "$PWD/watermark/dragino-watermark.patch" && echo "forward apply OK"
git -C /tmp/wm-upstream apply --reverse --check "$PWD/watermark/dragino-watermark.patch" && echo "reverse apply OK"
```

Both must print OK. Then confirm the integrated result matches this branch byte for byte:

```bash
A='STM32CubeExpansion_LRWAN/Projects/Multi/Applications/LoRa/DRAGINO-LRWAN(AT)'
for f in wm_core.c wm_stm32.c wm_temp.c main.c bsp.c stm32l0xx_hw.c; do
  cmp "$A/src/$f" "/tmp/wm-upstream/$A/src/$f" || echo "DRIFT: $f"
done
for f in wm_core.h wm_stm32.h wm_temp.h; do
  cmp "$A/inc/$f" "/tmp/wm-upstream/$A/inc/$f" || echo "DRIFT: $f"
done
```

`stm32l0xx_hw.c` will differ in the battery-typo lines only, because this branch's base already
has that fix. Any other difference is a real defect in `integrate.py`.

- [ ] **Step 5: Regenerate checksums**

```bash
cd watermark
rm -f SHA256SUMS
find . -type f ! -name SHA256SUMS | sed 's|^\./||' | sort | xargs sha256sum > SHA256SUMS
sha256sum -c SHA256SUMS
cd ..
```

Expected: every line OK. The file count grows from 16 to 19 (`firmware/wm_temp.c`,
`firmware/wm_temp.h`, `tests/test_iwdg_guard.c`).

- [ ] **Step 6: Commit**

```bash
git add watermark/
git commit -m "chore: regenerate the portable WATERMARK package

Mirrors the integrated sources, reworks the integration anchors for
wm_temp and the clock-derived ADC mode, and regenerates the patch and
checksums."
```

---

### Task 10: Documentation

**Files:**
- Modify: `README-watermark.md`
- Modify: `watermark/README.md`
- Modify: `watermark/VALIDATION.txt`
- Modify: `watermark-integration-validation.txt`
- Modify: `watermark/SHA256SUMS` (checksums cover `README.md` and `VALIDATION.txt`)

**Interfaces:**
- Consumes: everything above
- Produces: the documents a bench operator reads before wiring a node

Prose in this repo follows the anti-slop rules: front-load each section, claim then proof,
vary sentence length, sentence-case headings, no recap endings, at most about one em-dash per
150 words. Do not add marketing adjectives. Every number must come from this plan, the spec,
or a command you ran.

- [ ] **Step 1: Rewrite the wiring and payload sections of `watermark/README.md`**

Changes required:

- Title and opening: the fixed 12.5 °C is now a fallback, not the design.
- Wiring table: add a DS18B20 row. Probe 1 stays PA0/PB12, probe 2 stays PA1/PB13, DS18B20 data
  on PB3 with VDD and GND from the node. State that the terminal position for PB3 must be
  verified against the physical v2.3a board, the same caveat the rest of the document applies
  to board evidence.
- Replace the "Reckenholz temperature estimate" section: keep the provenance and the monthly
  table, but reframe 12.5 °C as the no-probe fallback. Include the seasonal-error table from
  the spec, which is the reason the probe exists.
- Replace the payload table with the 27-byte profile 3 layout and the status byte table from
  the spec. FPort 11, protocol 0xA2, profile 3.
- Per-probe flags: document `0x10` charge imbalance, and state that `0x40` no longer exists.
- Decoder variables table: keep the four pull values and `watermark_bench_validated`; change
  the `soil_temperature_c` row to say it applies only when the firmware value is not a
  measurement.
- Bench acceptance list: keep all six steps. Add to step 5 a check that the DS18B20 reads
  plausibly against a reference thermometer at probe depth, and add to step 6 the current cost
  of the 74 s of extra daily awake time, which is unmeasured.
- Add a short subsection on the die temperature: what it is for (internal-pull drift), what it
  is not (soil temperature), and that no compensation is applied yet.

- [ ] **Step 2: Rewrite `README-watermark.md`**

Same substance, shorter. Update the check block to include the iwdg guard test and the 10-unit
ARM check. Update the statement about what is and is not included: still no linked image, still
no hardware validation.

State plainly, in the build section rather than a footnote, that the portable package under
`watermark/` targets clean upstream and therefore does **not** carry this branch's bounded-LSI
watchdog fix. `GetLSIFrequency()` on stock upstream spins on `while(uwCaptureNumber != 2){}`
with no timeout, so a node whose LSI capture never completes hangs before the independent
watchdog can reset it. Anyone integrating from the package instead of building this branch must
apply that fix separately. Name the commit on this branch that carries it.

- [ ] **Step 3: Rewrite the two validation records**

`watermark/VALIDATION.txt` and `watermark-integration-validation.txt` are evidence files. Rewrite
them to describe what you actually ran, with real output. Keep the structure: PASS lines for
software checks, then an explicit NOT RUN block. The NOT RUN block must still include the full
firmware link, flashing, physical ADC behaviour in input mode, calibration linearity, charge
balance, wet-soil isolation, radio operation, sleep current and battery life. Add DS18B20
accuracy against a reference and die-sensor accuracy to the NOT RUN list; neither has been
checked on hardware.

Do not claim a test passed unless you ran it and saw it pass in this session.

- [ ] **Step 4: Run every gate and capture the output for the records**

```bash
A='STM32CubeExpansion_LRWAN/Projects/Multi/Applications/LoRa/DRAGINO-LRWAN(AT)'
gcc -std=c99 -Wall -Wextra -Werror -I"$A/inc" "$A/src/wm_core.c" watermark/tests/test_core.c -o build/test_core && ./build/test_core
gcc -std=c99 -Wall -Wextra -Werror watermark/tests/test_iwdg_guard.c -o build/test_iwdg_guard && ./build/test_iwdg_guard
node watermark/tests/test_decoder.js
python3 watermark/tools/check_arm.py . --cc arm-none-eabi-gcc --out build/arm
```

- [ ] **Step 5: Check the prose**

```bash
node /home/phil/Repos/osi-os/.claude/skills/anti-slop-writing/slop-check.js \
  README-watermark.md watermark/README.md
```

Expected: `slop-check: PASS (no tier-1 findings)`. Tier-2 warnings are judgement calls; read
each one rather than suppressing it.

- [ ] **Step 6: Regenerate checksums and verify everything**

```bash
cd watermark && rm -f SHA256SUMS
find . -type f ! -name SHA256SUMS | sed 's|^\./||' | sort | xargs sha256sum > SHA256SUMS
sha256sum -c SHA256SUMS && cd ..
```

- [ ] **Step 7: Commit**

```bash
git add README-watermark.md watermark/
git commit -m "docs: describe measured temperature and the profile 3 frame

Reframes 12.5 C as the no-probe fallback, documents the DS18B20 wiring
and the die-temperature field, and records what was and was not run."
```

---

## Done criteria

All four gates green from a clean checkout of the branch, plus the iwdg guard:

```sh
A='STM32CubeExpansion_LRWAN/Projects/Multi/Applications/LoRa/DRAGINO-LRWAN(AT)'
mkdir -p build
gcc -std=c99 -Wall -Wextra -Werror -I"$A/inc" "$A/src/wm_core.c" watermark/tests/test_core.c -o build/test_core && ./build/test_core
gcc -std=c99 -Wall -Wextra -Werror watermark/tests/test_iwdg_guard.c -o build/test_iwdg_guard && ./build/test_iwdg_guard
node watermark/tests/test_decoder.js
python3 watermark/tools/check_arm.py . --cc arm-none-eabi-gcc --out build/arm
(cd watermark && sha256sum -c SHA256SUMS)
grep -rn "WM_ASSUMED_TEMPERATURE\|fPort !== 10\|WM_PORT 10" . --include='*.c' --include='*.h' --include='*.js' --include='*.md'
```

The final grep must return nothing. No hardware claim is made by any of this: the firmware has
never been linked in full, never flashed, and the input-mode ADC premise remains unverified.
