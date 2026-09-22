'use strict';
const assert = require('node:assert/strict');
const {decodeUplink, tensionKpa} = require('../decoder');
const word = n => [(n >> 8) & 255, n & 255];
const sample = (r, up=45000, down=60000, flags=0x20) => {
  const a=Math.round(4095*r/(r+up)), b=Math.round(4095*down/(r+down));
  return [flags,...word(a),...word(a),...word(b),...word(b)];
};
const config = {watermark_1_pullup_ohm:45000,watermark_1_pulldown_ohm:60000,
  watermark_2_pullup_ohm:30000,watermark_2_pulldown_ohm:65000,
  watermark_bench_validated:true};
const packet = (one=sample(10000), two=sample(5000,30000,65000),
                soil=1250, status=0x02, die=2345, variables=config) =>
  ({fPort:11, bytes:[0xA2,3,...word(3300),...word(soil),...word(die),status,...one,...two],
    variables});
const run = p => decodeUplink(p).data;
const nominal = run(packet());
assert.equal(nominal.temperature_c,12.5);
// packet()'s default status byte is 0x02 (DS18B20 measured), matching the
// golden 27-byte frame, so the nominal case is a measurement, not an estimate.
assert.equal(nominal.temperature_assumed,false);
assert.equal(nominal.temperature_source,'probe');
assert.equal(nominal.sensor_1.status,'ok');
assert.equal(nominal.sensor_2.status,'ok');
assert.ok(Math.abs(nominal.sensor_1.resistance_ohm-10000)<10);
assert.ok(Math.abs(nominal.sensor_2.resistance_ohm-5000)<10);
assert.ok(Math.abs(nominal.sensor_1.tension_kpa-48)<0.2);
const defaults=packet(); delete defaults.variables;
assert.equal(run(defaults).sensor_1.status,'calibration_required');
assert.equal(run(defaults).sensor_1.resistance_ohm,null);
assert.equal(run(defaults).sensor_2.tension_kpa,null);
for (const validation of [false,undefined,1,'yes','false']) {
  const p=packet();p.variables={...config,watermark_bench_validated:validation};
  assert.equal(run(p).sensor_1.status,'bench_validation_required');
  assert.equal(run(p).sensor_2.tension_kpa,null);
}
const textConfig=packet();textConfig.variables=Object.fromEntries(Object.entries(config).map(([k,v])=>[k,String(v)]));
assert.equal(run(textConfig).sensor_2.status,'ok');
for (const bad of [null,undefined,false,'',' ',[],{},NaN,Infinity,24999,65001]) {
  const p=packet();p.variables={...config,watermark_1_pullup_ohm:bad};
  assert.equal(run(p).sensor_1.status,'calibration_invalid');
  assert.equal(run(p).sensor_1.tension_kpa,null);
  assert.equal(run(p).sensor_2.status,'ok');
}
for (const flag of [1,2,8,0x10]) for (const channel of [1,2]) {
  const p=packet();p.bytes[channel===1?9:18]|=flag;
  assert.equal(run(p)['sensor_'+channel].status,'invalid');
  assert.equal(run(p)['sensor_'+channel].tension_kpa,null);
  assert.equal(run(p)['sensor_'+(3-channel)].status,'ok');
}
assert.equal(run(packet(sample(0))).sensor_1.status,'short_or_abnormally_low');
assert.equal(run(packet(sample(1e9))).sensor_1.status,'open_or_overrange');
const mismatch=packet();mismatch.bytes[16]=8;mismatch.bytes[17]=0;
assert.equal(run(mismatch).sensor_1.status,'polarity_mismatch');
const sentinel=packet();sentinel.bytes[12]=255;sentinel.bytes[13]=255;
assert.equal(run(sentinel).sensor_1.status,'invalid');
assert.equal(run(packet(sample(500))).sensor_1.tension_kpa,0);
assert.equal(run(packet(sample(100000))).sensor_1.status,'outside_200ss_range');
const unknown=packet(undefined,undefined,-32768);
assert.equal(run(unknown).sensor_1.status,'temperature_missing');
assert.equal(run(unknown).temperature_c,null);
for (const temp of [0,'0',10,' 12.5 ',50]) {
  const p={...unknown,variables:{...config,soil_temperature_c:temp}};
  assert.equal(run(p).temperature_c,Number(temp));
  assert.equal(run(p).temperature_source,'server_estimate');
  // unknown's firmware temperature is the -32768 sentinel, so this is never a
  // measurement: the server variable fills the gap and the sensor status
  // must say the temperature behind the tension is an estimate.
  assert.equal(run(p).sensor_1.status,'ok_estimated_temperature');
}
for (const temp of ['', ' ', 'invalid', null, undefined, false, [], {}, NaN, Infinity, -1, 51]) {
  const d=run({...unknown,variables:{...config,soil_temperature_c:temp}});
  assert.equal(d.sensor_1.status,'temperature_configuration_invalid',String(temp));
  assert.equal(d.sensor_2.tension_kpa,null);
}
assert.equal(run(packet(undefined,undefined,-500)).sensor_1.status,'temperature_out_of_range');
assert.ok(decodeUplink(null).errors);
assert.ok(decodeUplink({...packet(),fPort:2}).errors);
assert.ok(decodeUplink({fPort:10,bytes:[0xA1,0x40,0,0,0,0,0,0,0,0,1]}).errors);
// [18,0x40] replaces the old [15,0x10]: bit 0x10 on the probe-flags byte is no
// longer reserved (it is now WM_CHARGE_IMBALANCE), so that literal value would
// no longer trip the reserved-flags guard. 0x40 (the retired
// WM_ASSUMED_TEMPERATURE bit) is still outside the 0x3F mask and keeps this
// case testing what it always tested: an out-of-mask probe flag is rejected.
for (const [index,bad] of [[0,0xA1],[1,1],[9,0x80],[18,0x40],[7,-1],[8,256],[9,0.5],[10,NaN]]) {
  const p=packet();p.bytes[index]=bad;assert.ok(decodeUplink(p).errors);
}
assert.ok(Math.abs(tensionKpa(1000,24)-10.42)<1e-9);
assert.ok(Math.abs(tensionKpa(5000,24)-30.44)<0.02);
assert.equal(tensionKpa(NaN,24),null);
assert.equal(tensionKpa(1000,Infinity),null);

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

