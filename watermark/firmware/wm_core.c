#include "wm_core.h"

void wm_result_init(wm_result_t *r)
{
    r->early[0] = r->early[1] = WM_INVALID_ADC;
    r->late[0] = r->late[1] = WM_INVALID_ADC;
    r->flags = WM_ASSUMED_TEMPERATURE | WM_EXPERIMENTAL;
}

void wm_acquire(const wm_io_t *io, wm_result_t *r)
{
    unsigned d;
    wm_result_init(r);
    io->idle(io->ctx);
    for (d = 0; d < 2; ++d) {
        int ok = 1;
        io->excite(io->ctx, d);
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
        /* Even a failed ADC read gets the reverse pulse. Never leave a sink on. */
        if (!io->wait_until(io->ctx, WM_PHASE_US)) {
            r->flags |= WM_TIMING_ERROR;
            ok = 0;
        }
        io->idle(io->ctx);
        if (!ok) {
            r->early[d] = r->late[d] = WM_INVALID_ADC;
        } else {
            unsigned a = r->early[d], b = r->late[d];
            unsigned difference = a > b ? a - b : b - a;
            /* Reverse code is near full-scale when wet. Compare the voltage
             * across the sensor in both directions, not the absolute code. */
            unsigned signal = d == 0u ? b : 4095u - b;
            unsigned tolerance = signal / 50u; /* 2%, at least 6 counts */
            if (tolerance < 6u) tolerance = 6u;
            if (difference > tolerance) r->flags |= WM_UNSETTLED;
        }
    }
    io->idle(io->ctx);
}

static void put_u16(uint8_t *p, uint16_t v)
{
    p[0] = (uint8_t)(v >> 8);
    p[1] = (uint8_t)v;
}

void wm_pack(uint8_t out[WM_PAYLOAD_BYTES], uint16_t battery_mv,
             const wm_result_t r[WM_SENSOR_COUNT], int16_t temperature_centi_c)
{
    unsigned i;
    out[0] = WM_PROTOCOL;
    out[1] = WM_PROFILE;
    put_u16(out + 2, battery_mv);
    put_u16(out + 4, (uint16_t)temperature_centi_c);
    for (i = 0; i < WM_SENSOR_COUNT; ++i) {
        uint8_t *p = out + 6u + 9u * i;
        p[0] = r[i].flags;
        put_u16(p + 1, r[i].early[0]);
        put_u16(p + 3, r[i].late[0]);
        put_u16(p + 5, r[i].early[1]);
        put_u16(p + 7, r[i].late[1]);
    }
}
