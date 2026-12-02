/* Host tests for the IM6 driver and the V3 payload. Datasheet-derived values;
 * the bench captures of Task 1 are compared against these later. */
#include "via_chameleon_im6.h"
#include "mock_chameleon_im6.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define ASSERT_EQ(actual, expected, label) do {                                 \
    unsigned long long a_ = (unsigned long long)(actual);                       \
    unsigned long long e_ = (unsigned long long)(expected);                     \
    if (a_ != e_) {                                                             \
        fprintf(stderr, "FAIL %s: expected %llu got %llu (%s:%d)\n",            \
                (label), e_, a_, __FILE__, __LINE__);                           \
        exit(1);                                                                \
    }                                                                           \
} while (0)

#define ASSERT_TRUE(cond, label) do {                                           \
    if (!(cond)) {                                                              \
        fprintf(stderr, "FAIL %s (%s:%d)\n", (label), __FILE__, __LINE__);      \
        exit(1);                                                                \
    }                                                                           \
} while (0)

#define OPEN 9999999U
#define BUDGET 3000U

static const uint8_t ID_FIXTURE[8] = {0x28, 0x6D, 0x6A, 0xDB, 0x0F, 0x00, 0x00, 0xF1};

static void check_scope_clean(const char *label) {
    ASSERT_EQ(mock_im6_calls_outside_scope(), 0, label);
    ASSERT_EQ(mock_im6_scope_open(), 0, label);
    ASSERT_EQ(mock_im6_scope_enters(), mock_im6_scope_exits(), label);
}

static void test_im6_ready_healthy(void) {
    mock_im6_reset();
    chameleon_im6_sample_t s;
    int ok = via_chameleon_im6_acquire(&s);
    size_t n; const mock_im6_call_t *c = mock_im6_calls(&n);
    ASSERT_EQ(ok, 1, "healthy ok");
    ASSERT_EQ(s.status_flags, 0, "no flags");
    ASSERT_EQ(s.status_read, 1, "status read");
    ASSERT_EQ(s.module_status, 0x07, "status 0x07");
    ASSERT_EQ(s.ref_read, 1, "ref read");
    ASSERT_EQ(s.ref_ohm, 10000, "ref 10000");
    ASSERT_EQ(s.soil_temp_c_x100, 1987, "temp");
    ASSERT_EQ(s.r1_ohm_comp, 1100, "c1"); ASSERT_EQ(s.r2_ohm_comp, 10000, "c2"); ASSERT_EQ(s.r3_ohm_comp, 101200, "c3");
    ASSERT_EQ(s.r1_ohm_raw, 1200, "r1"); ASSERT_EQ(s.r2_ohm_raw, 10200, "r2"); ASSERT_EQ(s.r3_ohm_raw, 102200, "r3");
    ASSERT_TRUE(memcmp(s.array_id, ID_FIXTURE, 8) == 0, "id");
    ASSERT_EQ(s.battery_mv, 3300, "battery");
    ASSERT_EQ(mock_im6_trigger_count(), 1, "one trigger");
    ASSERT_EQ(c[n - 1].reg, CHAMELEON_CMD_REF, "0x24 read last");
    ASSERT_EQ(mock_im6_reads_of(CHAMELEON_CMD_WAKE), 0, "0x42 never read");
    ASSERT_TRUE(mock_im6_sim_ms() <= BUDGET, "within budget");
    check_scope_clean("healthy scope");
}

static void test_im6_probe_not_ok(void) {
    mock_im6_reset();
    mock_im6_set_status_ready(0x05); /* FRESH | RES_OK, PROBE_OK clear */
    chameleon_im6_sample_t s;
    int ok = via_chameleon_im6_acquire(&s);
    uint8_t zero[8] = {0};
    ASSERT_EQ(ok, 1, "usable");
    ASSERT_EQ(s.status_flags, CHAMELEON_FLAG_TEMP_FAULT | CHAMELEON_FLAG_ID_FAULT, "temp+id fault");
    ASSERT_TRUE(memcmp(s.array_id, zero, 8) == 0, "id zeroed");
    ASSERT_EQ(s.module_status, 0x05, "status kept");
    ASSERT_EQ(s.r1_ohm_comp, 1100, "ohms populated");
    ASSERT_EQ(s.r3_ohm_raw, 102200, "raw populated");
}

