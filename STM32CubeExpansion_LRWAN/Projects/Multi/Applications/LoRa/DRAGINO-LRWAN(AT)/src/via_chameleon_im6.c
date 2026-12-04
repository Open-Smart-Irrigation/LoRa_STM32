#include "via_chameleon_im6.h"
#include <string.h>

/* IM6 acquisition. Every board I2C call goes through txn_write/txn_read, which
 * open a tick scope around the call, cap its timeout by the remaining budget
 * and re-initialise I2C1 on a bus timeout. Time is read from the RTC-backed
 * board clock only; HAL_GetTick is frozen on this target. Sleeps wait against
 * one RTC deadline: HAL_Delay is DelayMs -> HW_RTC_DelayMs, a busy poll on the
 * 1/1024 s RTC tick that floors the requested ticks, so a relative delay can
 * end a tick either side of its request. */

typedef enum {
    RC_OK = 0,
    RC_NOBUDGET,   /* fewer than CHAMELEON_IM6_MIN_TXN_MS left, nothing started */
    RC_FAIL,       /* NACK or bus error */
    RC_BUS_TIMEOUT /* timeout or busy; I2C1 already re-initialised */
} rc_t;

static uint32_t le32(const uint8_t *p) {
    return ((uint32_t)p[0]) | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static int16_t le16(const uint8_t *p) {
    return (int16_t)(((uint16_t)p[0]) | ((uint16_t)p[1] << 8));
}

static uint32_t remaining_ms(uint32_t t0, uint32_t limit) {
    uint32_t e = chameleon_board_elapsed_ms(t0);
    return e >= limit ? 0U : limit - e;
}

/* Valid only when rem >= CHAMELEON_IM6_MIN_TXN_MS. */
static uint32_t txn_timeout_ms(uint32_t rem) {
    uint32_t t = rem - CHAMELEON_IM6_BUS_BUSY_MS;
    return t > CHAMELEON_IM6_TXN_TIMEOUT_MS ? CHAMELEON_IM6_TXN_TIMEOUT_MS : t;
}

static rc_t classify(chameleon_i2c_status_t st) {
    if (st == CHAMELEON_I2C_OK) return RC_OK;
    if (st == CHAMELEON_I2C_ERR_TIMEOUT) {
        chameleon_board_i2c_reinit();
        return RC_BUS_TIMEOUT;
    }
    return RC_FAIL;
}

static rc_t txn_write(uint32_t t0, uint32_t limit, const uint8_t *data, size_t len) {
    uint32_t rem = remaining_ms(t0, limit);
    chameleon_i2c_status_t st;
    if (rem < CHAMELEON_IM6_MIN_TXN_MS) return RC_NOBUDGET;
    chameleon_board_tick_scope(1);
    st = chameleon_board_i2c_write_to(CHAMELEON_I2C_ADDR_7BIT, data, len, txn_timeout_ms(rem));
    chameleon_board_tick_scope(0);
    return classify(st);
}

static rc_t txn_read(uint32_t t0, uint32_t limit, uint8_t reg, uint8_t *buf, size_t len) {
    uint32_t rem = remaining_ms(t0, limit);
    chameleon_i2c_status_t st;
    if (rem < CHAMELEON_IM6_MIN_TXN_MS) return RC_NOBUDGET;
    chameleon_board_tick_scope(1);
    st = chameleon_board_i2c_read_reg_to(CHAMELEON_I2C_ADDR_7BIT, reg, buf, len, txn_timeout_ms(rem));
    chameleon_board_tick_scope(0);
    return classify(st);
}

/* Wait ms from now, but never past the same RTC deadline the transactions are
 * admitted against: the target is clipped to limit minus a tick margin and the
 * wait loops on elapsed time, so a delay that ends a tick early or late cannot
 * carry the cycle past limit. */
static void sleep_until(uint32_t t0, uint32_t limit, uint32_t ms) {
    uint32_t cap = limit > CHAMELEON_IM6_TICK_MARGIN_MS ? limit - CHAMELEON_IM6_TICK_MARGIN_MS : 0U;
    uint32_t e = chameleon_board_elapsed_ms(t0);
    uint32_t target = e + ms;
    if (target > cap) target = cap;
    while ((e = chameleon_board_elapsed_ms(t0)) < target) {
        chameleon_board_delay_ms(target - e);
    }
}

int via_chameleon_im6_probe(void) {
    uint32_t t0 = chameleon_board_millis();
    return txn_write(t0, CHAMELEON_IM6_BUDGET_MS, 0, 0) == RC_OK ? 1 : 0;
}

/* Abort: no measurement from this cycle is kept. */
static int abort_cycle(chameleon_im6_sample_t *s, rc_t rc) {
    s->status_flags |= (rc == RC_NOBUDGET) ? CHAMELEON_FLAG_TIMEOUT : CHAMELEON_FLAG_I2C_MISSING;
    s->soil_temp_c_x100 = 0;
    s->r1_ohm_comp = s->r2_ohm_comp = s->r3_ohm_comp = 0;
    s->r1_ohm_raw = s->r2_ohm_raw = s->r3_ohm_raw = 0;
    memset(s->array_id, 0, sizeof(s->array_id));
    s->ref_read = 0;
    s->ref_ohm = 0;
    s->battery_mv = chameleon_board_battery_mv();
    return 0;
}

int via_chameleon_im6_acquire(chameleon_im6_sample_t *s) {
    static const uint8_t cmd_trigger = CHAMELEON_CMD_TRIGGER;
    uint32_t t0;
    uint8_t b[8];
    uint8_t cleared = 0;
    rc_t rc;
    int i;
    uint32_t *comp[3];
    uint32_t *raw[3];

    if (s == 0) return 0;
    memset(s, 0, sizeof(*s));
    comp[0] = &s->r1_ohm_comp; comp[1] = &s->r2_ohm_comp; comp[2] = &s->r3_ohm_comp;
    raw[0]  = &s->r1_ohm_raw;  raw[1]  = &s->r2_ohm_raw;  raw[2]  = &s->r3_ohm_raw;

#ifdef CHAMELEON_DUMMY
    {
        /* The healthy fixture with R2 connected. */
        static const uint8_t dummy_id[8] = {0x28, 0x6D, 0x6A, 0xDB, 0x0F, 0x00, 0x00, 0xF1};
        s->soil_temp_c_x100 = 1987;
        s->r1_ohm_comp = 1100U;  s->r2_ohm_comp = 10000U; s->r3_ohm_comp = 101200U;
        s->r1_ohm_raw  = 1200U;  s->r2_ohm_raw  = 10000U; s->r3_ohm_raw  = 102200U;
        memcpy(s->array_id, dummy_id, 8);
        s->module_status = 0x07U; s->status_read = 1; s->ref_read = 1; s->ref_ohm = 10000U;
        s->battery_mv = chameleon_board_battery_mv();
        return 1;
    }
#endif

    t0 = chameleon_board_millis();

    rc = txn_write(t0, CHAMELEON_IM6_BUDGET_MS, &cmd_trigger, 1);
    if (rc != RC_OK) return abort_cycle(s, rc);

    /* Rule A: accept only after FRESH was seen clear and then set again. */
    for (;;) {
        rc = txn_read(t0, CHAMELEON_IM6_BUDGET_MS, CHAMELEON_CMD_STATUS, b, 1);
        if (rc != RC_OK) return abort_cycle(s, rc);
        s->module_status = b[0];
        s->status_read = 1;
        if ((b[0] & CHAMELEON_IM6_STATUS_FRESH) == 0U) {
            cleared = 1;
        } else if (cleared) {
            break;
        }
        sleep_until(t0, CHAMELEON_IM6_BUDGET_MS, CHAMELEON_IM6_POLL_MS);
    }

    sleep_until(t0, CHAMELEON_IM6_BUDGET_MS, CHAMELEON_IM6_SETTLE_MS);

    rc = txn_read(t0, CHAMELEON_IM6_BUDGET_MS, CHAMELEON_CMD_TEMP, b, 2);
    if (rc != RC_OK) return abort_cycle(s, rc);
    s->soil_temp_c_x100 = le16(b);

    for (i = 0; i < 3; i++) {
        rc = txn_read(t0, CHAMELEON_IM6_BUDGET_MS, (uint8_t)(CHAMELEON_CMD_RES_CAL1 + i), b, 4);
        if (rc != RC_OK) return abort_cycle(s, rc);
        *comp[i] = le32(b);
    }
    for (i = 0; i < 3; i++) {
        rc = txn_read(t0, CHAMELEON_IM6_BUDGET_MS, (uint8_t)(CHAMELEON_CMD_RES_RAW1 + i), b, 4);
        if (rc != RC_OK) return abort_cycle(s, rc);
        *raw[i] = le32(b);
    }
    rc = txn_read(t0, CHAMELEON_IM6_BUDGET_MS, CHAMELEON_CMD_ID, s->array_id, 8);
    if (rc != RC_OK) return abort_cycle(s, rc);

    /* Reference last. It is diagnostic: only a clean NACK leaves the data
     * intact with ref_read false. A bus timeout or busy (I2C1 re-initialised)
     * is I2C_MISSING and an exhausted budget is TIMEOUT; both drop the sample. */
    rc = txn_read(t0, CHAMELEON_IM6_BUDGET_MS, CHAMELEON_CMD_REF, b, 4);
    if (rc == RC_OK) {
        s->ref_ohm = le32(b);
        s->ref_read = 1;
    } else if (rc != RC_FAIL) {
        return abort_cycle(s, rc);
    }

    /* A transaction that ran long, or the last sleep, may have crossed the
     * deadline: no sample is accepted after 3000 ms. */
    if (chameleon_board_elapsed_ms(t0) > CHAMELEON_IM6_BUDGET_MS) return abort_cycle(s, RC_NOBUDGET);

    if ((s->module_status & CHAMELEON_IM6_STATUS_PROBE_OK) == 0U) {
        /* Temperature and ROM are invalid; no array ID, so no SWT. */
        s->status_flags |= CHAMELEON_FLAG_TEMP_FAULT | CHAMELEON_FLAG_ID_FAULT;
        memset(s->array_id, 0, sizeof(s->array_id));
    }
    if (s->soil_temp_c_x100 == CHAMELEON_TEMP_SENTINEL_X100) {
        s->status_flags |= CHAMELEON_FLAG_TEMP_FAULT;
    }
    {
        int all_ff = 1;
        for (i = 0; i < 8; i++) if (s->array_id[i] != 0xFFU) { all_ff = 0; break; }
        if (all_ff) s->status_flags |= CHAMELEON_FLAG_ID_FAULT;
    }
    if (s->r1_ohm_comp >= CHAMELEON_IM6_OPEN_OHMS || s->r1_ohm_raw >= CHAMELEON_IM6_OPEN_OHMS)
        s->status_flags |= CHAMELEON_FLAG_CH1_OPEN;
    if (s->r2_ohm_comp >= CHAMELEON_IM6_OPEN_OHMS || s->r2_ohm_raw >= CHAMELEON_IM6_OPEN_OHMS)
        s->status_flags |= CHAMELEON_FLAG_CH2_OPEN;
    if (s->r3_ohm_comp >= CHAMELEON_IM6_OPEN_OHMS || s->r3_ohm_raw >= CHAMELEON_IM6_OPEN_OHMS)
        s->status_flags |= CHAMELEON_FLAG_CH3_OPEN;

    s->battery_mv = chameleon_board_battery_mv();
    return 1;
}


#ifdef CHAMELEON_IM6_DIAG
/* Bench-only capture. The diagnostic image never runs the ordinary acquire,
 * never joins and never sends an uplink: main() hands control to
 * via_chameleon_im6_diag_main() before the LoRa stack starts. Every
 * transaction is scoped and bounded like the acquire's, against the larger
 * CHAMELEON_IM6_DIAG_LIMIT_MS; any bus fault ends the whole cycle. */

#define DIAG_LIMIT CHAMELEON_IM6_DIAG_LIMIT_MS

/* Transcript. UART output at 9600 baud takes tens of milliseconds a line, so
 * nothing is printed while a capture runs: lines are recorded with the numbers
 * the caller took at I2C completion and printed after the capture ends, with
 * the watchdog refreshed per line. The buffer is bounded (16 B a record,
 * 2 KiB); a line that does not fit is counted and reported as "ovf". The
 * longest cycle is about 85 lines. */
#define DIAG_TX_RECORDS 128U

typedef struct { const char *tag; uint32_t a, b, c; } diag_rec_t;
static diag_rec_t s_tx[DIAG_TX_RECORDS];
static uint32_t s_tx_n, s_tx_drop;

static void diag_line(const char *tag, uint32_t a, uint32_t b, uint32_t c) {
    if (s_tx_n < DIAG_TX_RECORDS) {
        diag_rec_t *r = &s_tx[s_tx_n++];
        r->tag = tag; r->a = a; r->b = b; r->c = c;
    } else {
        s_tx_drop++;
    }
}

/* One print attempt per line, bounded: a stalled UART drops the line after
 * DIAG_PRINT_MS. */
static void diag_print(const char *tag, uint32_t a, uint32_t b, uint32_t c) {
    uint32_t ts = chameleon_board_millis();
    chameleon_board_diag_wdg();
    while (chameleon_board_diag_try(tag, a, b, c) != 0) {
        if (chameleon_board_elapsed_ms(ts) >= CHAMELEON_IM6_DIAG_PRINT_MS) return;
    }
}

/* Print the transcript. Called only between captures. */
static void diag_flush(void) {
    uint32_t i;
    for (i = 0; i < s_tx_n; i++) diag_print(s_tx[i].tag, s_tx[i].a, s_tx[i].b, s_tx[i].c);
    if (s_tx_drop != 0U) diag_print("ovf", s_tx_drop, 0, 0);
    s_tx_n = 0; s_tx_drop = 0;
}

static rc_t diag_status(uint32_t t0, uint8_t *st) {
    rc_t rc = txn_read(t0, DIAG_LIMIT, CHAMELEON_CMD_STATUS, st, 1);
    diag_line("st", chameleon_board_elapsed_ms(t0), rc == RC_OK ? st[0] : 0xFFFFU, (uint32_t)rc);
    return rc;
}

/* 0x01, 0x11-0x13, 0x21-0x23, 0x24, 0x30, 0x42. Returns 0 on a fault. */
static int diag_dump(uint32_t t0, uint32_t round) {
    static const uint8_t regs[] = {
        CHAMELEON_CMD_TEMP,
        CHAMELEON_CMD_RES_CAL1, CHAMELEON_CMD_RES_CAL2, CHAMELEON_CMD_RES_CAL3,
        CHAMELEON_CMD_RES_RAW1, CHAMELEON_CMD_RES_RAW2, CHAMELEON_CMD_RES_RAW3,
        CHAMELEON_CMD_REF, CHAMELEON_CMD_ID, CHAMELEON_CMD_WAKE
    };
    uint8_t b[8];
    size_t i;
    for (i = 0; i < sizeof(regs); i++) {
        uint8_t r = regs[i];
        size_t len = (r == CHAMELEON_CMD_TEMP || r == CHAMELEON_CMD_WAKE) ? 2U
                   : (r == CHAMELEON_CMD_ID) ? 8U : 4U;
        rc_t rc;
        memset(b, 0, sizeof(b));
        rc = txn_read(t0, DIAG_LIMIT, r, b, len);
        if (rc != RC_OK) {
            diag_line("reg", (round << 8) | r, 0, (uint32_t)rc);
            /* A clean NACK of the reference is an answer; anything else ends the cycle. */
            if (r == CHAMELEON_CMD_REF && rc == RC_FAIL) continue;
            return 0;
        }
        if (len == 8U) {
            diag_line("id", round, le32(b), le32(b + 4));
        } else if (len == 4U) {
            diag_line("reg", (round << 8) | r, le32(b), 0);
        } else {
            /* 0x01 is signed, 0x42 is not. */
            diag_line("reg", (round << 8) | r,
                      r == CHAMELEON_CMD_TEMP ? (uint32_t)(int32_t)le16(b)
                                              : (uint32_t)(uint16_t)le16(b), 0);
        }
    }
    return 1;
}

/* Status only, before any trigger. */
static void diag_boot_run(void) {
    uint32_t t0 = chameleon_board_millis();
    uint8_t b[1] = {0};
    int k;
    for (k = 0; k < 3; k++) {
        if (diag_status(t0, b) != RC_OK) return;
        sleep_until(t0, DIAG_LIMIT, CHAMELEON_IM6_POLL_MS);
    }
}

static void diag_cycle_run(void) {
    static const uint8_t cmd_trigger = CHAMELEON_CMD_TRIGGER;
    uint32_t t0 = chameleon_board_millis();
    uint8_t b[1] = {0};
    uint8_t cleared = 0, transition = 0, dumped1 = 0;
    uint32_t t_cap = 0;
    rc_t rc = txn_write(t0, DIAG_LIMIT, &cmd_trigger, 1);
    diag_line("trig", chameleon_board_elapsed_ms(t0), 0, (uint32_t)rc);
    if (rc != RC_OK) return;
    while (chameleon_board_elapsed_ms(t0) < CHAMELEON_IM6_BUDGET_MS) {
        /* The second dump goes first when due: no status read ahead of it. */
        if (transition && !dumped1 && chameleon_board_elapsed_ms(t0) >= t_cap + CHAMELEON_IM6_DIAG_GAP_MS) {
            if (!diag_dump(t0, 1)) return;
            dumped1 = 1;
        }
        if (diag_status(t0, b) != RC_OK) return;
        if ((b[0] & CHAMELEON_IM6_STATUS_FRESH) == 0U) {
            cleared = 1;
        } else if (cleared && !transition) {
            transition = 1;
            t_cap = chameleon_board_elapsed_ms(t0);
            diag_line("cap", t_cap, 0, 0);
            if (!diag_dump(t0, 0)) return;
        }
        if (transition && !dumped1 && chameleon_board_elapsed_ms(t0) >= t_cap + CHAMELEON_IM6_DIAG_GAP_MS) {
            if (!diag_dump(t0, 1)) return;
            dumped1 = 1;
        }
        {
            /* Wake at the second dump's moment, not at the next poll after it. */
            uint32_t step = CHAMELEON_IM6_POLL_MS;
            if (transition && !dumped1) {
                uint32_t e = chameleon_board_elapsed_ms(t0);
                uint32_t due = t_cap + CHAMELEON_IM6_DIAG_GAP_MS;
                if (e < due && due - e < step) step = due - e;
            }
            sleep_until(t0, DIAG_LIMIT, step);
        }
    }
    if (!transition) {
        diag_line("notrans", chameleon_board_elapsed_ms(t0), cleared, 0);
        if (!diag_dump(t0, 0)) return;
    } else if (!dumped1) {
        uint32_t e = chameleon_board_elapsed_ms(t0);
        if (e < t_cap + CHAMELEON_IM6_DIAG_GAP_MS) sleep_until(t0, DIAG_LIMIT, t_cap + CHAMELEON_IM6_DIAG_GAP_MS - e);
        if (!diag_dump(t0, 1)) return;
    }
    diag_line("done", chameleon_board_elapsed_ms(t0), 0, 0);
}

void via_chameleon_im6_diag_boot(void) {
    diag_boot_run();
    diag_flush();
}

void via_chameleon_im6_diag_cycle(void) {
    diag_cycle_run();
    diag_flush();
}

/* Wait out the rest of a period in one-second slices, refreshing the watchdog. */
static void diag_wait(uint32_t start, uint32_t period_ms) {
    uint32_t e;
    while ((e = chameleon_board_elapsed_ms(start)) < period_ms) {
        uint32_t d = period_ms - e;
        chameleon_board_diag_wdg();
        chameleon_board_delay_ms(d > 1000U ? 1000U : d);
    }
}

/* Boot status, then one capture cycle per period. cycles == 0 runs forever. */
void via_chameleon_im6_diag_run(unsigned cycles) {
    unsigned n = 0;
    via_chameleon_im6_diag_boot();
    for (;;) {
        uint32_t t = chameleon_board_millis();
        chameleon_board_diag_wdg();
        via_chameleon_im6_diag_cycle();
        diag_wait(t, CHAMELEON_IM6_DIAG_PERIOD_MS);
        n++;
        if (cycles != 0U && n >= cycles) return;
    }
}

void via_chameleon_im6_diag_main(void) {
    if (!chameleon_board_diag_i2c_open()) { diag_line("i2c_open_failed", 0, 0, 0); diag_flush(); }
    via_chameleon_im6_diag_run(0U);
}
#endif /* CHAMELEON_IM6_DIAG */
