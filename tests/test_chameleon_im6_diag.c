/* Host tests for the bench-only diagnostic image (-DCHAMELEON_IM6_DIAG). */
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
    if (!(cond)) { fprintf(stderr, "FAIL %s (%s:%d)\n", (label), __FILE__, __LINE__); exit(1); } \
} while (0)

static size_t lines_tagged(const char *tag) {
    size_t i, c = 0;
    for (i = 0; i < mock_im6_diag_line_count(); i++) if (strcmp(mock_im6_diag_tag(i), tag) == 0) c++;
    return c;
}

static int reg_line_index(uint32_t round, uint8_t reg, size_t from) {
    size_t i;
    for (i = from; i < mock_im6_diag_line_count(); i++) {
        if (strcmp(mock_im6_diag_tag(i), "reg") == 0 && mock_im6_diag_a(i) == ((round << 8) | reg)) return (int)i;
        if (strcmp(mock_im6_diag_tag(i), "id") == 0 && reg == CHAMELEON_CMD_ID && mock_im6_diag_a(i) == round) return (int)i;
    }
    return -1;
}

static size_t writes_of_trigger(void) { return mock_im6_trigger_count(); }

/* Status at boot, before any trigger. The boot path writes nothing. */
static void test_diag_boot_status_only(void) {
    size_t n, i; const mock_im6_call_t *c;
    mock_im6_reset();
    via_chameleon_im6_diag_boot();
    c = mock_im6_calls(&n);
    ASSERT_EQ(n, 3, "three status reads");
    for (i = 0; i < n; i++) {
        ASSERT_EQ(c[i].is_write, 0, "no write at boot");
        ASSERT_EQ(c[i].reg, CHAMELEON_CMD_STATUS, "status register");
        ASSERT_EQ(c[i].scoped, 1, "scoped");
    }
    ASSERT_EQ(writes_of_trigger(), 0, "no trigger before the cycle");
    ASSERT_EQ(lines_tagged("st"), 3, "three status lines");
}

/* One cycle on a datasheet-shaped module: trigger, status for 3000 ms at ~50 ms,
 * the full register set at clear->set and again 500 ms later, no ordinary acquire. */