static void test_im6_all_ff_rom(void) {
    uint8_t ff[8]; memset(ff, 0xFF, 8);
    mock_im6_reset();
    mock_im6_set_id(ff);
    chameleon_im6_sample_t s;
    ASSERT_EQ(via_chameleon_im6_acquire(&s), 1, "usable");
    ASSERT_EQ(s.status_flags, CHAMELEON_FLAG_ID_FAULT, "ID fault only");
}

static void test_im6_partial_open(void) {
    mock_im6_reset();
    mock_im6_set_comp(1, OPEN);
    chameleon_im6_sample_t s;
    ASSERT_EQ(via_chameleon_im6_acquire(&s), 1, "usable");
    ASSERT_EQ(s.status_flags, CHAMELEON_FLAG_CH2_OPEN, "only CH2 open");
    ASSERT_EQ(s.r2_ohm_comp, OPEN, "value kept");
    ASSERT_EQ(s.r1_ohm_comp, 1100, "ch1 intact");
}

static void test_im6_partial_open_raw_only(void) {
    mock_im6_reset();
    mock_im6_set_raw(1, OPEN);
    chameleon_im6_sample_t s;
    ASSERT_EQ(via_chameleon_im6_acquire(&s), 1, "usable");
    ASSERT_EQ(s.status_flags, CHAMELEON_FLAG_CH2_OPEN, "raw-only open sets CH2");
}

static void test_im6_equal_raw_comp_ok(void) {
    mock_im6_reset();
    mock_im6_set_comp(1, 5000);
    mock_im6_set_raw(1, 5000);
    chameleon_im6_sample_t s;
    ASSERT_EQ(via_chameleon_im6_acquire(&s), 1, "usable");
    ASSERT_EQ(s.status_flags, 0, "no flag for equal raw and comp");
    ASSERT_EQ(mock_im6_reads_of(CHAMELEON_CMD_RES_CAL2), 1, "no retry of CAL2");
    ASSERT_EQ(s.r2_ohm_comp, 5000, "value kept");
}

static void test_im6_stale_fresh_not_accepted(void) {
    chameleon_im6_sample_t s;
    /* (1) FRESH never clears, registers never change from the pre-trigger set */
    mock_im6_reset();
    mock_im6_set_status_stuck(1, 0x07);
    mock_im6_set_ready_delay_ms(0xFFFFFFFFU);
    ASSERT_EQ(via_chameleon_im6_acquire(&s), 0, "stale: not usable");
    ASSERT_TRUE(s.status_flags & CHAMELEON_FLAG_TIMEOUT, "stale: TIMEOUT");
    ASSERT_EQ(s.r1_ohm_comp, 0, "stale: no ohms accepted");
    ASSERT_EQ(s.r1_ohm_raw, 0, "stale: no raw accepted");
    ASSERT_EQ(mock_im6_reads_of(CHAMELEON_CMD_RES_CAL1), 0, "stale: registers never read");
    ASSERT_TRUE(mock_im6_sim_ms() <= BUDGET, "stale: bounded");
    /* (2) FRESH clears at the trigger and sets again with new values */
    mock_im6_reset();
    ASSERT_EQ(via_chameleon_im6_acquire(&s), 1, "sequence: usable");
    ASSERT_EQ(s.status_flags, 0, "sequence: no flags");
    ASSERT_EQ(s.r1_ohm_comp, 1100, "sequence: post-trigger value");
    ASSERT_EQ(s.r3_ohm_raw, 102200, "sequence: post-trigger raw");
}

static void test_im6_fresh_timeout(void) {
    mock_im6_reset();
    mock_im6_set_status_stuck(1, 0x00);
    chameleon_im6_sample_t s;
    ASSERT_EQ(via_chameleon_im6_acquire(&s), 0, "not usable");
    ASSERT_TRUE(s.status_flags & CHAMELEON_FLAG_TIMEOUT, "TIMEOUT");
    ASSERT_EQ(s.status_flags & CHAMELEON_FLAG_I2C_MISSING, 0, "bus fine");
    ASSERT_EQ(s.status_read, 1, "status read");
    ASSERT_EQ(s.ref_read, 0, "ref not read");
    ASSERT_TRUE(mock_im6_sim_ms() <= BUDGET, "<= 3000 ms");
    ASSERT_TRUE(mock_im6_sim_ms() >= 2900, "uses the budget");
    check_scope_clean("timeout scope");
}

