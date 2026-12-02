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
    int d0 = 0, d1 = 0;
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
    /* the second dump starts 500 ms after the capture, the first at it; times
     * are the I2C calls' own start times, not the print times */
    {
        size_t k, first_temp = 0, second_temp = 0, nt = 0;
        uint64_t t0 = c[0].start_ms;
        for (k = 0; k < mock_im6_diag_line_count(); k++) if (strcmp(mock_im6_diag_tag(k), "cap") == 0) break;
        t_cap = mock_im6_diag_a(k);
        for (k = 0; k < n; k++) {
            if (!c[k].is_write && c[k].reg == CHAMELEON_CMD_TEMP) { if (nt == 0) first_temp = k; else second_temp = k; nt++; }
        }
        ASSERT_EQ(nt, 2, "two dumps");
        ASSERT_TRUE(c[first_temp].start_ms - t0 >= t_cap, "first dump not before the capture");
        ASSERT_TRUE(c[first_temp].start_ms - t0 <= t_cap + 5, "first dump at the transition");
        t1 = c[second_temp].start_ms - t0;
        ASSERT_TRUE(t1 >= t_cap + 500, "second dump 500 ms after the capture");
        ASSERT_TRUE(t1 <= t_cap + 505, "second dump on time");
    }
    (void)d0; (void)d1;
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

/* A clean NACK of 0x24 is an answer, not a fault: both dumps run to the end. */
static void test_diag_ref_nack_continues(void) {
    int i;
    mock_im6_reset();
    mock_im6_nack_reg(CHAMELEON_CMD_REF);
    via_chameleon_im6_diag_cycle();
    ASSERT_EQ(mock_im6_reads_of(CHAMELEON_CMD_REF), 2, "reference tried in both dumps");
    ASSERT_EQ(mock_im6_reads_of(CHAMELEON_CMD_ID), 2, "ID read after the NACK");
    ASSERT_EQ(mock_im6_reads_of(CHAMELEON_CMD_WAKE), 2, "wake count read after the NACK");
    ASSERT_EQ(lines_tagged("done"), 1, "cycle completes");
    ASSERT_EQ(mock_im6_reinit_count(), 0, "no bus reset");
    i = reg_line_index(0, CHAMELEON_CMD_REF, 0);
    ASSERT_TRUE(i >= 0, "reference line");
    ASSERT_EQ(mock_im6_diag_c((size_t)i), 2, "logged as NACK");
    /* a NACK anywhere else still ends the cycle, as does a timeout on 0x24 */
    mock_im6_reset();
    mock_im6_nack_reg(CHAMELEON_CMD_RES_RAW1);
    via_chameleon_im6_diag_cycle();
    ASSERT_EQ(lines_tagged("done"), 0, "other NACK ends the cycle");
    mock_im6_reset();
    mock_im6_timeout_next_read_of(CHAMELEON_CMD_REF);
    via_chameleon_im6_diag_cycle();
    ASSERT_EQ(lines_tagged("done"), 0, "timeout on 0x24 ends the cycle");
    ASSERT_EQ(mock_im6_reads_of(CHAMELEON_CMD_ID), 0, "nothing after the timeout");
}

