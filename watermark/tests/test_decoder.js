'use strict';
const assert = require('node:assert/strict');
const {decodeUplink, tensionKpa} = require('../decoder');
const word = n => [(n >> 8) & 255, n & 255];
const sample = (r, up=45000, down=60000, flags=0x60) => {
  const a=Math.round(4095*r/(r+up)), b=Math.round(4095*down/(r+down));
  return [flags,...word(a),...word(a),...word(b),...word(b)];
};
const config = {watermark_1_pullup_ohm:45000,watermark_1_pulldown_ohm:60000,
  watermark_2_pullup_ohm:30000,watermark_2_pulldown_ohm:65000,
  watermark_bench_validated:true};
const packet = (one=sample(10000),two=sample(5000,30000,65000),temp=1250,variables=config) =>
  ({fPort:10, bytes:[0xA2,2,...word(3300),...word(temp),...one,...two],variables});
const run = p => decodeUplink(p).data;
const nominal = run(packet());
assert.equal(nominal.temperature_c,12.5);
assert.equal(nominal.temperature_assumed,true);
assert.equal(nominal.temperature_source,'firmware_estimate');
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
for (const flag of [1,2,4,8]) for (const channel of [1,2]) {
  const p=packet();p.bytes[channel===1?6:15]|=flag;
  assert.equal(run(p)['sensor_'+channel].status,'invalid');
  assert.equal(run(p)['sensor_'+channel].tension_kpa,null);
  assert.equal(run(p)['sensor_'+(3-channel)].status,'ok');
}
assert.equal(run(packet(sample(0))).sensor_1.status,'short_or_abnormally_low');
assert.equal(run(packet(sample(1e9))).sensor_1.status,'open_or_overrange');
const mismatch=packet();mismatch.bytes[13]=8;mismatch.bytes[14]=0;
assert.equal(run(mismatch).sensor_1.status,'polarity_mismatch');
const sentinel=packet();sentinel.bytes[9]=255;sentinel.bytes[10]=255;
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
  assert.equal(run(p).sensor_1.status,'ok');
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
for (const [index,bad] of [[0,0xA1],[1,1],[6,0x80],[15,0x10],[7,-1],[8,256],[9,0.5],[10,NaN]]) {
  const p=packet();p.bytes[index]=bad;assert.ok(decodeUplink(p).errors);
}
assert.ok(Math.abs(tensionKpa(1000,24)-10.42)<1e-9);
assert.ok(Math.abs(tensionKpa(5000,24)-30.44)<0.02);
assert.equal(tensionKpa(NaN,24),null);
assert.equal(tensionKpa(1000,Infinity),null);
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
console.log('PASS: channel isolation, calibration gates, temperature overrides, malformed packets, '+count+' divider cases');