static void test_im6_late_ready_slow_reads(void) {
    mock_im6_reset();
    mock_im6_set_ready_delay_ms(2700);
    mock_im6_set_call_ms(45);
    chameleon_im6_sample_t s;
    ASSERT_EQ(via_chameleon_im6_acquire(&s), 0, "not usable");
    ASSERT_TRUE(s.status_flags & CHAMELEON_FLAG_TIMEOUT, "TIMEOUT");
    ASSERT_TRUE(mock_im6_sim_ms() <= BUDGET, "never beyond 3000 ms");
    {
        size_t n; const mock_im6_call_t *c = mock_im6_calls(&n);
        ASSERT_TRUE(n > 10, "polled");
        for (size_t i = 0; i < n; i++) {
            ASSERT_TRUE(c[i].start_ms + 75 <= BUDGET, "no transaction with < 75 ms left");
            ASSERT_TRUE(c[i].timeout_ms <= 50, "timeout <= 50");
            ASSERT_TRUE(c[i].start_ms + c[i].timeout_ms + 25 <= BUDGET, "bound incl. bus-busy fits");
        }
    }
    check_scope_clean("late scope");
}

static void test_im6_budget_across_rtc_wrap(void) {
    size_t n; const mock_im6_call_t *c; int idx;
    uint64_t s0, e0;
    chameleon_im6_sample_t s;
    /* Pass 1 learns when the readiness read runs. */
    mock_im6_reset();
    mock_im6_set_extra_ms_on_ready_read(20);
    ASSERT_EQ(via_chameleon_im6_acquire(&s), 1, "pass 1 healthy");
    idx = mock_im6_first_ready_call();
    ASSERT_TRUE(idx >= 0, "ready read found");
    c = mock_im6_calls(&n);
    s0 = c[idx].start_ms; e0 = c[idx].end_ms;
    ASSERT_TRUE(e0 - s0 >= 20, "20 ms HAL wait inside the call");
    /* Pass 2 places the rollover inside that call. */
    mock_im6_reset();
    mock_im6_set_extra_ms_on_ready_read(20);
    mock_im6_set_rtc_origin((uint32_t)(MOCK_IM6_RTC_MOD_MS - (s0 + 5)));
    ASSERT_EQ(via_chameleon_im6_acquire(&s), 1, "pass 2 healthy across the wrap");
    ASSERT_EQ(s.status_flags, 0, "no early or late timeout");
    ASSERT_EQ(s.r1_ohm_comp, 1100, "values accepted");
    idx = mock_im6_first_ready_call();
    ASSERT_TRUE(idx >= 0, "ready read found again");
    c = mock_im6_calls(&n);
    ASSERT_EQ(c[idx].start_ms, s0, "same timeline");
    ASSERT_TRUE(c[idx].rtc_end_ms < c[idx].rtc_start_ms, "transaction straddles the rollover");
    ASSERT_TRUE(c[idx].tick_end_ms < 100, "scoped tick stays small across the wrap");
    check_scope_clean("wrap scope");
}

static void test_im6_tick_override_scoped(void) {
    chameleon_im6_sample_t s;
    /* healthy */
    mock_im6_reset();
    (void)via_chameleon_im6_acquire(&s);
    { size_t n; (void)mock_im6_calls(&n); ASSERT_TRUE(n > 5, "calls made"); ASSERT_EQ(mock_im6_scope_enters(), n, "one scope per call"); }
    check_scope_clean("healthy");
    /* timeout */
    mock_im6_reset(); mock_im6_set_status_stuck(1, 0x00);
    (void)via_chameleon_im6_acquire(&s);
    check_scope_clean("timeout");
    /* bus error */
    mock_im6_reset(); mock_im6_nack_trigger(1);
    ASSERT_EQ(via_chameleon_im6_acquire(&s), 0, "trigger NACK not usable");
    ASSERT_TRUE(s.status_flags & CHAMELEON_FLAG_I2C_MISSING, "trigger NACK -> I2C_MISSING");
    check_scope_clean("bus error");
    mock_im6_reset(); mock_im6_stuck_bus(1);
    (void)via_chameleon_im6_acquire(&s);
    check_scope_clean("stuck bus");
    /* probe failure */
    mock_im6_reset(); mock_im6_set_present(0);
    ASSERT_EQ(via_chameleon_im6_probe(), 0, "probe fails");
    check_scope_clean("probe failure");
    mock_im6_reset();
    ASSERT_EQ(via_chameleon_im6_probe(), 1, "probe ok");
    check_scope_clean("probe ok");
}

