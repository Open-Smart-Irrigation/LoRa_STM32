#include "mock_chameleon_im6.h"
#include <string.h>

#define MAX_CALLS 512

static uint64_t g_sim;
static uint32_t g_origin;
static size_t   g_sleep_total;

static int      g_present;
static uint32_t g_ready_delay;
static uint8_t  g_status_ready;
static int      g_stuck_status_on;
static uint8_t  g_stuck_status;
static int16_t  g_temp;
static uint32_t g_comp[3], g_raw[3], g_ref;
static uint8_t  g_id[8];
static uint16_t g_battery;

static uint32_t g_call_ms;
static uint32_t g_extra_on_ready;
static int      g_stuck_bus;
static int      g_timeout_next_valid;
static uint8_t  g_timeout_next_reg;
static int      g_nack_valid;
static uint8_t  g_nack_reg;
static int      g_nack_trigger;

static uint32_t g_overshoot;
static uint32_t g_extra_reg_ms[256];
static uint8_t  g_script[64];
static size_t   g_script_n, g_script_i;
static int      g_diag_stall;
static uint32_t g_diag_cost;
#define MAX_DIAG 512
static struct { char tag[16]; uint32_t a, b, c; uint64_t at; } g_diag[MAX_DIAG];
static size_t g_diag_n, g_diag_dropped, g_wdg;
static int g_fault_call;

static int      g_triggered;
static uint64_t g_trigger_at;
static int      g_extra_used;

static mock_im6_call_t g_calls[MAX_CALLS];
static size_t g_ncalls;
static size_t g_triggers, g_reinits, g_outside, g_enters, g_exits;
static int    g_scope;
static uint32_t g_scope_start_rtc;
static int    g_first_ready = -1;

static uint32_t rtc_at(uint64_t sim) {
    return (uint32_t)((g_origin + sim) % MOCK_IM6_RTC_MOD_MS);
}

void mock_im6_reset(void) {
    static const uint8_t id[8] = {0x28, 0x6D, 0x6A, 0xDB, 0x0F, 0x00, 0x00, 0xF1};
    g_sim = 0; g_origin = 0; g_sleep_total = 0;
    g_present = 1; g_ready_delay = 1000; g_status_ready = 0x07;
    g_stuck_status_on = 0; g_stuck_status = 0;
    g_temp = 1987;
    g_comp[0] = 1100; g_comp[1] = 10000; g_comp[2] = 101200;
    g_raw[0] = 1200;  g_raw[1] = 10200;  g_raw[2] = 102200;
    g_ref = 10000;
    memcpy(g_id, id, 8);
    g_battery = 3300;
    g_call_ms = 3; g_extra_on_ready = 0; g_stuck_bus = 0;
    g_timeout_next_valid = 0; g_nack_valid = 0; g_nack_trigger = 0;
    g_triggered = 0; g_trigger_at = 0; g_extra_used = 0;
    g_ncalls = 0; g_triggers = g_reinits = g_outside = g_enters = g_exits = 0;
    g_scope = 0; g_scope_start_rtc = 0; g_first_ready = -1;
    g_overshoot = 0; memset(g_extra_reg_ms, 0, sizeof(g_extra_reg_ms));
    g_script_n = g_script_i = 0; g_diag_stall = 0; g_diag_cost = 0; g_diag_n = g_diag_dropped = g_wdg = 0;
    g_fault_call = -1;
}

