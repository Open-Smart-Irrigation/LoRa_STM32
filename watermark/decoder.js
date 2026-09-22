/* TTN / ChirpStack experimental two-probe decoder. No calibration is invented.
 * Device variables: soil_temperature_c; watermark_1_pullup_ohm;
 * watermark_1_pulldown_ohm; watermark_2_pullup_ohm; watermark_2_pulldown_ohm;
 * watermark_bench_validated (true / "true", only after README acceptance tests).
 * For platforms without input.variables, edit WM_DEVICE_CONFIG per device.
 */
var WM_DEVICE_CONFIG = {};
var WM_SOIL_TEMPERATURE_C = null; // null: use the firmware's flagged estimate

function selectTemperature(input, raw, assumed) {
  var variables = input.variables || {};
  var override = Object.prototype.hasOwnProperty.call(variables, 'soil_temperature_c')
    ? variables.soil_temperature_c : WM_SOIL_TEMPERATURE_C;
  var explicit = Object.prototype.hasOwnProperty.call(variables, 'soil_temperature_c')
    || WM_SOIL_TEMPERATURE_C !== null;
  if (explicit) {
    if ((typeof override !== 'number' && typeof override !== 'string') ||
        (typeof override === 'string' && override.trim() === ''))
      return { value: null, assumed: true, source: 'configuration_invalid' };
    var value = Number(override);
    if (!isFinite(value) || value < 0 || value > 50)
      return { value: null, assumed: true, source: 'configuration_invalid' };
    return { value: value, assumed: true, source: 'server_estimate' };
  }
  if (raw === -32768) return { value: null, assumed: true, source: 'unknown' };
  return { value: raw / 100, assumed: assumed,
    source: assumed ? 'firmware_estimate' : 'probe' };
}

function tensionKpa(resistanceOhm, temperatureC) {
  if (!isFinite(resistanceOhm) || resistanceOhm < 300 ||
      !isFinite(temperatureC) || temperatureC < 0 || temperatureC > 50) return null;
  if (resistanceOhm <= 550) return 0;
  var r = resistanceOhm / 1000;
  var td = 1 + 0.018 * (temperatureC - 24);
  var kpa;
  // Positive soil-water tension magnitude; 1 kPa = 1 centibar.
  if (resistanceOhm <= 1000) kpa = (23.156 * r - 12.736) * td;
  else if (resistanceOhm <= 8000)
    kpa = (3.213 * r + 4.093) / (1 - 0.009733 * r - 0.01205 * temperatureC);
  else kpa = 2.246 + 5.239 * r * td + 0.06756 * r * r * td * td;
  return kpa >= 0 && kpa <= 200 ? kpa : null;
}

function numeric(value) {
  if ((typeof value !== 'number' && typeof value !== 'string') ||
      (typeof value === 'string' && value.trim() === '')) return NaN;
  return Number(value);
}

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
  var key = 'watermark_' + number + '_';
  if (!Object.prototype.hasOwnProperty.call(variables, key + 'pullup_ohm') ||
      !Object.prototype.hasOwnProperty.call(variables, key + 'pulldown_ohm')) {
    d.status = 'calibration_required'; return d;
  }
  var up = numeric(variables[key + 'pullup_ohm']);
  var down = numeric(variables[key + 'pulldown_ohm']);
  if (!isFinite(up) || !isFinite(down) || up < 25000 || up > 65000 ||
      down < 25000 || down > 65000) {
    d.status = 'calibration_invalid'; return d;
  }
  var ra = up * d.adc_forward / (4095 - d.adc_forward);
  var rb = down * (4095 - d.adc_reverse) / d.adc_reverse;
  var r = (ra + rb) / 2;
  d.resistance_forward_ohm = Math.round(ra);
  d.resistance_reverse_ohm = Math.round(rb);
  d.resistance_ohm = Math.round(r);
  var disagreement = r > 0 ? 100 * Math.abs(ra - rb) / r : 0;
  d.polarity_difference_pct = Math.round(disagreement * 10) / 10;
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

function decodeUplink(input) {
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
  var variables = {}, k;
  for (k in WM_DEVICE_CONFIG)
    if (Object.prototype.hasOwnProperty.call(WM_DEVICE_CONFIG, k)) variables[k] = WM_DEVICE_CONFIG[k];
  if (input.variables) for (k in input.variables)
    if (Object.prototype.hasOwnProperty.call(input.variables, k)) variables[k] = input.variables[k];
  var status = b[8];
  var source = status & 0x03;
  var t = (b[4] << 8) | b[5]; if (t & 0x8000) t -= 65536;
  var die = (b[6] << 8) | b[7]; if (die & 0x8000) die -= 65536;
  var measured = source === 2 && t !== -32768;
  // The firmware only ever packs a real soil word alongside source code 1
  // (WM_STATUS_SOURCE_CONSTANT); source 0 means unknown and the C side never
  // emits a non-sentinel word with it. Gate the firmware_estimate path on
  // source 1 specifically, rather than on the word being non-sentinel, so a
  // malformed or corrupted frame carrying source 0 still reports the
  // temperature as unknown instead of reusing a stray soil word.
  var temperature = measured
    ? { value: t / 100, assumed: false, source: 'probe' }
    : selectTemperature({variables: variables}, source === 1 ? t : -32768, true);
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
}

if (typeof module !== 'undefined') module.exports = { decodeUplink: decodeUplink, tensionKpa: tensionKpa };