static void test_im6_bus_timeout_aborts(void) {
    mock_im6_reset();
    mock_im6_timeout_next_read_of(CHAMELEON_CMD_STATUS);
    chameleon_im6_sample_t s;
    ASSERT_EQ(via_chameleon_im6_acquire(&s), 0, "not usable");
    ASSERT_TRUE(s.status_flags & CHAMELEON_FLAG_I2C_MISSING, "I2C_MISSING");
    ASSERT_EQ(s.status_read, 0, "status not read");
    ASSERT_EQ(mock_im6_reinit_count(), 1, "I2C re-init once");
    {
        size_t n; const mock_im6_call_t *c = mock_im6_calls(&n);
        size_t k = 0;
        while (k < n && !c[k].failed) k++;
        ASSERT_TRUE(k < n, "failing call found");
        ASSERT_TRUE(c[n - 1].end_ms - c[k].start_ms <= 100, "returns within 100 ms of the failing call");
        ASSERT_EQ(k, n - 1, "nothing after the failure");
        ASSERT_TRUE(mock_im6_sim_ms() - c[k].start_ms <= 100, "no sleep after the failing status read");
    }
    check_scope_clean("abort scope");
}

static void test_im6_probe_bounded(void) {
    mock_im6_reset();
    mock_im6_stuck_bus(1);
    ASSERT_EQ(via_chameleon_im6_probe(), 0, "probe fails");
    ASSERT_TRUE(mock_im6_sim_ms() <= 100, "within 100 ms");
    {
        size_t n; const mock_im6_call_t *c = mock_im6_calls(&n);
        ASSERT_TRUE(n >= 1, "probe issued a call");
        ASSERT_EQ(c[0].scoped, 1, "probe inside a tick scope");
        ASSERT_TRUE(c[0].timeout_ms <= 50, "50 ms bound");
    }
    check_scope_clean("probe scope");
}

static void test_im6_ref_nack(void) {
    mock_im6_reset();
    mock_im6_nack_reg(CHAMELEON_CMD_REF);
    chameleon_im6_sample_t s;
    ASSERT_EQ(via_chameleon_im6_acquire(&s), 1, "usable");
    ASSERT_EQ(s.ref_read, 0, "ref not read");
    ASSERT_EQ(s.ref_ohm, 0, "ref zero");
    ASSERT_EQ(s.status_flags, 0, "no I2C_MISSING");
    ASSERT_EQ(s.r2_ohm_comp, 10000, "data intact");
    ASSERT_EQ(s.module_status, 0x07, "status intact");
    ASSERT_EQ(mock_im6_reinit_count(), 0, "NACK does not re-init");
}

static void test_im6_recovers_next_cycle(void) {
    chameleon_im6_sample_t s;
    mock_im6_reset();
    mock_im6_set_status_stuck(1, 0x00);
    ASSERT_EQ(via_chameleon_im6_acquire(&s), 0, "cycle 1 times out");
    ASSERT_TRUE(s.status_flags & CHAMELEON_FLAG_TIMEOUT, "cycle 1 TIMEOUT");
    mock_im6_set_status_stuck(0, 0);
    ASSERT_EQ(via_chameleon_im6_acquire(&s), 1, "cycle 2 usable");
    ASSERT_EQ(s.status_flags, 0, "cycle 2 clean");
    ASSERT_EQ(s.module_status, 0x07, "cycle 2 status");
    ASSERT_EQ(s.r1_ohm_comp, 1100, "cycle 2 values");
    ASSERT_EQ(s.ref_ohm, 10000, "cycle 2 ref");
}

static const mock_im6_call_t *call_at(size_t i) { size_t n; const mock_im6_call_t *c = mock_im6_calls(&n); return i < n ? &c[i] : 0; }

/* Mutation guard: the 250 ms settle between the FRESH read and the first
 * register read. */