void mock_im6_set_delay_overshoot_ms(uint32_t ms) { g_overshoot = ms; }
void mock_im6_set_extra_ms_on_reg(uint8_t reg, uint32_t ms) { g_extra_reg_ms[reg] = ms; }
void mock_im6_set_status_script(const uint8_t *seq, size_t n) {
    if (n > sizeof(g_script)) n = sizeof(g_script);
    memcpy(g_script, seq, n); g_script_n = n; g_script_i = 0;
}
void mock_im6_diag_stall(int on) { g_diag_stall = on; }
void mock_im6_diag_print_cost(uint32_t ms) { g_diag_cost = ms; }
size_t mock_im6_diag_line_count(void) { return g_diag_n; }
const char *mock_im6_diag_tag(size_t i) { return g_diag[i].tag; }
uint32_t mock_im6_diag_a(size_t i) { return g_diag[i].a; }
uint32_t mock_im6_diag_b(size_t i) { return g_diag[i].b; }
uint32_t mock_im6_diag_c(size_t i) { return g_diag[i].c; }
uint64_t mock_im6_diag_at_ms(size_t i) { return g_diag[i].at; }
size_t mock_im6_diag_dropped(void) { return g_diag_dropped; }
size_t mock_im6_wdg_count(void) { return g_wdg; }
int mock_im6_fault_at_call(int n) { int old = g_fault_call; g_fault_call = n; return old; }

int chameleon_board_diag_try(const char *tag, uint32_t a, uint32_t b, uint32_t c) {
    if (g_diag_stall) { g_sim += 1; g_diag_dropped++; return -1; }
    g_sim += g_diag_cost;
    if (g_diag_n < MAX_DIAG) {
        size_t n = strlen(tag); if (n > 15) n = 15;
        memcpy(g_diag[g_diag_n].tag, tag, n); g_diag[g_diag_n].tag[n] = 0;
        g_diag[g_diag_n].a = a; g_diag[g_diag_n].b = b; g_diag[g_diag_n].c = c;
        g_diag[g_diag_n].at = g_sim;
        g_diag_n++;
    }
    return 0;
}
void chameleon_board_diag_wdg(void) { g_wdg++; }
int chameleon_board_diag_i2c_open(void) { return 1; }
int chameleon_board_i2c_is_ready(void) { return 1; }

uint64_t mock_im6_sim_ms(void)                  { return g_sim; }
void mock_im6_set_rtc_origin(uint32_t o)        { g_origin = o; }
size_t mock_im6_sleep_total_ms(void)            { return g_sleep_total; }
void mock_im6_set_present(int p)                { g_present = p; }
void mock_im6_set_ready_delay_ms(uint32_t ms)   { g_ready_delay = ms; }
void mock_im6_set_status_ready(uint8_t v)       { g_status_ready = v; }
void mock_im6_set_status_stuck(int on, uint8_t v) { g_stuck_status_on = on; g_stuck_status = v; }
void mock_im6_set_temp_x100(int16_t v)          { g_temp = v; }
void mock_im6_set_comp(uint8_t ch, uint32_t v)  { if (ch < 3) g_comp[ch] = v; }
void mock_im6_set_raw(uint8_t ch, uint32_t v)   { if (ch < 3) g_raw[ch] = v; }
void mock_im6_set_ref(uint32_t v)               { g_ref = v; }
void mock_im6_set_id(const uint8_t id[8])       { memcpy(g_id, id, 8); }
void mock_im6_set_battery_mv(uint16_t mv)       { g_battery = mv; }
void mock_im6_set_call_ms(uint32_t ms)          { g_call_ms = ms; }
void mock_im6_set_extra_ms_on_ready_read(uint32_t ms) { g_extra_on_ready = ms; g_extra_used = 0; }
void mock_im6_stuck_bus(int on)                 { g_stuck_bus = on; }
void mock_im6_timeout_next_read_of(uint8_t r)   { g_timeout_next_valid = 1; g_timeout_next_reg = r; }
void mock_im6_nack_reg(uint8_t r)               { g_nack_valid = 1; g_nack_reg = r; }
void mock_im6_nack_trigger(int on)              { g_nack_trigger = on; }

const mock_im6_call_t *mock_im6_calls(size_t *n) { if (n) *n = g_ncalls; return g_calls; }
size_t mock_im6_reads_of(uint8_t reg) {
    size_t c = 0;
    for (size_t i = 0; i < g_ncalls; i++) if (!g_calls[i].is_write && g_calls[i].reg == reg) c++;
    return c;
}
size_t mock_im6_trigger_count(void)       { return g_triggers; }
size_t mock_im6_reinit_count(void)        { return g_reinits; }
size_t mock_im6_calls_outside_scope(void) { return g_outside; }
int    mock_im6_scope_open(void)          { return g_scope; }
size_t mock_im6_scope_enters(void)        { return g_enters; }
size_t mock_im6_scope_exits(void)         { return g_exits; }
int    mock_im6_first_ready_call(void)    { return g_first_ready; }

