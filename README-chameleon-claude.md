# LSN50 + VIA Chameleon I2C Rollout Notes

This fork adds a standalone Chameleon-only firmware variant for the Dragino
LSN50. It uses the LSN50 MOD=3 sampling/uplink path for a VIA Chameleon I2C
read and emits a 44-byte stock-MOD=3-aligned payload on the configured Dragino
application port, default FPort 2.

## Build Variants

| Target | Defines / overrides | Payload |
|---|---|---|
| `chameleon` | `-UUSE_SHT -DUSE_CHAMELEON` | 44-byte stock-aligned Chameleon payload, configured/default port |
| `chameleon-dummy` | `-UUSE_SHT -DUSE_CHAMELEON -DCHAMELEON_DUMMY` | Same shape; canned values, no I2C |
| `chameleon-im6` | `-UUSE_SHT -DUSE_CHAMELEON -DCHAMELEON_IM6` | 32-byte V2 payload (ordinary FPort 2 frame) for the VIA IM6 module |
| `chameleon-im6-dummy` | `... -DCHAMELEON_IM6 -DCHAMELEON_DUMMY` | V2 frame with canned values (R2 connected, 10000 ohm), no I2C |
| `chameleon-im6-diag` | `... -DCHAMELEON_IM6 -DCHAMELEON_IM6_DIAG` | Bench only, not an uplink image: no LoRa stack, no join, no uplink; UART capture every 60 s |

The `chameleon` images are for the IM1/IM5 reader (V1 payload). The
`chameleon-im6` images are for the IM6 module (V2 payload); do not flash one
on the other's hardware.

Build with:

```bash
./build/build.sh chameleon
./build/build.sh chameleon-dummy
./build/build.sh chameleon-im6
./build/build.sh chameleon-im6-dummy
./build/build.sh chameleon-im6-diag
```

`build.sh` recompiles every object for each variant into the shared
`build/obj`; build one variant at a time.

### IM6 image

Wiring is the table below: IM6 Vcc on LSN50 VDD, SCL PB6, SDA PB7, no switched
rail. One cycle triggers `0x40`, polls `0x41` every 50 ms and accepts the
reading only after FRESH was seen clear and set again, waits 250 ms, reads
`0x01`, `0x11-0x13`, `0x21-0x23`, `0x30` and last `0x24`. The cycle has a hard
3000 ms budget, each I2C transaction is capped at 50 ms (plus the HAL's 25 ms
bus-busy wait), and a bus timeout re-initialises I2C1. A timeout sets
`TIMEOUT`, a bus fault `I2C_MISSING`; neither sends old values. A NACK on the
reference read (`0x24`) alone keeps the sample with the reference marked not read;
a timeout or busy on it is `I2C_MISSING`, and an exhausted budget is `TIMEOUT`.
Sleeps wait against the same RTC deadline as the transactions and no sample is
accepted after 3000 ms. A status read
with PROBE_OK clear sets `TEMP_FAULT|ID_FAULT` and sends no array ID. A
resistance of 9999999 ohm or more (compensated or raw) sets that channel's
open bit.

The uplink is the ordinary 32-byte V2 frame, which the stock decoder reads.
`chameleon_payload_encode_v2_im6()` translates the IM6 sample at the send
boundary: a channel that is open (compensated or raw at 9999999 ohm or more,
or its open bit) sends exactly 10000000 ohm in its compensated slot, any other
compensated value is sent as read, and byte 9 carries only data invalid
(`0x01`), temp fault (`0x02`) and ID fault (`0x04`). Data invalid is set for
`I2C_MISSING`, `TIMEOUT`, a reference read outside 9500-10500 ohm and a status
read with PROBE_OK clear. Raw readings, the module status and the reference go
to the UART log only (`Chameleon flags:` and `Chameleon IM6 status:` lines),
printed by `AT+GETSENSORVALUE=1` on a joined node, which logs and transmits the same acquisition (before join `Send()` returns before the sensor read).
Frame layout: see `chameleon_payload.h`. To decode a frame set with the stock
gateway decoder: `node tests/check_im6_v2_decoder.js <dragino_lsn50_decoder.js>`
after `make -C tests`.

`HAL_GetTick` is frozen on this target. The IM6 image overrides it in `bsp.c`
only inside one foreground IM6 I2C transaction, where it follows the RTC
measured from that transaction's start; everywhere else it returns `uwTick`.
The legacy images are unchanged and byte-identical to the previous build.
The IM6 transactions go through `chameleon_im6_i2c.c`, which checks NACKF after
every call: the bundled HAL returns OK for a NACKed single data byte and a
timeout for a NACKed read address (the HAL is not edited). A timeout counts as
a clean NACK only when NACKF and STOPF are set and the bus is idle (BUSY
clear); NACKF without a completed STOP, or with the bus still busy, is a bus
timeout and re-initialises I2C1.