static void test_im6_settle_gap_after_fresh(void) {
    size_t n; const mock_im6_call_t *c; int idx;
    chameleon_im6_sample_t s;
    mock_im6_reset();
    ASSERT_EQ(via_chameleon_im6_acquire(&s), 1, "healthy");
    idx = mock_im6_first_ready_call();
    ASSERT_TRUE(idx >= 0, "ready read found");
    c = mock_im6_calls(&n);
    ASSERT_EQ(c[idx + 1].reg, CHAMELEON_CMD_TEMP, "first register read follows FRESH");
    ASSERT_TRUE(c[idx + 1].start_ms - c[idx].end_ms >= CHAMELEON_IM6_SETTLE_MS, "FRESH to first read >= settle");
    ASSERT_TRUE(c[idx + 1].start_ms - c[idx].end_ms <= CHAMELEON_IM6_SETTLE_MS + 5, "FRESH to first read ~ settle");
}

/* Mutation guard: the 75 ms admission reserve. Sweep the call duration so a
 * poll lands at every phase near the end of the budget; no transaction may
 * start with less than 75 ms left, and every call ends inside the budget. */
static void test_im6_admission_reserve_sweep(void) {
    chameleon_im6_sample_t s;
    uint32_t k, over;
    for (over = 0; over <= 1; over++) {
        for (k = 1; k <= 50; k++) {
            size_t n, i; const mock_im6_call_t *c;
            mock_im6_reset();
            mock_im6_set_delay_overshoot_ms(over);
            mock_im6_set_status_stuck(1, 0x00);
            mock_im6_set_call_ms(k);
            ASSERT_EQ(via_chameleon_im6_acquire(&s), 0, "stuck: not usable");
            ASSERT_TRUE(s.status_flags & CHAMELEON_FLAG_TIMEOUT, "stuck: TIMEOUT");
            c = mock_im6_calls(&n);
            for (i = 0; i < n; i++) {
                ASSERT_TRUE(c[i].start_ms + 75U <= BUDGET, "sweep: start with >= 75 ms left");
                ASSERT_TRUE(c[i].end_ms <= BUDGET, "sweep: call ends inside the budget");
            }
            ASSERT_TRUE(mock_im6_sim_ms() <= BUDGET, "sweep: returns by 3000 ms");
        }
    }
}

/* A sleep clipped to the budget must not carry the cycle past 3000 ms even
 * when the board delay ends a tick late. Ready at 2800 ms: the 250 ms settle
 * is clipped. */
static void test_im6_clipped_sleep_stays_in_budget(void) {
    chameleon_im6_sample_t s;
    uint32_t over;
    for (over = 0; over <= 2; over++) {
        mock_im6_reset();
        mock_im6_set_delay_overshoot_ms(over);
        mock_im6_set_ready_delay_ms(2800);
        ASSERT_EQ(via_chameleon_im6_acquire(&s), 0, "late ready: not usable");
        ASSERT_TRUE(s.status_flags & CHAMELEON_FLAG_TIMEOUT, "late ready: TIMEOUT");
        ASSERT_TRUE(mock_im6_sim_ms() <= BUDGET, "clipped sleep returns by 3000 ms");
        ASSERT_EQ(s.r1_ohm_comp, 0, "no values from a clipped settle");
    }
}

/* A transaction that overruns its bound (tick granularity, a slow HAL exit)
 * and finishes past 3000 ms must not be accepted. */
static void test_im6_deadline_checked_before_accept(void) {
    chameleon_im6_sample_t s;
    mock_im6_reset();
    mock_im6_set_ready_delay_ms(2300);
    mock_im6_set_extra_ms_on_reg(CHAMELEON_CMD_REF, 500);
    ASSERT_EQ(via_chameleon_im6_acquire(&s), 0, "overrun past 3000: not usable");
    ASSERT_TRUE(s.status_flags & CHAMELEON_FLAG_TIMEOUT, "overrun: TIMEOUT");
    ASSERT_EQ(s.r2_ohm_comp, 0, "overrun: nothing kept");
    ASSERT_EQ(s.ref_read, 0, "overrun: ref not kept");
}

