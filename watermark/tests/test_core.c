#include "wm_core.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

typedef struct {
    uint16_t now;
    unsigned direction, phases, idle_calls, reads;
    int active, fail_read, fail_wait, slow_read;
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
static int wait_until(void *p, uint16_t target)
{
    mock_t *m = p;
    if (m->fail_wait) return 0;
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
    const uint8_t golden[] = {
        0xA2,2,0x0C,0xE4,0x04,0xE2,
        0x60,8,0,8,0,8,0,8,0,
        0x61,0xFF,0xFF,0xFF,0xFF,8,0,8,0
    };
    assert(r.flags == (WM_ASSUMED_TEMPERATURE | WM_EXPERIMENTAL));
    assert(r.late[0] == 2048 && r.late[1] == 2048);
    assert(m.durations[0] == 100 && m.durations[1] == 100);
    pair[0] = r;
    m = normal(); m.fail_read = 1; pair[1] = run(&m);
    wm_pack(payload, 3300, pair, WM_DEFAULT_TEMP_CENTI_C);
    assert(WM_DEFAULT_TEMP_CENTI_C == 1250);
    assert(sizeof golden == sizeof payload);
    assert(!memcmp(payload, golden, sizeof payload));
    assert(!(pair[0].flags & WM_ADC_ERROR));
    assert(pair[1].flags & WM_ADC_ERROR);
    wm_pack(payload, 2500, pair, -1234);
    assert(payload[4] == 0xFB && payload[5] == 0x2E);
    wm_pack(payload, 3300, pair, WM_UNKNOWN_TEMP_CENTI_C);
    assert(payload[4] == 0x80 && payload[5] == 0x00);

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
    assert(r.late[0] == 0 && r.flags == (WM_ASSUMED_TEMPERATURE | WM_EXPERIMENTAL));
    puts("PASS: reversal, bounded failures, cleanup, settling, independent flags, 24-byte packet");
}