/* ---- board hooks ---- */

uint32_t chameleon_board_millis(void) { return rtc_at(g_sim); }

uint32_t chameleon_board_elapsed_ms(uint32_t start) {
    uint32_t now = rtc_at(g_sim);
    return (uint32_t)(((uint64_t)now + MOCK_IM6_RTC_MOD_MS - start) % MOCK_IM6_RTC_MOD_MS);
}

void chameleon_board_delay_ms(uint32_t ms) { g_sim += ms + (ms ? g_overshoot : 0U); g_sleep_total += ms; }
uint16_t chameleon_board_battery_mv(void)  { return g_battery; }
void chameleon_board_i2c_reinit(void)      { g_reinits++; }

void chameleon_board_tick_scope(int active) {
    if (active) {
        g_scope_start_rtc = rtc_at(g_sim);
        g_scope = 1;
        g_enters++;
    } else {
        g_scope = 0;
        g_exits++;
    }
}

static int completed(void) {
    return g_triggered && g_sim >= g_trigger_at + g_ready_delay;
}

static void le32put(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24);
}

static chameleon_i2c_status_t finish(mock_im6_call_t *c, uint32_t dur, chameleon_i2c_status_t st) {
    g_sim += dur;
    c->end_ms = g_sim;
    c->rtc_end_ms = rtc_at(g_sim);
    c->failed = (st != CHAMELEON_I2C_OK);
    c->tick_end_ms = g_scope
        ? (uint32_t)(((uint64_t)c->rtc_end_ms + MOCK_IM6_RTC_MOD_MS - g_scope_start_rtc) % MOCK_IM6_RTC_MOD_MS)
        : 0;
    return st;
}

static mock_im6_call_t *begin(uint8_t reg, int is_write, uint32_t timeout_ms) {
    mock_im6_call_t *c;
    if (g_ncalls >= MAX_CALLS) { c = &g_calls[MAX_CALLS - 1]; }
    else c = &g_calls[g_ncalls++];
    memset(c, 0, sizeof(*c));
    c->reg = reg; c->is_write = (uint8_t)is_write; c->timeout_ms = timeout_ms;
    c->start_ms = g_sim; c->rtc_start_ms = rtc_at(g_sim);
    c->scoped = (uint8_t)g_scope;
    if (!g_scope) g_outside++;
    return c;
}

chameleon_i2c_status_t chameleon_board_i2c_write_to(uint8_t addr7, const uint8_t *data,
                                                    size_t len, uint32_t timeout_ms) {
    int idx = (int)g_ncalls;
    mock_im6_call_t *c = begin(len == 0 ? 0xFF : data[0], 1, timeout_ms);
    if (idx == g_fault_call) return finish(c, timeout_ms + 25U, CHAMELEON_I2C_ERR_TIMEOUT);
    if (g_stuck_bus) return finish(c, timeout_ms + 25U, CHAMELEON_I2C_ERR_TIMEOUT);
    if (!g_present || addr7 != CHAMELEON_I2C_ADDR_7BIT) return finish(c, g_call_ms, CHAMELEON_I2C_ERR_NACK);
    if (len == 1 && data[0] == CHAMELEON_CMD_TRIGGER) {
        if (g_nack_trigger) return finish(c, g_call_ms, CHAMELEON_I2C_ERR_NACK);
        g_triggers++;
        g_triggered = 1;
        g_trigger_at = g_sim + g_call_ms;
        return finish(c, g_call_ms, CHAMELEON_I2C_OK);
    }
    return finish(c, g_call_ms, CHAMELEON_I2C_OK);
}