/* Budget expiry between two mandatory reads aborts with TIMEOUT. */
static void test_im6_expiry_between_mandatory_reads(void) {
    chameleon_im6_sample_t s;
    size_t n; const mock_im6_call_t *c;
    mock_im6_reset();
    mock_im6_set_ready_delay_ms(1000);
    mock_im6_set_extra_ms_on_reg(CHAMELEON_CMD_RES_CAL2, 2500);
    ASSERT_EQ(via_chameleon_im6_acquire(&s), 0, "expiry: not usable");
    ASSERT_TRUE(s.status_flags & CHAMELEON_FLAG_TIMEOUT, "expiry: TIMEOUT");
    ASSERT_EQ(s.status_flags & CHAMELEON_FLAG_I2C_MISSING, 0, "expiry is not a bus fault");
    ASSERT_EQ(s.r1_ohm_comp, 0, "expiry: earlier reads dropped");
    ASSERT_EQ(s.soil_temp_c_x100, 0, "expiry: temperature dropped");
    c = mock_im6_calls(&n);
    ASSERT_EQ(c[n - 1].reg, CHAMELEON_CMD_RES_CAL2, "no transaction after the budget is gone");
    ASSERT_EQ(mock_im6_reads_of(CHAMELEON_CMD_RES_CAL3), 0, "CAL3 never started");
    ASSERT_EQ(mock_im6_reinit_count(), 0, "no re-init for an exhausted budget");
}

/* Reference outcomes: clean NACK keeps the sample, timeout/busy re-inits and
 * drops it as I2C_MISSING, an exhausted reserve is TIMEOUT. */
static void test_im6_ref_timeout_is_i2c_missing(void) {
    chameleon_im6_sample_t s;
    mock_im6_reset();
    mock_im6_timeout_next_read_of(CHAMELEON_CMD_REF);
    ASSERT_EQ(via_chameleon_im6_acquire(&s), 0, "ref timeout: not usable");
    ASSERT_TRUE(s.status_flags & CHAMELEON_FLAG_I2C_MISSING, "ref timeout: I2C_MISSING");
    ASSERT_EQ(s.status_flags & CHAMELEON_FLAG_TIMEOUT, 0, "ref timeout: not TIMEOUT");
    ASSERT_EQ(mock_im6_reinit_count(), 1, "ref timeout: I2C re-init once");
    ASSERT_EQ(s.r2_ohm_comp, 0, "ref timeout: data dropped");
    ASSERT_EQ(s.ref_read, 0, "ref timeout: ref not read");
    check_scope_clean("ref timeout scope");
}

static void test_im6_ref_no_reserve_is_timeout(void) {
    chameleon_im6_sample_t s;
    mock_im6_reset();
    mock_im6_set_ready_delay_ms(100);
    mock_im6_set_extra_ms_on_reg(CHAMELEON_CMD_ID, 2700);
    ASSERT_EQ(via_chameleon_im6_acquire(&s), 0, "no reserve: not usable");
    ASSERT_TRUE(s.status_flags & CHAMELEON_FLAG_TIMEOUT, "no reserve: TIMEOUT");
    ASSERT_EQ(s.status_flags & CHAMELEON_FLAG_I2C_MISSING, 0, "no reserve: not I2C_MISSING");
    ASSERT_EQ(mock_im6_reads_of(CHAMELEON_CMD_REF), 0, "REF not started");
    ASSERT_EQ(s.r1_ohm_comp, 0, "no reserve: data dropped");
}

/* A NACKed trigger ends the cycle at once: no status read, no sleep. */
static void test_im6_trigger_nack_ends_cycle(void) {
    chameleon_im6_sample_t s;
    mock_im6_reset();
    mock_im6_nack_trigger(1);
    ASSERT_EQ(via_chameleon_im6_acquire(&s), 0, "trigger NACK: not usable");
    ASSERT_TRUE(s.status_flags & CHAMELEON_FLAG_I2C_MISSING, "trigger NACK: I2C_MISSING");
    ASSERT_EQ(mock_im6_reads_of(CHAMELEON_CMD_STATUS), 0, "no status read after a NACKed trigger");
    ASSERT_EQ(mock_im6_sleep_total_ms(), 0, "no sleep after a NACKed trigger");
    ASSERT_EQ(mock_im6_reinit_count(), 0, "clean NACK does not re-init");
}