/* 0x01 is signed: -127.00 C must not read as 52836. */
static void test_diag_temp_signed(void) {
    int i;
    mock_im6_reset();
    mock_im6_set_temp_x100(-12700);
    via_chameleon_im6_diag_cycle();
    i = reg_line_index(0, CHAMELEON_CMD_TEMP, 0);
    ASSERT_TRUE(i >= 0, "temperature line");
    ASSERT_TRUE((int32_t)mock_im6_diag_b((size_t)i) == -12700, "sign-extended");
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

/* Review round 2, finding 3: UART output must not move the capture. With a slow
 * UART (25 ms a line) and with a dead one, every I2C call starts at the same
 * moment as with an instant UART, so FRESH is stamped at I2C completion and the
 * dumps land at 0 and 500 ms. The transcript prints only after the cycle. */
static void record_times(uint64_t *out, size_t cap, size_t *nout, uint64_t *t0) {
    size_t n, i; const mock_im6_call_t *c = mock_im6_calls(&n);
    for (i = 0; i < n && i < cap; i++) out[i] = c[i].start_ms - c[0].start_ms;
    *nout = n < cap ? n : cap; *t0 = c[0].start_ms;
}

static void test_diag_uart_does_not_shift_capture(void) {
    static uint64_t base[512], other[512];
    size_t nb, no, i, k; uint64_t t0b, t0o;
    uint32_t t_cap = 0;
    int mode;
    mock_im6_reset();
    via_chameleon_im6_diag_cycle();
    record_times(base, 512, &nb, &t0b);
    for (k = 0; k < mock_im6_diag_line_count(); k++) if (strcmp(mock_im6_diag_tag(k), "cap") == 0) t_cap = mock_im6_diag_a(k);
    ASSERT_TRUE(t_cap > 0, "baseline has a capture");
    for (mode = 0; mode < 2; mode++) {
        mock_im6_reset();
        if (mode == 0) mock_im6_diag_print_cost(25); else mock_im6_diag_stall(1);
        via_chameleon_im6_diag_cycle();
        record_times(other, 512, &no, &t0o);
        ASSERT_EQ(no, nb, "same number of I2C calls");
        for (i = 0; i < nb; i++) ASSERT_EQ(other[i], base[i], "I2C call timestamp unchanged by the UART");
    }
    /* and with a slow UART the first dump is at the capture, the second 500 ms later */
    {
        const mock_im6_call_t *c; size_t n, nt = 0; uint64_t first = 0, second = 0;
        mock_im6_reset();
        mock_im6_diag_print_cost(25);
        via_chameleon_im6_diag_cycle();
        c = mock_im6_calls(&n);
        for (k = 0; k < n; k++) if (!c[k].is_write && c[k].reg == CHAMELEON_CMD_TEMP) { if (nt == 0) first = c[k].start_ms - c[0].start_ms; else second = c[k].start_ms - c[0].start_ms; nt++; }
        ASSERT_EQ(nt, 2, "two dumps with a slow UART");
        ASSERT_TRUE(first >= t_cap && first <= t_cap + 5, "slow UART: first dump at 0");
        ASSERT_TRUE(second >= t_cap + 500 && second <= t_cap + 505, "slow UART: second dump at 500");
        /* nothing printed before the capture ended: the first print is after the last I2C call */
        ASSERT_TRUE(mock_im6_diag_at_ms(0) >= c[n - 1].end_ms, "transcript printed after the capture");
    }
}

/* The second dump lands 500 ms after the capture whatever the poll phase: with
 * calls of 7, 11 and 13 ms the polls do not fall on t_cap + 500. It can be late
 * only by the status read already in flight when 500 ms passes. */
static void test_diag_second_dump_exact_for_any_poll_phase(void) {
    static const uint32_t call_ms[] = { 7, 11, 13 };
    size_t j, k, n, nt;
    for (j = 0; j < 3; j++) {
        const mock_im6_call_t *c; uint32_t t_cap = 0; uint64_t first = 0, second = 0;
        mock_im6_reset();
        mock_im6_set_call_ms(call_ms[j]);
        via_chameleon_im6_diag_cycle();
        for (k = 0; k < mock_im6_diag_line_count(); k++) if (strcmp(mock_im6_diag_tag(k), "cap") == 0) t_cap = mock_im6_diag_a(k);
        ASSERT_TRUE(t_cap > 0, "capture found");
        c = mock_im6_calls(&n); nt = 0;
        for (k = 0; k < n; k++) if (!c[k].is_write && c[k].reg == CHAMELEON_CMD_TEMP) { if (nt == 0) first = c[k].start_ms - c[0].start_ms; else second = c[k].start_ms - c[0].start_ms; nt++; }
        ASSERT_EQ(nt, 2, "two dumps");
        ASSERT_TRUE(first >= t_cap && first <= t_cap + 5, "first dump at the capture");
        /* late by at most the one status read that was already in flight */
        ASSERT_TRUE(second >= t_cap + 500 && second <= t_cap + 505 + call_ms[j], "second dump at 500 ms for any poll phase");
    }
}

/* Boot status log likewise: the three polls keep their 50 ms spacing under a slow UART. */
static void test_diag_boot_not_shifted_by_uart(void) {
    size_t n; const mock_im6_call_t *c;
    mock_im6_reset();
    mock_im6_diag_print_cost(25);
    via_chameleon_im6_diag_boot();
    c = mock_im6_calls(&n);
    ASSERT_EQ(n, 3, "three status reads");
    ASSERT_TRUE(c[1].start_ms - c[0].start_ms <= 55, "boot poll 1 not delayed by a print");
    ASSERT_TRUE(c[2].start_ms - c[1].start_ms <= 55, "boot poll 2 not delayed by a print");
    ASSERT_TRUE(mock_im6_diag_at_ms(0) >= c[2].end_ms, "boot transcript printed after the polls");
}

/* The transcript buffer is bounded: a flood is counted, not overrun. */
static void test_diag_transcript_bounded(void) {
    mock_im6_reset();
    via_chameleon_im6_diag_cycle();
    ASSERT_TRUE(mock_im6_diag_line_count() <= 128, "a full cycle fits the buffer");
    ASSERT_EQ(lines_tagged("ovf"), 0, "no overflow in a normal cycle");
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
    test_diag_ref_nack_continues();
    test_diag_temp_signed();
    test_diag_print_is_bounded();
    test_diag_uart_does_not_shift_capture();
    test_diag_second_dump_exact_for_any_poll_phase();
    test_diag_boot_not_shifted_by_uart();
    test_diag_transcript_bounded();
    test_diag_run_period_and_watchdog();
    printf("test_chameleon_im6_diag OK\n");
    return 0;
}