The diagnostic image has its own startup: `main()` calls `HW_DiagInit()`, not
`HW_Init()`. It drives the switched 5 V output off, starts the RTC and the
trace UART and arms the watchdog, then opens I2C1 on PB6/PB7. It never reads
the saved configuration, so a saved `AT+MOD` cannot start another sensor or
switch 5 V on, it writes nothing to the EEPROM, and it skips the ADC, SPI,
radio and LoRa stack. It skips the boot probe, logs `0x41` three times before
any trigger, then once per 60 s triggers and logs `0x41` every ~50 ms for
3000 ms. At the first FRESH clear-to-set it dumps `0x01`, `0x11-0x13`,
`0x21-0x23`, `0x24`, `0x30`, `0x42`, and again 500 ms later; with no
transition it says so and dumps once. A bus fault ends the cycle.

Nothing is printed while a capture runs. UART output at 9600 baud costs tens
of milliseconds a line and would move the captures, so each line is recorded
with the time taken at I2C completion (milliseconds from the trigger) and the
whole transcript is printed once the cycle ends (the boot status lines
likewise, after the third read). The record buffer holds 128 lines (2 KiB of
static RAM); a line that does not fit
is counted and reported as `IM6 ovf <n> 0 0`. A UART that does not drain drops
a line after 100 ms; the IWDG is refreshed per line and in the wait.

### Bench capture

Serial console: the LSN50 AT console on LPUART1, PA2 (TX) and PA3 (RX), 9600
baud, 8 data bits, no parity, 1 stop bit (8N1), no flow control. The
diagnostic image only transmits; it ignores input.

The repo documents no flashing method. Flash `build/LSN50-chameleon-im6-diag.bin`
to the LSN50 with whatever SWD or bootloader tool you already use for it, then
check what is on the board against the table below: the image identifies
itself by printing `IM6 st ...` lines within a few seconds of reset and never
a LoRaWAN join line; the file identifies itself by SHA-256
(`sha256sum build/LSN50-chameleon-im6-diag.bin`).

Line format: `IM6 <tag> <a> <b> <c>`, decimal. `rc` is 0 OK, 1 no budget, 2 NACK or
bus error, 3 bus timeout (I2C1 re-initialised).

| Tag | a | b | c |
|---|---|---|---|
| `st` | ms since cycle start | `0x41` status byte, 65535 on a failed read | rc |
| `trig` | ms | 0 | rc |
| `cap` | ms of the FRESH clear-to-set | 0 | 0 |
| `reg` | `(round << 8) \| register` | value (`0x01`: signed, x100 C) | rc (0 on a good read) |
| `id` | round | `0x30` bytes 0-3, little-endian | bytes 4-7 |
| `notrans` | ms | 1 if FRESH was ever seen clear | 0 |
| `done` | ms | 0 | 0 |

Sample, one cycle (R2 connected; `0x42` is read as a 2-byte value):

```
IM6 st 3 7 0
IM6 st 56 7 0
IM6 st 109 7 0
IM6 trig 3 0 0
IM6 st 16 6 0
IM6 st 69 6 0
IM6 st 1021 7 0
IM6 cap 1021 0 0
IM6 reg 1 1987 0
IM6 reg 17 1100 0
IM6 reg 18 10000 0
IM6 reg 19 101200 0
IM6 reg 33 1200 0
IM6 reg 34 10000 0
IM6 reg 35 102200 0
IM6 reg 36 10000 0
IM6 id 0 3681185064 4043309071
IM6 reg 66 0 0
...
IM6 reg 257 1987 0
...
IM6 id 1 3681185064 4043309071
IM6 reg 322 0 0
IM6 done 3016 0 0
```

The first three `st` lines are the boot status (before any trigger); the lines
from `trig` are one cycle. Register `0x24` (`reg 36` and `reg 292`) is the
reference read: a NACK there shows as `reg 36 0 2`. Round-1 dump: `reg 257`
onward, a = 256 + the register number, starting 500 ms after `cap`.

IM6 image SHA-256 (`.bin`). The committed `chameleon-im6` and
`chameleon-im6-dummy` images were built before the V2 change and still send the
41-byte V3 frame; do not flash them. Rebuild both with the ARM toolchain and
replace these two hashes before any bench use. The diag image sends no LoRaWAN uplinks (it prints to the UART).

| Image | SHA-256 |
|---|---|
| `LSN50-chameleon-im6.bin` (stale, V3) | `fd53107b065593d9ad37a0a6a138e082fc049ac3033a668671ab06c6de3e77be` |
| `LSN50-chameleon-im6-dummy.bin` (stale, V3) | `20d0f4063b6d7880aa723eac914009dfa15db3aed9faf57bcdbd436aba73ff83` |
| `LSN50-chameleon-im6-diag.bin` | `6c942687b279229badec3e266da4a5dd13a4622a6e966fe6762c6bc852f62fb6` |