/* Nothing sleeps after a failing status read. */
static void test_im6_no_sleep_after_failed_status_read(void) {
    chameleon_im6_sample_t s;
    const mock_im6_call_t *f;
    size_t i = 0;
    mock_im6_reset();
    mock_im6_nack_reg(CHAMELEON_CMD_STATUS);
    ASSERT_EQ(via_chameleon_im6_acquire(&s), 0, "status NACK: not usable");
    ASSERT_TRUE(s.status_flags & CHAMELEON_FLAG_I2C_MISSING, "status NACK: I2C_MISSING");
    while ((f = call_at(i)) != 0 && !f->failed) i++;
    ASSERT_TRUE(f != 0, "failing call found");
    ASSERT_TRUE(mock_im6_sim_ms() - f->start_ms <= 20, "no sleep after the failing read");
    ASSERT_EQ(mock_im6_sleep_total_ms(), 0, "nothing slept at all");
}

/* ---- V3 payload ---- */

static const uint8_t V3_HEALTHY_R2_OPEN[41] = {
    0x03, 0xf2, 0x07, 0xe4, 0x0b, 0xd6, 0x08, 0x21,
    0x03,
    0x20,
    0x07, 0xc3,
    0x00, 0x04, 0x4c,
    0x98, 0x96, 0x7f,
    0x01, 0x8b, 0x50,
    0x00, 0x04, 0xb0,
    0x98, 0x96, 0x7f,
    0x01, 0x8f, 0x38,
    0x28, 0x6d, 0x6a, 0xdb, 0x0f, 0x00, 0x00, 0xf1,
    0x07,
    0x27, 0x10
};

static void fill_vector_sample(chameleon_im6_sample_t *s) {
    memset(s, 0, sizeof(*s));
    s->adc_pa0_mv = 0x03f2; s->adc_pa1_mv = 0x07e4; s->adc_pa4_mv = 0x0bd6;
    s->mod3_status = 0x08; s->battery_mv = 3300;
    s->status_flags = 0;
    s->soil_temp_c_x100 = 1987;
    s->r1_ohm_comp = 1100; s->r2_ohm_comp = OPEN; s->r3_ohm_comp = 101200;
    s->r1_ohm_raw = 1200;  s->r2_ohm_raw = OPEN;  s->r3_ohm_raw = 102200;
    memcpy(s->array_id, ID_FIXTURE, 8);
    s->module_status = 0x07; s->status_read = 1; s->ref_read = 1; s->ref_ohm = 10000;
}

static void test_payload_v3_layout(void) {
    uint8_t buf[64];
    chameleon_im6_sample_t s;
    fill_vector_sample(&s);
    memset(buf, 0xAA, sizeof(buf));
    ASSERT_EQ(chameleon_payload_encode_v3(buf, sizeof(buf), &s), 41, "41 bytes");
    ASSERT_TRUE(memcmp(buf, V3_HEALTHY_R2_OPEN, 41) == 0, "V3_HEALTHY_R2_OPEN byte for byte");
    ASSERT_EQ(buf[41], 0xAA, "no overrun");
    ASSERT_EQ(chameleon_payload_encode_v3(buf, 40, &s), 0, "short buffer");
    ASSERT_EQ(chameleon_payload_encode_v3(0, 41, &s), 0, "null buffer");
    ASSERT_EQ(chameleon_payload_encode_v3(buf, 41, 0), 0, "null sample");
}

static void test_payload_v3_open_from_values(void) {
    uint8_t buf[41];
    chameleon_im6_sample_t s;
    fill_vector_sample(&s);
    s.r2_ohm_comp = 10000; s.r2_ohm_raw = 10200;       /* R2 connected */
    s.r1_ohm_comp = OPEN;                              /* CH1: comp only */
    s.r3_ohm_comp = 101200; s.r3_ohm_raw = OPEN;       /* CH3: raw only */
    s.status_flags = 0;                                /* caller sets nothing */
    (void)chameleon_payload_encode_v3(buf, sizeof(buf), &s);
    ASSERT_EQ(buf[9], CHAMELEON_FLAG_CH1_OPEN | CHAMELEON_FLAG_CH3_OPEN, "open bits derived from comp or raw");
    s.r1_ohm_comp = OPEN - 1U; s.r3_ohm_raw = OPEN - 1U;
    (void)chameleon_payload_encode_v3(buf, sizeof(buf), &s);
    ASSERT_EQ(buf[9], 0, "9999998 is not open");
    fill_vector_sample(&s);
    s.status_flags = CHAMELEON_FLAG_TIMEOUT;
    (void)chameleon_payload_encode_v3(buf, sizeof(buf), &s);
    ASSERT_EQ(buf[9], CHAMELEON_FLAG_TIMEOUT | CHAMELEON_FLAG_CH2_OPEN, "caller flags kept, open ORed in");
}

