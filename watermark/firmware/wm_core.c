#include "wm_core.h"

void wm_result_init(wm_result_t *r)
{
    r->early[0] = r->early[1] = WM_INVALID_ADC;
    r->late[0] = r->late[1] = WM_INVALID_ADC;
    r->flags = WM_EXPERIMENTAL;
}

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

static void put_u16(uint8_t *p, uint16_t v)
{
    p[0] = (uint8_t)(v >> 8);
    p[1] = (uint8_t)v;
}

/* The vendor DS18B20 driver returns 3276.7 as its failure sentinel and clamps
 * to -55..125 on success, so a range test rejects both the sentinel and NaN.
 * That range test is not enough by itself: DS18B20_GetTemp_SkipRom
 * (ds18b20.c) does NOT reliably reject two further failure modes, so this
 * function does, by rejecting both exact values below.
 *   - 85.0 C is the DS18B20's power-on reset value, the classic symptom of a
 *     conversion that never completed or of insufficient bus power. The
 *     driver's retry loop handles a single 85.0 correctly: read_status is
 *     set to 1 and the loop retries. It is the SECOND CONSECUTIVE 85.0 that
 *     the driver accepts: flag_ftem reaches 2 on that reading, and the break
 *     it takes skips the read_status=1 assignment, leaving read_status at
 *     the 0 that loop iteration's own top just reset it to, so 85.0 is
 *     returned as though it were a real reading.
 *   - 0.0 C is what an all-zero scratchpad decodes to, and an all-zero
 *     scratchpad passes the driver's own CRC check: crcCalc is Dallas CRC-8
 *     seeded at 0, and the CRC of eight zero bytes is 0x00, which is exactly
 *     what an all-zero ninth (CRC) byte matches. A marginal or floating
 *     1-Wire bus can produce exactly this all-zero scratchpad, so the
 *     driver's CRC check is not a safety property against that failure; it
 *     only catches corruption that happens not to land on the zero codeword.
 * Both 85.0 and 0.0 are exactly representable in IEEE-754 float (the driver
 * computes raw * 0.0625, and 0.0625 is 2^-4), so an exact equality compare
 * is the correct test here, not a tolerance compare: no rounding can move a
 * genuine reading onto either value from a neighbouring one. Rejecting them
 * still leaves a residual risk unaddressed here: a marginal bus could in
 * principle fabricate some other in-range, non-85/non-0 value. That residual
 * is not caught by this function; it is covered by the bench acceptance
 * steps instead. */
int32_t wm_ds18b20_to_centi_c(float celsius)
{
    float scaled;
    if (!(celsius >= -55.0f) || !(celsius <= 125.0f))
        return WM_UNKNOWN_TEMP_CENTI_C;
    if (celsius == 85.0f || celsius == 0.0f)
        return WM_UNKNOWN_TEMP_CENTI_C;
    scaled = celsius * 100.0f + (celsius >= 0.0f ? 0.5f : -0.5f);
    return (int32_t)scaled;
}

/* ST RM0376 / DS10689 factory calibration: TS_CAL1 at 30 C and TS_CAL2 at
 * 130 C, both taken at VDDA = 3.0 V, so the raw count is scaled to 3.0 V
 * first. ts_data and vrefint_data/vrefint_cal are raw ADC registers, not
 * validated by the caller, so they are range-checked here before any
 * multiply: ts_data is rejected above its 12-bit range, and vdda_mv is
 * rejected outside the STM32L0's operating envelope (1.6-3.7 V). Without
 * that second guard, a vrefint_data of 1 with a garbage vrefint_cal near
 * 65535 would push vdda_mv near 2e8, and ts_data * vdda_mv would overflow
 * int32 long before the calibration math ran. With both guards in place
 * the widest intermediate (ts_data * vdda_mv, 4095 * 3700) is about 1.5e7,
 * well inside int32. */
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