## Wiring

| LSN50 | VIA Chameleon |
|---|---|
| GND | GND |
| VDD (3.3 V) | VCC |
| PB6 | SCL |
| PB7 | SDA |

Power the reader at 3.3 V, never 5 V. The onboard pull-ups would otherwise
pull SDA/SCL to 5 V and risk damaging the STM32.

## Payload

Configured/default FPort 2, big-endian, 44 bytes.

The first 8 bytes keep the stock no-SHT MOD=3 frame: ADCs, status, and the
one-byte `batteryLevel_mV / 100` field. The Chameleon extension starts at
offset 8.

| Offset | Size | Field |
|---|---:|---|
| 0 | 2 | PA0 / oil ADC mV |
| 2 | 2 | PA1 / ADC_1 mV |
| 4 | 2 | PA4 / ADC_2 mV |
| 6 | 1 | stock MOD=3 status byte |
| 7 | 1 | battery / 100 mV |
| 8 | 1 | payload version (`0x01`) |
| 9 | 1 | Chameleon status flags |
| 10 | 2 | soil temperature x100 |
| 12 | 4 | compensated R1 (ohms) |
| 16 | 4 | compensated R2 (ohms) |
| 20 | 4 | compensated R3 (ohms) |
| 24 | 4 | raw R1 (ohms) |
| 28 | 4 | raw R2 (ohms) |
| 32 | 4 | raw R3 (ohms) |
| 36 | 8 | DS18B20 array ID |

Status flag bits: `0` = I2C missing, `1` = timeout, `2` = temp fault
(-127 C), `3` = ID fault (`0xFF` x 8), `4..6` = R1..R3 open
(compensated or raw 10 Mohm sentinel), `7` reserved.

Decoder rule: inspect byte 9 before trusting bytes 10-43. If bit 0 or bit 1 is
set, the Chameleon measurement fields are zero-filled placeholders and the
frame is kept at 44 bytes only so the uplink shape stays fixed.

On Chameleon-only deployments with nothing wired to PA0/PA1/PA4, bytes 0-5
are floating ADC noise and should be ignored downstream. They remain in the
payload only to preserve stock MOD=3 layout.

Stock LSN50 frames are big-endian and use the configured application port.
This firmware preserves that convention. The I2C driver normalizes the
Chameleon slave's little-endian register responses before the payload encoder
writes big-endian uplink bytes.

## kPa Conversion

Resistance to soil-water tension is computed by the server, not the node:

```text
x = ohms / 1000
kPa = a * ln(x) + b * x + c
```

Coefficients ship from VIA on paper; provisioning UX is out of scope for this
firmware version.

## Bring-Up Sequence

1. Build `chameleon-dummy`, flash it, and observe the raw configured/default
   FPort frame in ChirpStack or gateway logs. The first 8 bytes are live stock
   MOD=3 ADC/status/battery fields. The Chameleon extension bytes match the
   canned values: compensated and raw both 1.6 kohm / 100 kohm / 1.6 Mohm,
   `DE AD BE EF DE AD BE EF` ID. That dummy ID is synthetic and intentionally
   does not look like a real DS18B20 ROM code.
2. Build `chameleon`, flash it, and leave the reader disconnected. Expect
   `status_flags & 0x01` set at offset 9 for I2C missing.
   The same flag is expected if the STM32 I2C peripheral fails to initialise;
   the firmware does not hard-hang on that fault.
3. Connect the reader without soil probes. Expect `0x70` at offset 9 for
   R1/R2/R3 open.
4. Connect a real probe set. Expect realistic resistances and clean flags. If
   temp fault bit 2 appears, it refers to the Chameleon-side DS18B20 path
   (`0x01` / `0x30`), not the LSN50 external DS18B20 path.
5. Run a 24-48 h soak.

Cycle time note: one acquisition includes the stock MOD=3 ADC sweep plus a
Chameleon measurement trigger/poll and 11 I2C register reads. A timeout can
add up to 2 s before the uplink; this is acceptable at minute-scale uplink
intervals but should be considered if the transmit interval is shortened.

## Dummy Payload Extension

For `chameleon-dummy`, bytes 8-43 after the variable stock prefix are:

```text
01 00 07 D0 00 00 06 40 00 01 86 A0 00 18 6A 00
00 00 06 40 00 01 86 A0 00 18 6A 00 DE AD BE EF
DE AD BE EF
```

The complete frame shape is:

```text
<adc_pa0_be> <adc_pa1_be> <adc_pa4_be> <mod3_status> <bat_100mv>
01 00 07 D0 00 00 06 40 00 01 86 A0 00 18 6A 00
00 00 06 40 00 01 86 A0 00 18 6A 00 DE AD BE EF
DE AD BE EF
```

## Rollback

- Flash the last known-good LSN50 firmware image for the target device.
- Or flash Dragino stock firmware for the matching LSN50 v2 region.