static void test_diag_cycle_captures_twice(void) {
    size_t n, i, st = 0; const mock_im6_call_t *c;
    int d0, d1;
    uint64_t t_cap, t1;
    mock_im6_reset();
    via_chameleon_im6_diag_cycle();
    c = mock_im6_calls(&n);
    ASSERT_EQ(writes_of_trigger(), 1, "one trigger");
    ASSERT_TRUE(c[0].is_write && c[0].reg == CHAMELEON_CMD_TRIGGER, "trigger first");
    ASSERT_EQ(lines_tagged("trig"), 1, "trigger line");
    ASSERT_EQ(lines_tagged("cap"), 1, "one capture event");
    ASSERT_EQ(lines_tagged("done"), 1, "cycle completes");
    for (i = 0; i < n; i++) {
        ASSERT_EQ(c[i].scoped, 1, "every call scoped");
        ASSERT_TRUE(c[i].timeout_ms <= CHAMELEON_IM6_TXN_TIMEOUT_MS, "bounded");
        if (!c[i].is_write && c[i].reg == CHAMELEON_CMD_STATUS) st++;
    }
    /* status logging runs through the whole 3000 ms window at ~50 ms spacing */
    ASSERT_TRUE(st >= 50, "status polled through the window");
    {
        uint64_t prev = 0, maxgap = 0, last = 0;
        int first = 1;
        for (i = 0; i < n; i++) {
            if (c[i].is_write || c[i].reg != CHAMELEON_CMD_STATUS) continue;
            if (!first && c[i].start_ms - prev > maxgap) maxgap = c[i].start_ms - prev;
            first = 0; prev = c[i].start_ms; last = c[i].start_ms;
        }
        ASSERT_TRUE(last >= 2900, "status still read near the end of the window");
        /* dumps interleave, so allow their length; polls themselves are ~50 ms */
        ASSERT_TRUE(maxgap <= 200, "no long gap in status logging");
    }
    /* both dumps carry every register, incl. 0x24, 0x30 and 0x42 */
    {
        static const uint8_t regs[] = {
            CHAMELEON_CMD_TEMP, CHAMELEON_CMD_RES_CAL1, CHAMELEON_CMD_RES_CAL2, CHAMELEON_CMD_RES_CAL3,
            CHAMELEON_CMD_RES_RAW1, CHAMELEON_CMD_RES_RAW2, CHAMELEON_CMD_RES_RAW3,
            CHAMELEON_CMD_REF, CHAMELEON_CMD_ID, CHAMELEON_CMD_WAKE };
        size_t r;
        for (r = 0; r < sizeof(regs); r++) {
            ASSERT_TRUE(reg_line_index(0, regs[r], 0) >= 0, "round 0 register line");
            ASSERT_TRUE(reg_line_index(1, regs[r], 0) >= 0, "round 1 register line");
            ASSERT_EQ(mock_im6_reads_of(regs[r]), 2, "each register read exactly twice");
        }
    }
    /* the second dump starts >= 500 ms after the capture, the first at the capture */
    {
        size_t k;
        for (k = 0; k < mock_im6_diag_line_count(); k++) if (strcmp(mock_im6_diag_tag(k), "cap") == 0) break;
        t_cap = mock_im6_diag_a(k);
        d0 = reg_line_index(0, CHAMELEON_CMD_TEMP, 0);
        d1 = reg_line_index(1, CHAMELEON_CMD_TEMP, 0);
        ASSERT_TRUE(d0 >= 0 && d1 >= 0, "dumps found");
        t1 = mock_im6_diag_at_ms((size_t)d1);
        ASSERT_TRUE(t1 >= t_cap + 500, "second dump 500 ms after the capture");
        ASSERT_TRUE(t1 <= t_cap + 700, "second dump not late");
        ASSERT_TRUE(mock_im6_diag_at_ms((size_t)d0) <= t_cap + 100, "first dump at the transition");
    }
    ASSERT_EQ(mock_im6_calls_outside_scope(), 0, "no call outside a scope");
    ASSERT_EQ(mock_im6_scope_open(), 0, "scope closed");
}

/* No clear->set within 3000 ms: say so, dump once. */
static void test_diag_no_transition_dumps_once(void) {
    mock_im6_reset();
    mock_im6_set_status_stuck(1, 0x07);
    via_chameleon_im6_diag_cycle();
    ASSERT_EQ(lines_tagged("notrans"), 1, "reports no transition");
    ASSERT_EQ(lines_tagged("cap"), 0, "no capture event");
    ASSERT_TRUE(reg_line_index(0, CHAMELEON_CMD_WAKE, 0) >= 0, "dumped once");
    ASSERT_TRUE(reg_line_index(1, CHAMELEON_CMD_WAKE, 0) < 0, "no second dump");
}

