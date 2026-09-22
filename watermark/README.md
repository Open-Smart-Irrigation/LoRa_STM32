# Two WATERMARK probes on Dragino LSN50v2 — experimental source

This package targets **two IRROMETER WATERMARK 200SS probes, the OSI-documented LSN50 v2.3a board, and EU868**. Soil temperature comes from a DS18B20 probe by default; the fixed 12.5 °C Reckenholz estimate is now the fallback for when no DS18B20 answers, not the design. Each WATERMARK probe connects by its two existing leads, and the DS18B20 by its data line plus power and ground; the DS18B20's data line also needs one added deployment component, a mandatory external pull-up resistor (see below) — the MCU supplies none of its own on any of the three slot pins.

**This is an experiment to establish feasibility, not a working-device claim.** The two-channel acquisition code, decoder, integration patch and software tests are provided. The circuit relies on reading the ADC while its pin is a digital input with an internal pull enabled. ST prescribes analog mode for normal ADC operation, but that mode disables the internal pulls. Consequently the proposed combination requires a physical bench check and has no established accuracy specification. By default the decoder returns raw readings and `calibration_required`, with no resistance or soil-water-tension value. No complete firmware binary or hardware validation is supplied.

## Board evidence and proposed wiring

The [OSI integration review dated 2026-08-17](https://github.com/Open-Smart-Irrigation/osi-os/blob/c37207b30b002fb79da8ae57253d78c04613b6a5/docs/hardware/lsn50-chameleon-i2c-integration-review-2026-08-17.md), sections 1.3, 2 and 9, identifies the fleet sample as **v2.3a**, with a physical observation of C1. It uses the published v2.3 schematic and explicitly leaves the full v2.3-to-v2.3a delta unconfirmed. I found no supporting revision 3.7 in that evidence. The v2.3a population assumptions below remain to be checked on an actual board, and that includes the DS18B20 terminal position added by this change: it is inferred from the schematic, not confirmed on hardware.

| Probe | One lead | Other lead | Acquisition |
|---|---|---|---|
| 1 | PA0 | PB12 | ADC_IN0; PB12 drives the opposite electrode |
| 2 | PA1 | PB13 | ADC_IN1; PB13 drives the opposite electrode |

| DS18B20 signal | Pin | Notes |
|---|---|---|
| Data (1-Wire) | PB3 | Default slot. Compile-time alternatives PA9 (slot 2) and PA10 (slot 3) via `WM_DS18B20_SLOT`. Needs an external pull-up; see below |
| VDD | Node +3.3 V | |
| GND | Node GND | |

**The data line needs an external pull-up to VDD, conventionally about 4.7 kΩ.** `DS18B20_Mode_IPU()` in `ds18b20.c` sets `GPIO_InitStruct.Pull = GPIO_NOPULL` for all three slots, so despite its name the MCU enables no internal pull on this pin. Without one, the bus floats, the sensor never drives a presence pulse, and `DS18B20_GetTemp_SkipRom` returns its failure sentinel silently: nothing in the payload flags a missing resistor as distinct from a missing sensor. A breakout module with the resistor already on the board satisfies this without extra wiring; a bare DS18B20 does not.

Use signal labels, not connector position numbers. Either WATERMARK lead may be used at either end of its pair. No probe lead connects to VDD, +5 V or GND. PA1's R15 must be **unpopulated (NC)**, as documented. PA0, PA1, PB12 and PB13 must have no other attached device or fitted bias resistor. None of PB3, PA9 or PA10 collide with those four, so the DS18B20 needs no change to the WATERMARK wiring. The existing ESD parts remain in circuit.

The proposed four WATERMARK pins avoid PA4, PB14 and PB15, whose v2.3 RC networks would load the measurement. PA2/PA3 remain the stock serial console. The previous PA2–PA3 single-probe wiring and its 11-byte protocol are superseded: **do not retain the old probe wiring with this source**.

## Measurement principle and its limits

For one selected probe:

1. Enable the internal pull-up on PA0 (or PA1), drive PB12 (or PB13) low, and sample the sense pin twice.
2. Release all four electrodes. Enable the sense pin's internal pull-down, drive the opposite electrode high, and sample twice again.
3. Release all four pins to analog/no-pull. Repeat for the other probe.

The sense electrode is never a strong output. Nominal phases are 100 µs each. TIM6 supplies a 1 MHz timer; ADC starts are at approximately 20 and 60 µs, with about 21.6 µs conversion time at the pinned 8 MHz ADC clock. Interrupts are masked for one pulse pair, approximately 200 µs, with interrupts restored between channels. All excitation waits are bounded, including a stopped timer. Every normal error path releases the electrodes, and a failed first conversion still receives the reverse phase, run for the same duration the forward phase measured rather than its own nominal length; a truncated forward phase that ran full length on the reverse side would otherwise leave net DC across the electrodes, which the new `0x10` flag reports.

ST DS10689 Table 60 gives internal pull resistances of **25–65 kΩ**, typically 45 kΩ. These are weak bias elements with a MOS contribution, not precision references. Their effective values, voltage dependence and drift must be characterized. At 3.6 V, the ideal minimum-resistance short-circuit excitation is about 144 µA. This is a calculated circuit bound, not a measured current specification for this design.

With full-scale code `F = 4095`, the ideal resistive-load equations are:

```text
forward: R = R_pullup   × forward_code / (F − forward_code)
reverse: R = R_pulldown × (F − reverse_code) / reverse_code
```

The reverse equation differs from the forward equation. The decoder averages the two resistance estimates only after separate calibration. Internal pull asymmetry means **equal pulse durations do not establish equal charge**. Cable capacitance, the enabled digital input buffer, ADC source impedance, sensor electrochemistry, soil coupling and charge imbalance can invalidate the method even if these divider equations work with a resistor. Passing the software tests does not resolve any of those issues.

If the ADC-with-pull experiment fails, or the sensor cannot meet the acceptance checks below, this implementation does not establish that two reliable probes are possible under the no-added-hardware constraint. It does not silently substitute an interface board or present nominal 45 kΩ as a calibration.

## Soil temperature: DS18B20 default, Reckenholz fallback

A fixed annual constant biases soil-water tension by season. Holding measured resistance constant and swapping only the temperature fed into the IRROMETER equations, a fixed 12.5 °C against the true monthly soil temperature at Reckenholz gives this error:

| R (Ω) | kPa at 12.5 °C | at 3.26 °C (Jan) | at 22.09 °C (Jul) | Jan error | Jul error |
|---|---|---|---|---|---|
| 3,000 | 16.7 | 14.7 | 19.5 | +14% | −14% |
| 9,000 | 43.1 | 33.9 | 52.9 | +27% | −19% |
| 12,700 | 61.9 | 48.2 | 76.7 | +28% | −19% |
| 28,000 | 151.9 | 115.0 | 193.3 | +32% | −21% |

Irrigation decisions on this fleet sit in the 20–80 kPa band, which corresponds to roughly 3–13 kΩ at 12.5 °C. Every row in that band carries a seasonal bias larger than the calibration error the bench acceptance checks below exist to bound. That bias is the reason the DS18B20 was added: a probe reading the actual soil removes it, where a better-chosen constant only narrows it.

The fallback, used when the DS18B20 does not answer, is an arithmetic mean of MeteoSwiss's daily **20 cm soil-temperature** observations at **REH, Zürich/Affoltern**, at Reckenholz, over **2016–2025**:

- 3,653 of 3,653 calendar days present, no missing values or duplicate dates.
- Mean of daily means: **12.5210786 °C**, rounded to 12.5 °C.
- Cross-check: average of the official rounded yearly means is 12.48 °C, also rounding to 12.5 °C.

| Month | Mean 20 cm soil temp (°C) | Daily observations |
|---|---|---|
| Jan | 3.26 | 310 |
| Feb | 4.08 | 283 |
| Mar | 6.32 | 310 |
| Apr | 10.72 | 300 |
| May | 15.31 | 310 |
| Jun | 20.45 | 300 |
| Jul | 22.09 | 310 |
| Aug | 21.93 | 310 |
| Sep | 18.59 | 300 |
| Oct | 13.63 | 310 |
| Nov | 8.6 | 300 |
| Dec | 4.79 | 310 |

This is a recent-decade annual site estimate, not a measured probe temperature or an official homogenized climate normal. Installation cover and soil conditions can differ from the station. The daily series and this monthly table are in `data/reckenholz-20cm-monthly-means.csv` and `data/reckenholz-20cm-2016-2025.csv`. **Source: MeteoSwiss.**

Change `WM_DEFAULT_TEMP_CENTI_C` at build time to adjust the fallback, or set the per-device decoder variable `soil_temperature_c` (for example, `"10.0"`) to override it. The override only fills the gap when the firmware did not report a measured value: a fitted, working DS18B20 is never shadowed by a stale site estimate. `-32768` in the payload means unknown temperature. Zero is accepted; blank, nonnumeric or out-of-range explicit overrides are rejected rather than silently replaced.

One deliberate trade-off in the firmware's own DS18B20 guard (see below): a genuine soil reading of exactly 0.00 °C is indistinguishable from the failure artefact it exists to catch, so it is discarded too, and the frame falls back to the estimate with the probe-failed bit set. Soil at 0 °C is frozen and tension is not meaningful there, so this is accepted rather than closed.

### Die temperature

MCU die temperature is transmitted alongside soil temperature, from ADC channel 18 against VREFINT. It exists to characterize drift in the internal pull-up and pull-down: both are MOSFETs, and their effective resistance moves with die temperature and supply voltage, which is exactly what the divider calibration in this document depends on holding still. A one-time bench fit at one temperature will not hold in the field if that drift is large.

Die temperature is not soil temperature. The sensor sits on the board, inside an above-ground enclosure, and tracks ambient plus self-heating, not the soil the WATERMARK probes are buried in. No compensation is applied: this change transmits the measurement so the drift can be characterized on the bench, and deriving a correction curve without that bench data would bypass the same calibration discipline this document enforces everywhere else.

## Build and integration

Apply this package to a fresh checkout of the pinned Dragino source:

```sh
git clone https://github.com/dragino/LoRa_STM32.git
git -C LoRa_STM32 checkout b87de798f7b224888cf01b03631ba40cd691e193
python3 tools/integrate.py LoRa_STM32
```

Run the final command from this package directory. Alternatively apply `dragino-watermark.patch` to the same clean commit; do not apply both methods. Open the upstream Keil project:

```text
LoRa_STM32/STM32CubeExpansion_LRWAN/Projects/Multi/Applications/LoRa/
DRAGINO-LRWAN(AT)/MDK-ARM/STM32L072CZ-Nucleo/Lora.uvprojx
```

The selected target defines `REGION_EU868` and `USE_WATERMARK`, and uses STM32L072CZ. It expects ARM Compiler 5.06 and the appropriate STM32L0 device pack. The package checks affected files with ARM GCC; this does not establish an ARM Compiler 5 link. `DEBUG` is prohibited at compile time because Dragino's debug outputs own PB12/PB13.

The integration replaces normal measurement uplinks, bypasses stock sensor initialization, and makes `AT+GETSENSORVALUE=0` print the two WATERMARK channels' raw values. `AT+GETSENSORVALUE=1` requests the normal custom measurement uplink. Stock sensor modes do not select additional sensors in this image. The normal serial mapping, LoRaWAN credentials and provisioning paths are retained. The upstream battery-reporting local-variable typo is fixed. `hadc.Init.LowPowerFrequencyMode` is now derived from `HAL_RCC_GetPCLK1Freq()` instead of hardcoded, which incidentally corrects the stock battery-measurement path too: it previously set that mode for an 8 MHz ADC clock, against ST guidance, on every reading including the ones this package never touches.

This package carries the same bounded LSI-capture watchdog fix that this branch integrates, applied by `integrate.py` (and present in `dragino-watermark.patch`) directly against the pinned upstream `iwdg.c`/`iwdg.h`. See `README-watermark.md`'s build section for the fix's rationale and margin analysis.

Before flashing a future complete image, preserve the existing image, configuration and provisioning keys. Disconnect probes during programming and use the existing programming interface. During buried-probe tests, keep the node battery isolated; an attached grounded console/programmer can introduce an unwanted path. Hardware flashing, full-link size checks, LoRaWAN operation and power consumption remain pending.

## Uplink and decoder

Install `decoder.js` as the TTN/ChirpStack `decodeUplink` formatter. Measurement messages use **FPort 11**, **27 bytes**, protocol **0xA2**, profile **3**. All words are big-endian. The prior 24-byte profile 2 frame on FPort 10 never flew on hardware; it is rejected outright, the same way the older 11-byte single-probe packet already is.

| Bytes | Field |
|---|---|
| 0 | Protocol tag `0xA2` |
| 1 | Circuit profile `3` |
| 2–3 | Supply (VDDA) in mV, uint16 |
| 4–5 | Soil temperature, centi-°C, int16, `-32768` unknown |
| 6–7 | Die temperature, centi-°C, int16, `-32768` unknown |
| 8 | Status byte |
| 9–17 | Probe 1: flags, forward early, forward late, reverse early, reverse late |
| 18–26 | Probe 2, same layout |

Invalid ADC sample = `0xFFFF`. At 27 bytes the frame fits EU868 DR0, whose application payload limit is 51 bytes. Bytes 2–3 carry no new cost: `batteryLevel_mV` is already derived from VREFINT against `VDDA_VREFINT_CAL`, so it is VDDA, the same quantity the pull-drift characterization needs.

### Status byte

| Bits | Meaning |
|---|---|
| 0–1 | Soil temperature source: 0 unknown, 1 firmware constant, 2 DS18B20 measured, 3 reserved |
| 2 | DS18B20 read attempted and yielded no valid value |
| 3 | Die temperature invalid |
| 4–7 | Reserved, must be zero |

Bit 2 cannot tell an absent probe from a broken one: a missing presence pulse looks the same either way. It reports only that a read was attempted and produced no usable number.

### Per-probe flags

`0x01` ADC error, `0x02` timing error, `0x04` unsettled, `0x08` setup/clock error, `0x10` charge imbalance (new), `0x20` experimental circuit (always set). `0x40 assumed temperature` no longer exists: temperature provenance is a property of the frame, not of a probe, and it lives in the status byte alone now. The decoder rejects any frame with `0x40` or `0x80` set on a probe. Invalid sample = `0xFFFF`. Unknown tags, profiles or status/flag bits and malformed bytes are rejected; stock status messages retain their formats and need separate routing if used.

`0x10` compares the two phase lengths, both measured by the same TIM6, so it cannot see every timer fault: a fully stalled timer gives a forward phase of roughly the spin-limit duration and a reverse phase of roughly zero, raising only `WM_TIMING_ERROR`. The residual charge left on the electrodes in that case is negligible, on the order of 0.2 µC per cycle.

Outputs are `sensor_1` and `sensor_2`, each with raw codes, status, resistance and tension fields, plus top-level `temperature_c`, `temperature_source` (`probe`, `firmware_estimate`, `server_estimate` or `unknown`), `die_temperature_c` and `die_temperature_valid`. A failure on one channel leaves the other independently decodable. Resistance and tension are initially null. An `unsettled` sample keeps its resistance estimates and only suppresses tension, so a long-cable or wet-soil bench run does not collapse into a wall of discarded data; ADC error, timing error, setup error and charge imbalance (`0x1B`) still discard the sample outright, because those mean the pulse timing itself cannot be trusted. Short detection matches open detection's `||`, tripping only below roughly 60 Ω; at 550 Ω the forward code runs 34 to 88 across the full 25–65 kΩ pull range, so no legitimate saturated reading is at risk. A frame decoded with a measured temperature reports `ok`; one decoded with an estimate reports `ok_estimated_temperature`, so the edge can render the difference instead of hiding it behind a configuration flag.

After bench characterization, set **per-device** variables:

| Variable | Meaning |
|---|---|
| `watermark_1_pullup_ohm` | Measured effective PA0 pull-up resistance |
| `watermark_1_pulldown_ohm` | Measured effective PA0 pull-down resistance |
| `watermark_2_pullup_ohm` | Measured effective PA1 pull-up resistance |
| `watermark_2_pulldown_ohm` | Measured effective PA1 pull-down resistance |
| `watermark_bench_validated` | Boolean `true` or string `"true"`, only after the acceptance checks pass |
| `soil_temperature_c` | Optional site estimate; used only when the firmware value is not a measurement, so it never overrides a working probe |

For a platform without device variables, edit `WM_DEVICE_CONFIG` separately for each node. Missing calibration gives `calibration_required`; invalid values give `calibration_invalid`; valid calibration without the validation flag gives `bench_validation_required` and still no tension. Accepted effective pull values are 25,000–65,000 Ω. An out-of-range result needs investigation rather than clipping. A software flag records a human validation decision; it does not perform that validation.

With accepted calibration and validation, the decoder uses IRROMETER's piecewise resistance/temperature equations for **positive soil-water tension in kPa** (equivalent to centibars). This is not volumetric moisture percentage. It suppresses tension for acquisition errors, more than 15% polarity disagreement, less than 300 Ω, near-rail open/overrange conditions, unknown/invalid temperature, and results beyond the 200SS's 200 kPa range. The prototype settling threshold is max(6 codes, 2% of the sensed differential voltage), assessed independently in each direction.

## Verification and remaining bench work

Completed software checks are recorded in `VALIDATION.txt`. Reproduce them from this package directory:

```sh
mkdir -p build
gcc -std=c99 -Wall -Wextra -Werror -Ifirmware firmware/wm_core.c tests/test_core.c -o build/test_core
./build/test_core
gcc -std=c99 -Wall -Wextra -Werror tests/test_iwdg_guard.c -o build/test_iwdg_guard
./build/test_iwdg_guard
node tests/test_decoder.js
python3 tools/check_arm.py LoRa_STM32 --cc arm-none-eabi-gcc --out build/arm
```

Before enabling moisture values:

1. Verify the board marking and component population, especially PA1 R15 NC and the four proposed WATERMARK nets. Check the v2.3a delta before treating the v2.3 map as exact. Confirm the DS18B20 data-line pull-up is present before concluding a DS18B20 is faulty: the MCU does not supply one. A floating bus does not reliably look like the `-32768` unknown sentinel in the payload — it can produce an all-zero scratchpad that the vendor driver's own CRC check accepts, which is exactly why `wm_ds18b20_to_centi_c` rejects an exact 0.00 °C reading (and an exact 85.0 °C power-on artefact) rather than trusting either as measured.
2. With no WATERMARK attached, demonstrate that each ADC reads the divided voltage in input mode with its pull enabled. A zero/stuck code or disabling of the pull is a failed feasibility test.
3. Use known bench loads across approximately 550 Ω, 1 kΩ, 5 kΩ, 10 kΩ and 30 kΩ, plus open and short, independently on both channels. These are temporary test equipment, not deployment components. Fit each effective pull and check that one value per direction predicts the entire intended range. Ideal estimates from one known load are `Rpu = Rload × (4095 − forward)/forward` and `Rpd = Rload × reverse/(4095 − reverse)`. One-point fitting alone does not demonstrate adequate accuracy or linearity.
4. Scope both electrodes with an isolated/differential arrangement. Check phase timing, settling, idle differential voltage, charge imbalance and absence of DC between cycles. The second probe must remain released during the first probe's reading. Unequal charge may require a different waveform; it is not corrected by changing the decoder resistances.
5. Compare conditioned WATERMARK probes with a trusted reader across wet/intermediate/dry states, the actual cable lengths, supply range and soil temperatures. Test both probes in the same wet soil and one disconnected/shorted while the other is measured. Determine whether coupling changes either result. Check that the DS18B20 reads plausibly against a reference thermometer at probe depth. Establish acceptable error for the intended irrigation decisions before accepting this circuit.
6. Complete the firmware link, then verify reset/STOP behavior, acquisition-fault recovery, serial operation, EU868 joins/uplinks and whole-node current, including the current cost of the DS18B20 read's roughly 74 s of added daily awake time at a 15-minute uplink interval. That cost has not been measured. No battery-life claim is made.

A failed electrical check leaves the no-added-hardware goal unresolved. Do not turn on the validation flag to bypass it.

## Sources and licenses

- [OSI hardware review](https://github.com/Open-Smart-Irrigation/osi-os/blob/c37207b30b002fb79da8ae57253d78c04613b6a5/docs/hardware/lsn50-chameleon-i2c-integration-review-2026-08-17.md): documented fleet revision, net audit and remaining revision uncertainties. Its Chameleon interface recommendations are separate from this new WATERMARK experiment.
- [Dragino hardware](https://github.com/dragino/Lora/tree/bedb6aa693d885cf32e7524d60be61a4ae11885c/LSN50): schematics and hardware change log.
- [Dragino firmware](https://github.com/dragino/LoRa_STM32/tree/b87de798f7b224888cf01b03631ba40cd691e193): pinned source and Keil project.
- [ST DS10689](https://www.st.com/resource/en/datasheet/stm32l072cz.pdf): pin/ADC mapping, internal pull range and ADC electrical specifications.
- [ST RM0376](https://www.st.com/resource/en/reference_manual/dm00108281.pdf), §9.3.2 and §9.3.12: ADC analog-mode configuration and hardware disabling of pulls in analog mode. The proposed digital-input acquisition is an experimental inference, not an ST-approved measurement method.
- [IRROMETER integration](https://www.irrometer.com/200ss.html): excitation, isolation, temperature compensation and resistance equations. No vendor approval of this custom circuit is implied.
- [MeteoSwiss open data](https://opendatadocs.meteoswiss.ch/a-data-groundbased/a1-automatic-weather-stations), [REH daily observations](https://data.geo.admin.ch/ch.meteoschweiz.ogd-smn/reh/ogd-smn_reh_d_historical.csv) and [parameter definitions](https://data.geo.admin.ch/ch.meteoschweiz.ogd-smn/ogd-smn_meta_parameters.csv). Source: MeteoSwiss. The mean reported here is our calculation.
- [Agroscope Reckenholz station context](https://www.agroscope.admin.ch/dam/agroscope/de/dokumente/themen/umwelt-ressourcen/gewaesserschutz/masterarbeit-sturzenegger.pdf.download.pdf/Sturzenegger_%20Masterarbeit%20Lysimeter.pdf), §3: identifies REH Zürich/Affoltern at Reckenholz and its 20 cm soil-temperature measurements.

Original code is MIT-licensed; see `LICENSE`. Upstream code and the integration patch retain upstream notices. MeteoSwiss data requires source attribution and is not relicensed as original code.
