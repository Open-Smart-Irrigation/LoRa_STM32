#!/usr/bin/env node
/* Decode the IM6 V2 frames with the stock gateway decoder, unchanged.
 *
 *   node tests/check_im6_v2_decoder.js <dragino_lsn50_decoder.js> [build/test_chameleon_im6]
 *
 * The frames come from the C encoder (test_chameleon_im6 --emit-frames), not from
 * hand-copied arrays. The decoder is osi-os
 * conf/full_raspberrypi_bcm27xx_bcm2712/files/usr/share/node-red/codecs/dragino_lsn50_decoder.js,
 * read only; pass any copy of it. Not part of `make test` because it needs that file. */
"use strict";
const fs = require("fs");
const vm = require("vm");
const assert = require("assert");
const cp = require("child_process");

const decoderPath = process.argv[2];
const emitter = process.argv[3] || "tests/build/test_chameleon_im6";
if (!decoderPath) { console.error("usage: check_im6_v2_decoder.js <decoder.js> [emitter]"); process.exit(2); }

const ctx = {};
vm.createContext(ctx);
vm.runInContext(fs.readFileSync(decoderPath, "utf8"), ctx);
const decode = (hex) => ctx.Decode(2, Array.from(Buffer.from(hex, "hex")), {});

const frames = {};
for (const line of cp.execFileSync(emitter, ["--emit-frames"], { encoding: "utf8" }).trim().split("\n")) {
  const [name, hex] = line.split(" ");
  frames[name] = hex;
}

const ID = "286D6ADB0F0000F1";
const NULL = "NULL";
// Healthy mock readings: comp 1100 / 10000 / 101200, 19.87 degC, battery 3300 mV.
const base = {
  Chameleon_Payload_Version: 2, BatV: 3.3, ADC_CH0V: 1.01, ADC_CH1V: 2.02, ADC_CH4V: 3.03,
  Chameleon_Data_Invalid: false, Chameleon_Temp_Fault: false, Chameleon_ID_Fault: false,
  Chameleon_CH1_Open: false, Chameleon_CH2_Open: false, Chameleon_CH3_Open: false,
  Chameleon_TempC: 19.87, Chameleon_R1_Ohm_Comp: 1100, Chameleon_R2_Ohm_Comp: 10000, Chameleon_R3_Ohm_Comp: 101200,
  Chameleon_Array_ID: ID, Chameleon_Status_Flags: 0,
};
const invalid = {
  ...base, Chameleon_Data_Invalid: true, Chameleon_Status_Flags: 1,
  Chameleon_CH1_Open: null, Chameleon_CH2_Open: null, Chameleon_CH3_Open: null,
  Chameleon_TempC: NULL, Chameleon_R1_Ohm_Comp: NULL, Chameleon_R2_Ohm_Comp: NULL, Chameleon_R3_Ohm_Comp: NULL,
  Chameleon_Array_ID: NULL,
};
const expected = {
  healthy: base,
  raw_only_open_ch2: { ...base, Chameleon_CH2_Open: true, Chameleon_R2_Ohm_Comp: NULL },
  comp_open_ch1: { ...base, Chameleon_CH1_Open: true, Chameleon_R1_Ohm_Comp: NULL },
  ref_edge: base,
  gross_ref: invalid,
  ref_nack: base,
  ref_timeout: invalid,
  no_fresh: invalid,
  probe_not_ok: { ...invalid, Chameleon_Temp_Fault: true, Chameleon_ID_Fault: true, Chameleon_Status_Flags: 7 },
  all_ff_rom: { ...base, Chameleon_ID_Fault: true, Chameleon_Array_ID: NULL, Chameleon_Status_Flags: 4 },
  sentinel_temp: { ...base, Chameleon_Temp_Fault: true, Chameleon_TempC: NULL, Chameleon_Status_Flags: 2 },
  finite_9999998_flag_open_ch3: { ...base, Chameleon_CH3_Open: true, Chameleon_R1_Ohm_Comp: 9999998,
                                  Chameleon_R3_Ohm_Comp: NULL },
  all_open: { ...base, Chameleon_CH1_Open: true, Chameleon_CH2_Open: true, Chameleon_CH3_Open: true,
              Chameleon_R1_Ohm_Comp: NULL, Chameleon_R2_Ohm_Comp: NULL, Chameleon_R3_Ohm_Comp: NULL },
  negative_temp: { ...base, Chameleon_TempC: -12.5, Chameleon_CH2_Open: true, Chameleon_R2_Ohm_Comp: NULL },
};

let n = 0;
for (const name of Object.keys(expected)) {
  assert.ok(frames[name], `no frame emitted for ${name}`);
  assert.strictEqual(frames[name].length, 64, `${name}: 32 bytes`);
  assert.strictEqual(frames[name].slice(16, 18), "02", `${name}: version byte`);
  assert.strictEqual(parseInt(frames[name].slice(18, 20), 16) & 0xF8, 0, `${name}: byte 9 holds only bits 0-2`);
  const d = decode(frames[name]);
  for (const k of Object.keys(expected[name])) {
    assert.deepStrictEqual(d[k], expected[name][k], `${name}: ${k} = ${JSON.stringify(d[k])}`);
  }
  assert.ok(!("Chameleon_R1_Ohm_Raw" in d) && !("Chameleon_Ref_Ohm" in d), `${name}: no raw/ref fields in V2`);
  n++;
}
for (const name of Object.keys(frames)) assert.ok(name in expected, `unchecked frame ${name}`);
console.log(`im6 V2 decoder check OK (${n} frames)`);