// M1: source code 0 means unknown. The C side never packs a non-sentinel
// soil word alongside it, but the decoder must not reuse a stray word from a
// malformed/corrupted frame as a firmware estimate: only source code 1 may
// feed that path.
const unknownSource = packet(undefined, undefined, 1250, 0x00);
assert.equal(run(unknownSource).temperature_source, 'unknown');
assert.equal(run(unknownSource).temperature_c, null);
assert.equal(run(unknownSource).temperature_assumed, true);
assert.equal(run(unknownSource).sensor_1.status, 'temperature_missing');

// Die temperature and its invalid sentinel
assert.equal(run(packet()).die_temperature_c, 23.45);
const noDie = packet(undefined, undefined, 1250, 0x0A, -32768);
assert.equal(run(noDie).die_temperature_c, null);

// M6: die_temperature_valid mirrors status bit 0x08, independent of source
assert.equal(run(packet()).die_temperature_valid, true);
assert.equal(run(noDie).die_temperature_valid, false);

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

// M6: source code 3 (both source bits set) is reserved and rejected on its
// own, distinct from the 0xF0 reserved-bits check above.
const resvSource = packet(undefined, undefined, 1250, 0x03);
assert.ok(decodeUplink(resvSource).errors);

// Symmetric short detection: either polarity alone is enough
const shortFwd = packet(); shortFwd.bytes[12]=0; shortFwd.bytes[13]=2;
assert.equal(run(shortFwd).sensor_1.status, 'short_or_abnormally_low');

// Protocol tag is reported, not the profile
assert.equal(run(packet()).protocol, 0xA2);
assert.equal(run(packet()).profile, 3);

let count=0;
for (const up of [25000,45000,65000]) for (const down of [25000,45000,65000]) {
  for (let r=550;r<=100000;r+=37) {
    const p=packet(sample(r,up,down));
    p.variables={...config,watermark_1_pullup_ohm:up,watermark_1_pulldown_ohm:down};
    const result=run(p).sensor_1;
    assert.ok(Math.abs(result.resistance_ohm-r)/r<0.02,String([up,down,r]));
    ++count;
  }
}
console.log('PASS: profile 3, temperature precedence, unsettled retention, channel isolation, calibration gates, malformed packets, '+count+' divider cases');