chameleon_i2c_status_t chameleon_board_i2c_read_reg_to(uint8_t addr7, uint8_t reg,
                                                       uint8_t *rdata, size_t rlen,
                                                       uint32_t timeout_ms) {
    int idx = (int)g_ncalls;
    mock_im6_call_t *c = begin(reg, 0, timeout_ms);
    uint32_t dur = g_call_ms + g_extra_reg_ms[reg];
    int done;
    if (idx == g_fault_call) return finish(c, timeout_ms + 25U, CHAMELEON_I2C_ERR_TIMEOUT);
    if (g_stuck_bus) return finish(c, timeout_ms + 25U, CHAMELEON_I2C_ERR_TIMEOUT);
    if (g_timeout_next_valid && g_timeout_next_reg == reg) {
        g_timeout_next_valid = 0;
        return finish(c, timeout_ms + 25U, CHAMELEON_I2C_ERR_TIMEOUT);
    }
    if (!g_present || addr7 != CHAMELEON_I2C_ADDR_7BIT) return finish(c, dur, CHAMELEON_I2C_ERR_NACK);
    if (g_nack_valid && g_nack_reg == reg) return finish(c, dur, CHAMELEON_I2C_ERR_NACK);

    done = completed();
    switch (reg) {
    case CHAMELEON_CMD_STATUS: {
        uint8_t v;
        if (rlen != 1) return finish(c, dur, CHAMELEON_I2C_ERR_BUS);
        if (g_stuck_status_on) {
            v = g_stuck_status;
        } else if (!g_triggered) {
            v = g_status_ready;                              /* power-up reading */
        } else if (g_triggered && g_script_i < g_script_n) {
            v = g_script[g_script_i++];
        } else if (done) {
            v = g_status_ready;
        } else {
            v = (uint8_t)(g_status_ready & ~CHAMELEON_IM6_STATUS_FRESH);
        }
        if (g_triggered && done && !g_stuck_status_on && (v & CHAMELEON_IM6_STATUS_FRESH)) {
            c->saw_ready = 1;
            if (g_first_ready < 0) g_first_ready = (int)(c - g_calls);
            if (!g_extra_used) { dur += g_extra_on_ready; g_extra_used = 1; }
        }
        rdata[0] = v;
        break;
    }
    case CHAMELEON_CMD_TEMP:
        if (rlen != 2) return finish(c, dur, CHAMELEON_I2C_ERR_BUS);
        {
            int16_t t = done ? g_temp : (int16_t)5555;
            rdata[0] = (uint8_t)(t & 0xFF); rdata[1] = (uint8_t)(((uint16_t)t >> 8) & 0xFF);
        }
        break;
    case CHAMELEON_CMD_RES_CAL1: case CHAMELEON_CMD_RES_CAL2: case CHAMELEON_CMD_RES_CAL3:
        if (rlen != 4) return finish(c, dur, CHAMELEON_I2C_ERR_BUS);
        le32put(rdata, done ? g_comp[reg - CHAMELEON_CMD_RES_CAL1] : 7777U);
        break;
    case CHAMELEON_CMD_RES_RAW1: case CHAMELEON_CMD_RES_RAW2: case CHAMELEON_CMD_RES_RAW3:
        if (rlen != 4) return finish(c, dur, CHAMELEON_I2C_ERR_BUS);
        le32put(rdata, done ? g_raw[reg - CHAMELEON_CMD_RES_RAW1] : 8888U);
        break;
    case CHAMELEON_CMD_REF:
        if (rlen != 4) return finish(c, dur, CHAMELEON_I2C_ERR_BUS);
        le32put(rdata, g_ref);
        break;
    case CHAMELEON_CMD_WAKE:
        if (rlen != 2) return finish(c, dur, CHAMELEON_I2C_ERR_BUS);
        rdata[0] = 0x34; rdata[1] = 0x12;
        break;
    case CHAMELEON_CMD_ID:
        if (rlen != 8) return finish(c, dur, CHAMELEON_I2C_ERR_BUS);
        if (done) memcpy(rdata, g_id, 8); else memset(rdata, 0x11, 8);
        break;
    default:
        return finish(c, dur, CHAMELEON_I2C_ERR_BUS);
    }
    return finish(c, dur, CHAMELEON_I2C_OK);
}
