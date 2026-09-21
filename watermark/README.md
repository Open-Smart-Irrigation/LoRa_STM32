# Two WATERMARK probes on Dragino LSN50v2 — experimental source

This package targets **two IRROMETER WATERMARK 200SS probes, the OSI-documented LSN50 v2.3a board, EU868, and an estimated soil temperature of 12.5 °C for Reckenholz at 20 cm**. It adds no deployment components: each probe connects by its two existing leads.

**This is an experiment to establish feasibility, not a working-device claim.** The two-channel acquisition code, decoder, integration patch and software tests are provided. The circuit relies on reading the ADC while its pin is a digital input with an internal pull enabled. ST prescribes analog mode for normal ADC operation, but that mode disables the internal pulls. Consequently the proposed combination requires a physical bench check and has no established accuracy specification. By default the decoder returns raw readings and `calibration_required`, with no resistance or soil-water-tension value. No complete firmware binary or hardware validation is supplied.

## Board evidence and proposed wiring

The [OSI integration review dated 2026-08-17](https://github.com/Open-Smart-Irrigation/osi-os/blob/c37207b30b002fb79da8ae57253d78c04613b6a5/docs/hardware/lsn50-chameleon-i2c-integration-review-2026-08-17.md), sections 1.3, 2 and 9, identifies the fleet sample as **v2.3a**, with a physical observation of C1. It uses the published v2.3 schematic and explicitly leaves the full v2.3-to-v2.3a delta unconfirmed. I found no supporting revision 3.7 in that evidence. The v2.3a population assumptions below remain to be checked on an actual board.

| Probe | One lead | Other lead | Acquisition |
|---|---|---|---|
| 1 | PA0 | PB12 | ADC_IN0; PB12 drives the opposite electrode |
| 2 | PA1 | PB13 | ADC_IN1; PB13 drives the opposite electrode |

Use signal labels, not connector position numbers. Either WATERMARK lead may be used at either end of its pair. No probe lead connects to VDD, +5 V or GND. PA1's R15 must be **unpopulated (NC)**, as documented. PA0, PA1, PB12 and PB13 must have no other attached device or fitted bias resistor. The existing ESD parts remain in circuit.

The proposed four pins avoid PA4, PB14 and PB15, whose v2.3 RC networks would load the measurement. PA2/PA3 remain the stock serial console. The previous PA2–PA3 single-probe wiring and its 11-byte protocol are superseded: **do not retain the old probe wiring with this source**.

## Measurement principle and its limits

For one selected probe:

1. Enable the internal pull-up on PA0 (or PA1), drive PB12 (or PB13) low, and sample the sense pin twice.
2. Release all four electrodes. Enable the sense pin's internal pull-down, drive the opposite electrode high, and sample twice again.
3. Release all four pins to analog/no-pull. Repeat for the other probe.

The sense electrode is never a strong output. Nominal phases are 100 µs each. TIM6 supplies a 1 MHz timer; ADC starts are at approximately 20 and 60 µs, with about 21.6 µs conversion time at the pinned 8 MHz ADC clock. Interrupts are masked for one pulse pair, approximately 200 µs, with interrupts restored between channels. All excitation waits are bounded, including a stopped timer. Every normal error path releases the electrodes, and a failed first conversion still receives the reverse phase.

ST DS10689 Table 60 gives internal pull resistances of **25–65 kΩ**, typically 45 kΩ. These are weak bias elements with a MOS contribution, not precision references. Their effective values, voltage dependence and drift must be characterized. At 3.6 V, the ideal minimum-resistance short-circuit excitation is about 144 µA. This is a calculated circuit bound, not a measured current specification for this design.

With full-scale code `F = 4095`, the ideal resistive-load equations are:

```text
forward: R = R_pullup   × forward_code / (F − forward_code)
reverse: R = R_pulldown × (F − reverse_code) / reverse_code
```

The reverse equation differs from the forward equation. The decoder averages the two resistance estimates only after separate calibration. Internal pull asymmetry means **equal pulse durations do not establish equal charge**. Cable capacitance, the enabled digital input buffer, ADC source impedance, sensor electrochemistry, soil coupling and charge imbalance can invalidate the method even if these divider equations work with a resistor. Passing the software tests does not resolve any of those issues.

If the ADC-with-pull experiment fails, or the sensor cannot meet the acceptance checks below, this implementation does not establish that two reliable probes are possible under the no-added-hardware constraint. It does not silently substitute an interface board or present nominal 45 kΩ as a calibration.

## Reckenholz temperature estimate

The default is **12.5 °C**, based on an arithmetic mean of MeteoSwiss's daily **20 cm soil-temperature** observations at **REH, Zürich/Affoltern**, at Reckenholz, over **2016–2025**:

- 3,653 of 3,653 calendar days present, no missing values or duplicate dates.
- Mean of daily means: **12.5210786 °C**, rounded to 12.5 °C.
- Cross-check: average of the official rounded yearly means is 12.48 °C, also rounding to 12.5 °C.

This is a recent-decade annual site estimate, not a measured probe temperature or an official homogenized climate normal. The daily-based monthly averages range from **3.26 °C in January to 22.09 °C in July**; a fixed annual value will bias seasonal compensation. Installation cover and soil conditions can differ from the station. The input values, monthly averages and source provenance are in `data/`. **Source: MeteoSwiss.**

Change `WM_DEFAULT_TEMP_CENTI_C` at build time, or override the decoder with the per-device variable `soil_temperature_c` (for example, `"10.0"`). Zero is accepted; blank, nonnumeric or out-of-range explicit overrides are rejected rather than silently replaced. `-32768` in the payload means unknown temperature. The chosen temperature is always reported as estimated for this hardware profile. MCU die temperature is not used.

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

The integration replaces normal measurement uplinks, bypasses stock sensor initialization, and makes `AT+GETSENSORVALUE=0` print the two WATERMARK channels' raw values. `AT+GETSENSORVALUE=1` requests the normal custom measurement uplink. Stock sensor modes do not select additional sensors in this image. The normal serial mapping, LoRaWAN credentials and provisioning paths are retained. The upstream battery-reporting local-variable typo is fixed, and the ADC low-frequency option is disabled for the 8 MHz measurement clock.

Before flashing a future complete image, preserve the existing image, configuration and provisioning keys. Disconnect probes during programming and use the existing programming interface. During buried-probe tests, keep the node battery isolated; an attached grounded console/programmer can introduce an unwanted path. Hardware flashing, full-link size checks, LoRaWAN operation and power consumption remain pending.

## Uplink and decoder

Install `decoder.js` as the TTN/ChirpStack `decodeUplink` formatter. Measurement messages use **FPort 10**, **24 bytes**, protocol **0xA2**, profile **2**. All words are big-endian.

| Bytes | Field |
|---|---|
| 0 | Protocol tag 0xA2 |
| 1 | Circuit profile 2 |
| 2–3 | Supply estimate, mV |
| 4–5 | Signed estimated soil temperature × 100 |
| 6 | Probe 1 flags |
| 7–8, 9–10 | Probe 1 forward early and late ADC codes |
| 11–12, 13–14 | Probe 1 reverse early and late ADC codes |
| 15 | Probe 2 flags |
| 16–17, 18–19 | Probe 2 forward early and late ADC codes |
| 20–21, 22–23 | Probe 2 reverse early and late ADC codes |

Per-probe flags: `0x01` ADC error, `0x02` timing error, `0x04` unsettled, `0x08` setup/clock error, `0x20` experimental circuit, `0x40` assumed temperature. The firmware always includes the last two flags. Invalid sample = `0xFFFF`. Unknown tags, profiles or flags and malformed bytes are rejected. The old one-probe packet is rejected explicitly by length/tag; stock status messages retain their formats and need separate routing if used.

Outputs are `sensor_1` and `sensor_2`, each with raw codes, status, resistance and tension fields. A failure on one channel leaves the other independently decodable. Resistance and tension are initially null. After bench characterization, set **per-device** variables:

| Variable | Meaning |
|---|---|
| `watermark_1_pullup_ohm` | Measured effective PA0 pull-up resistance |
| `watermark_1_pulldown_ohm` | Measured effective PA0 pull-down resistance |
| `watermark_2_pullup_ohm` | Measured effective PA1 pull-up resistance |
| `watermark_2_pulldown_ohm` | Measured effective PA1 pull-down resistance |
| `watermark_bench_validated` | Boolean `true` or string `"true"`, only after the acceptance checks pass |
| `soil_temperature_c` | Optional site estimate overriding the packet temperature |

For a platform without device variables, edit `WM_DEVICE_CONFIG` separately for each node. Missing calibration gives `calibration_required`; invalid values give `calibration_invalid`; valid calibration without the validation flag gives `bench_validation_required` and still no tension. Accepted effective pull values are 25,000–65,000 Ω. An out-of-range result needs investigation rather than clipping. A software flag records a human validation decision; it does not perform that validation.

With accepted calibration and validation, the decoder uses IRROMETER's piecewise resistance/temperature equations for **positive soil-water tension in kPa** (equivalent to centibars). This is not volumetric moisture percentage. It suppresses tension for acquisition errors, more than 15% polarity disagreement, less than 300 Ω, near-rail open/overrange conditions, unknown/invalid temperature, and results beyond the 200SS's 200 kPa range. The prototype settling threshold is max(6 codes, 2% of the sensed differential voltage), assessed independently in each direction.

## Verification and remaining bench work

Completed software checks are recorded in `VALIDATION.txt`. Reproduce them from this package directory:

```sh
mkdir -p build
gcc -std=c99 -Wall -Wextra -Werror -Ifirmware firmware/wm_core.c tests/test_core.c -o build/test_core
./build/test_core
node tests/test_decoder.js
python3 tools/check_arm.py LoRa_STM32 --cc arm-none-eabi-gcc --out build/arm
```

Before enabling moisture values:

1. Verify the board marking and component population, especially PA1 R15 NC and the four proposed nets. Check the v2.3a delta before treating the v2.3 map as exact.
2. With no WATERMARK attached, demonstrate that each ADC really reads the divided voltage in input mode with its pull enabled. A zero/stuck code or disabling of the pull is a failed feasibility test.
3. Use known bench loads across approximately 550 Ω, 1 kΩ, 5 kΩ, 10 kΩ and 30 kΩ, plus open and short, independently on both channels. These are temporary test equipment, not deployment components. Fit each effective pull and check that one value per direction predicts the entire intended range. Ideal estimates from one known load are `Rpu = Rload × (4095 − forward)/forward` and `Rpd = Rload × reverse/(4095 − reverse)`. One-point fitting alone does not demonstrate adequate accuracy or linearity.
4. Scope both electrodes with an isolated/differential arrangement. Check phase timing, settling, idle differential voltage, charge imbalance and absence of DC between cycles. The second probe must remain released during the first probe's reading. Unequal charge may require a different waveform; it is not corrected by changing the decoder resistances.
5. Compare conditioned WATERMARK probes with a trusted reader across wet/intermediate/dry states, the actual cable lengths, supply range and soil temperatures. Test both probes in the same wet soil and one disconnected/shorted while the other is measured. Determine whether coupling changes either result. Establish acceptable error for the intended irrigation decisions before accepting this circuit.
6. Complete the firmware link, then verify reset/STOP behavior, acquisition-fault recovery, serial operation, EU868 joins/uplinks and whole-node current. No battery-life claim is made.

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