static void test_payload_v3_saturation(void) {
    uint8_t buf[41];
    chameleon_im6_sample_t s;
    fill_vector_sample(&s);
    s.ref_ohm = 75536;
    (void)chameleon_payload_encode_v3(buf, sizeof(buf), &s);
    ASSERT_EQ(buf[39], 0xFF, "ref high"); ASSERT_EQ(buf[40], 0xFE, "ref saturates to 0xFFFE");
    s.ref_ohm = 0xFFFE;
    (void)chameleon_payload_encode_v3(buf, sizeof(buf), &s);
    ASSERT_EQ(buf[39], 0xFF, "0xFFFE high"); ASSERT_EQ(buf[40], 0xFE, "0xFFFE stays");
    s.ref_ohm = 0xFFFD;
    (void)chameleon_payload_encode_v3(buf, sizeof(buf), &s);
    ASSERT_EQ(buf[40], 0xFD, "0xFFFD stays");
    s.ref_read = 0; s.ref_ohm = 0;
    (void)chameleon_payload_encode_v3(buf, sizeof(buf), &s);
    ASSERT_EQ(buf[39], 0xFF, "not read high"); ASSERT_EQ(buf[40], 0xFF, "not read = 0xFFFF");
    s.status_read = 0; s.module_status = 0x07;
    (void)chameleon_payload_encode_v3(buf, sizeof(buf), &s);
    ASSERT_EQ(buf[38], 0x00, "status 0 when not read");
    fill_vector_sample(&s);
    s.r1_ohm_comp = 20000000U; s.r1_ohm_raw = 20000000U;
    (void)chameleon_payload_encode_v3(buf, sizeof(buf), &s);
    ASSERT_EQ(buf[12], 0xFF, "u24 sat 0"); ASSERT_EQ(buf[13], 0xFF, "u24 sat 1"); ASSERT_EQ(buf[14], 0xFF, "u24 sat 2");
    ASSERT_EQ(buf[21], 0xFF, "raw sat 0"); ASSERT_EQ(buf[23], 0xFF, "raw sat 2");
    ASSERT_TRUE(buf[9] & CHAMELEON_FLAG_CH1_OPEN, "open bit set for a saturated value");
    ASSERT_EQ(buf[9] & 0x80, 0, "bit 0x80 reserved zero");
    fill_vector_sample(&s);
    s.status_flags = 0xFF;
    (void)chameleon_payload_encode_v3(buf, sizeof(buf), &s);
    ASSERT_EQ(buf[9], 0x7F, "0x80 masked");
}

int main(void) {
    test_im6_ready_healthy();
    test_im6_probe_not_ok();
    test_im6_all_ff_rom();
    test_im6_partial_open();
    test_im6_partial_open_raw_only();
    test_im6_equal_raw_comp_ok();
    test_im6_stale_fresh_not_accepted();
    test_im6_fresh_timeout();
    test_im6_late_ready_slow_reads();
    test_im6_budget_across_rtc_wrap();
    test_im6_tick_override_scoped();
    test_im6_bus_timeout_aborts();
    test_im6_probe_bounded();
    test_im6_ref_nack();
    test_im6_recovers_next_cycle();
    test_im6_settle_gap_after_fresh();
    test_im6_admission_reserve_sweep();
    test_im6_clipped_sleep_stays_in_budget();
    test_im6_deadline_checked_before_accept();
    test_im6_expiry_between_mandatory_reads();
    test_im6_ref_timeout_is_i2c_missing();
    test_im6_ref_no_reserve_is_timeout();
    test_im6_trigger_nack_ends_cycle();
    test_im6_no_sleep_after_failed_status_read();
    test_payload_v3_layout();
    test_payload_v3_open_from_values();
    test_payload_v3_saturation();
    printf("test_chameleon_im6 OK\n");
    return 0;
}