/* Any bus fault ends the whole cycle: nothing is attempted afterwards. */
static void test_diag_fault_ends_whole_cycle(void) {
    size_t before, n, k;
    int total;
    /* find how many calls a clean cycle makes */
    mock_im6_reset();
    via_chameleon_im6_diag_cycle();
    (void)mock_im6_calls(&before);
    ASSERT_TRUE(before > 60, "clean cycle size");
    total = (int)before;
    /* fault at several points: trigger, mid-status, first dump, between dumps, second dump */
    {
        int points[6];
        size_t pi;
        points[0] = 0; points[1] = 5; points[2] = 40;
        points[3] = total / 2; points[4] = total - 3; points[5] = total - 1;
        for (pi = 0; pi < 6; pi++) {
            const mock_im6_call_t *c;
            mock_im6_reset();
            (void)mock_im6_fault_at_call(points[pi]);
            via_chameleon_im6_diag_cycle();
            c = mock_im6_calls(&n);
            ASSERT_EQ(n, (size_t)points[pi] + 1, "no call after the fault");
            ASSERT_TRUE(c[n - 1].failed, "last call is the failure");
            ASSERT_EQ(mock_im6_reinit_count(), 1, "bus timeout re-initialised once");
            ASSERT_EQ(lines_tagged("done"), 0, "faulted cycle is not done");
            ASSERT_TRUE(mock_im6_sim_ms() - c[n - 1].start_ms <= 100, "returns at once after the fault");
            for (k = 0; k < n; k++) ASSERT_EQ(c[k].scoped, 1, "scoped");
        }
    }
    /* a faulting first dump does not go on to the second */
    mock_im6_reset();
    {
        size_t i0;
        const mock_im6_call_t *c;
        mock_im6_reset();
        via_chameleon_im6_diag_cycle();
        c = mock_im6_calls(&n);
        for (i0 = 0; i0 < n; i0++) if (!c[i0].is_write && c[i0].reg == CHAMELEON_CMD_TEMP) break;
        mock_im6_reset();
        (void)mock_im6_fault_at_call((int)i0);
        via_chameleon_im6_diag_cycle();
        ASSERT_EQ(mock_im6_reads_of(CHAMELEON_CMD_TEMP), 1, "no second dump after a fault in the first");
    }
}

/* A stalled UART cannot hold the node: each line is dropped after its bound. */
static void test_diag_print_is_bounded(void) {
    mock_im6_reset();
    mock_im6_diag_stall(1);
    via_chameleon_im6_diag_boot();
    ASSERT_TRUE(mock_im6_sim_ms() < 3U * (CHAMELEON_IM6_DIAG_PRINT_MS + 100U) + 200U, "boot ends with a dead UART");
    ASSERT_TRUE(mock_im6_diag_dropped() >= 3, "attempts were made");
    ASSERT_EQ(mock_im6_diag_line_count(), 0, "nothing queued");
    mock_im6_reset();
    mock_im6_diag_stall(1);
    via_chameleon_im6_diag_cycle();
    ASSERT_TRUE(mock_im6_sim_ms() < 60000U, "a cycle with a dead UART ends");
}

/* One capture cycle per period, watchdog refreshed in slices, no uplink path. */
static void test_diag_run_period_and_watchdog(void) {
    size_t n; const mock_im6_call_t *c;
    size_t i, trigs = 0;
    uint64_t t_a = 0, t_b = 0;
    mock_im6_reset();
    via_chameleon_im6_diag_run(2);
    ASSERT_EQ(writes_of_trigger(), 2, "two cycles");
    c = mock_im6_calls(&n);
    for (i = 0; i < n; i++) {
        if (c[i].is_write && c[i].reg == CHAMELEON_CMD_TRIGGER) { if (trigs == 0) t_a = c[i].start_ms; else t_b = c[i].start_ms; trigs++; }
    }
    ASSERT_TRUE(t_b - t_a >= CHAMELEON_IM6_DIAG_PERIOD_MS - 10, "60 s between cycles");
    ASSERT_TRUE(t_b - t_a <= CHAMELEON_IM6_DIAG_PERIOD_MS + 10, "60 s between cycles, not later");
    ASSERT_TRUE(mock_im6_wdg_count() >= 100, "watchdog refreshed in the wait slices and per line");
    /* the first cycle starts only after the boot status reads, which write nothing */
    ASSERT_TRUE(!c[0].is_write && c[0].reg == CHAMELEON_CMD_STATUS, "boot status read comes first");
    ASSERT_EQ(mock_im6_reads_of(CHAMELEON_CMD_WAKE), 4, "0x42 only inside the dumps");
}

int main(void) {
    test_diag_boot_status_only();
    test_diag_cycle_captures_twice();
    test_diag_no_transition_dumps_once();
    test_diag_fault_ends_whole_cycle();
    test_diag_print_is_bounded();
    test_diag_run_period_and_watchdog();
    printf("test_chameleon_im6_diag OK\n");
    return 0;
}
