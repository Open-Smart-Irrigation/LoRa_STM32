#include "wm_core.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

typedef struct {
    uint16_t now;
    unsigned direction, phases, idle_calls, reads;
    int active, fail_read, fail_wait, slow_read;
    int fail_wait_at, fail_wait_dir;
    uint16_t codes[4], durations[2];
} mock_t;

static void excite(void *p, unsigned direction)
{
    mock_t *m = p;
    assert(!m->active);
    assert(direction == m->phases);
    m->direction = direction;
    ++m->phases;
    m->active = 1;
    m->now = 0;
}
static void idle(void *p)
{
    mock_t *m = p;
    if (m->active) m->durations[m->direction] = m->now;
    m->active = 0;
    ++m->idle_calls;
}
static uint16_t elapsed(void *p) { return ((mock_t *)p)->now; }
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
static int adc(void *p, uint16_t *value)
{
    mock_t *m = p;
    unsigned i = m->reads++;
    assert(m->active);
    m->now += m->slow_read ? 80 : 22;
    if (m->fail_read == (int)(i + 1)) return 0;
    *value = m->codes[i];
    return 1;
}
static wm_result_t run(mock_t *m)
{
    wm_io_t io = {m, excite, idle, elapsed, wait_until, adc};
    wm_result_t r;
    wm_acquire(&io, &r);
    assert(m->phases == 2); /* reversal even after failed first reading */
    assert(!m->active);
    assert(m->idle_calls == 4);
    return r;
}
static mock_t normal(void)
{
    mock_t m;
    memset(&m, 0, sizeof m);
    m.codes[0] = m.codes[1] = m.codes[2] = m.codes[3] = 2048;
    return m;
}

int main(void)
{
    mock_t m = normal();
    wm_result_t r = run(&m), pair[WM_SENSOR_COUNT];
    uint8_t payload[WM_PAYLOAD_BYTES];
    assert(r.flags == WM_EXPERIMENTAL);
    assert(r.late[0] == 2048 && r.late[1] == 2048);
    assert(m.durations[0] == 100 && m.durations[1] == 100);
    pair[0] = r;
    m = normal(); m.fail_read = 1; pair[1] = run(&m);
    assert(WM_DEFAULT_TEMP_CENTI_C == 1250);
    assert(!(pair[0].flags & WM_ADC_ERROR));
    assert(!(pair[0].flags & 0x40u));
    assert(pair[1].flags & WM_ADC_ERROR);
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

    for (int failure = 1; failure <= 4; ++failure) {
        m = normal(); m.fail_read = failure; r = run(&m);
        assert(r.flags & WM_ADC_ERROR);
        assert(m.durations[0] == 100 && m.durations[1] == 100);
        assert(r.late[(failure - 1) / 2] == WM_INVALID_ADC);
    }
    m = normal(); m.fail_wait = 1; r = run(&m);
    assert(r.flags & WM_TIMING_ERROR);
    assert(r.late[0] == WM_INVALID_ADC && r.late[1] == WM_INVALID_ADC);
    m = normal(); m.slow_read = 1; r = run(&m);
    assert(r.flags & WM_TIMING_ERROR);
    m = normal(); m.codes[1] = 2300; r = run(&m);
    assert(r.flags & WM_UNSETTLED);
    m = normal(); m.codes[2] = 4094; m.codes[3] = 4086; r = run(&m);
    assert(r.flags & WM_UNSETTLED); /* reverse settling uses differential voltage */
    m = normal(); m.codes[0] = 5000; r = run(&m);
    assert(r.flags & WM_ADC_ERROR);
    m = normal(); memset(m.codes, 0, sizeof m.codes); r = run(&m);
    assert(r.late[0] == 0 && r.flags == WM_EXPERIMENTAL);

    /* DS18B20 float to centi-degree conversion, including the 3276.7 sentinel */
    assert(wm_ds18b20_to_centi_c(12.5f) == 1250);
    assert(wm_ds18b20_to_centi_c(-0.0625f) == -6);
    assert(wm_ds18b20_to_centi_c(25.0625f) == 2506);
    assert(wm_ds18b20_to_centi_c(-55.0f) == -5500);
    assert(wm_ds18b20_to_centi_c(125.0f) == 12500);
    assert(wm_ds18b20_to_centi_c(3276.7f) == WM_UNKNOWN_TEMP_CENTI_C);
    assert(wm_ds18b20_to_centi_c(125.1f) == WM_UNKNOWN_TEMP_CENTI_C);
    assert(wm_ds18b20_to_centi_c(-55.1f) == WM_UNKNOWN_TEMP_CENTI_C);

    /* C1: the vendor driver can hand back 85.0 (power-on artefact; a single
     * occurrence is retried correctly, but the driver accepts a SECOND
     * consecutive occurrence as valid) or 0.0 (an all-zero scratchpad, which
     * self-validates under the driver's own CRC) as if either were a real
     * reading. Both must be rejected here instead.
     * The adjacent values (one LSB of 0.0625 either side) must still be
     * accepted, so this is an exact-value rejection, not a band around it;
     * each assertion below would fail if the 85.0/0.0 guard were removed,
     * since 8500 and 0 are not WM_UNKNOWN_TEMP_CENTI_C (-32768). */
    assert(wm_ds18b20_to_centi_c(85.0f) == WM_UNKNOWN_TEMP_CENTI_C);
    assert(wm_ds18b20_to_centi_c(0.0f) == WM_UNKNOWN_TEMP_CENTI_C);
    assert(wm_ds18b20_to_centi_c(84.9375f) == 8494);
    assert(wm_ds18b20_to_centi_c(85.0625f) == 8506);
    assert(wm_ds18b20_to_centi_c(0.0625f) == 6);
    assert(wm_ds18b20_to_centi_c(-0.0625f) == -6);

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
    assert((unsigned)(m.durations[0] - m.durations[1]) > WM_PHASE_TOLERANCE_US);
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

    puts("PASS: reversal, bounded failures, charge balance, temperature precedence, 27-byte packet");
}
