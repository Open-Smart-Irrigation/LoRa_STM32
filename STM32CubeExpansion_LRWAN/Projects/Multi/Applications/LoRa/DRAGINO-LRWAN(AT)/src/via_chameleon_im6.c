#include "via_chameleon_im6.h"
#include <string.h>

/* IM6 acquisition. Every board I2C call goes through txn_write/txn_read, which
 * open a tick scope around the call, cap its timeout by the remaining budget
 * and re-initialise I2C1 on a bus timeout. Time is read from the RTC-backed
 * board clock only; HAL_GetTick is frozen on this target. */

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

static uint32_t remaining_ms(uint32_t t0) {
    uint32_t e = chameleon_board_elapsed_ms(t0);
    return e >= CHAMELEON_IM6_BUDGET_MS ? 0U : CHAMELEON_IM6_BUDGET_MS - e;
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

static rc_t txn_write(uint32_t t0, const uint8_t *data, size_t len) {
    uint32_t rem = remaining_ms(t0);
    chameleon_i2c_status_t st;
    if (rem < CHAMELEON_IM6_MIN_TXN_MS) return RC_NOBUDGET;
    chameleon_board_tick_scope(1);
    st = chameleon_board_i2c_write_to(CHAMELEON_I2C_ADDR_7BIT, data, len, txn_timeout_ms(rem));
    chameleon_board_tick_scope(0);
    return classify(st);
}

static rc_t txn_read(uint32_t t0, uint8_t reg, uint8_t *buf, size_t len) {
    uint32_t rem = remaining_ms(t0);
    chameleon_i2c_status_t st;
    if (rem < CHAMELEON_IM6_MIN_TXN_MS) return RC_NOBUDGET;
    chameleon_board_tick_scope(1);
    st = chameleon_board_i2c_read_reg_to(CHAMELEON_I2C_ADDR_7BIT, reg, buf, len, txn_timeout_ms(rem));
    chameleon_board_tick_scope(0);
    return classify(st);
}

/* Sleeps never run past the budget. */
static void sleep_bounded(uint32_t t0, uint32_t ms) {
    uint32_t rem = remaining_ms(t0);
    if (ms > rem) ms = rem;
    if (ms) chameleon_board_delay_ms(ms);
}

int via_chameleon_im6_probe(void) {
    uint32_t t0 = chameleon_board_millis();
    return txn_write(t0, 0, 0) == RC_OK ? 1 : 0;
}

/* Abort: no measurement from this cycle is kept. */
static int abort_cycle(chameleon_im6_sample_t *s, rc_t rc) {
    s->status_flags |= (rc == RC_NOBUDGET) ? CHAMELEON_FLAG_TIMEOUT : CHAMELEON_FLAG_I2C_MISSING;
    s->soil_temp_c_x100 = 0;
    s->r1_ohm_comp = s->r2_ohm_comp = s->r3_ohm_comp = 0;
    s->r1_ohm_raw = s->r2_ohm_raw = s->r3_ohm_raw = 0;
    memset(s->array_id, 0, sizeof(s->array_id));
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
        /* V3_HEALTHY_R2_OPEN with R2 connected. */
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

    rc = txn_write(t0, &cmd_trigger, 1);
    if (rc != RC_OK) return abort_cycle(s, rc);

    /* Rule A: accept only after FRESH was seen clear and then set again. */
    for (;;) {
        rc = txn_read(t0, CHAMELEON_CMD_STATUS, b, 1);
        if (rc != RC_OK) return abort_cycle(s, rc);
        s->module_status = b[0];
        s->status_read = 1;
        if ((b[0] & CHAMELEON_IM6_STATUS_FRESH) == 0U) {
            cleared = 1;
        } else if (cleared) {
            break;
        }
        sleep_bounded(t0, CHAMELEON_IM6_POLL_MS);
    }

    sleep_bounded(t0, CHAMELEON_IM6_SETTLE_MS);

    rc = txn_read(t0, CHAMELEON_CMD_TEMP, b, 2);
    if (rc != RC_OK) return abort_cycle(s, rc);
    s->soil_temp_c_x100 = le16(b);

    for (i = 0; i < 3; i++) {
        rc = txn_read(t0, (uint8_t)(CHAMELEON_CMD_RES_CAL1 + i), b, 4);
        if (rc != RC_OK) return abort_cycle(s, rc);
        *comp[i] = le32(b);
    }
    for (i = 0; i < 3; i++) {
        rc = txn_read(t0, (uint8_t)(CHAMELEON_CMD_RES_RAW1 + i), b, 4);
        if (rc != RC_OK) return abort_cycle(s, rc);
        *raw[i] = le32(b);
    }
    rc = txn_read(t0, CHAMELEON_CMD_ID, s->array_id, 8);
    if (rc != RC_OK) return abort_cycle(s, rc);

    /* Reference last. It is diagnostic: a failure or an exhausted budget leaves
     * the data intact and only ref_read false. */
    rc = txn_read(t0, CHAMELEON_CMD_REF, b, 4);
    if (rc == RC_OK) {
        s->ref_ohm = le32(b);
        s->ref_read = 1;
    }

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
/* Bench-only dump. Same scoped, bounded transactions; every print lives here. */

static void diag_status_line(uint32_t t0, rc_t rc, const uint8_t *b) {
    chameleon_board_diag_line("st", chameleon_board_elapsed_ms(t0), rc == RC_OK ? b[0] : 0xFFFFU, (uint32_t)rc);
}

static void diag_dump_regs(uint32_t t0, uint32_t round) {
    static const uint8_t regs[] = {
        CHAMELEON_CMD_STATUS, CHAMELEON_CMD_TEMP,
        CHAMELEON_CMD_RES_CAL1, CHAMELEON_CMD_RES_CAL2, CHAMELEON_CMD_RES_CAL3,
        CHAMELEON_CMD_RES_RAW1, CHAMELEON_CMD_RES_RAW2, CHAMELEON_CMD_RES_RAW3,
        CHAMELEON_CMD_REF, CHAMELEON_CMD_ID, CHAMELEON_CMD_WAKE
    };
    uint8_t b[8];
    size_t i;
    for (i = 0; i < sizeof(regs); i++) {
        uint8_t r = regs[i];
        size_t len = (r == CHAMELEON_CMD_STATUS) ? 1U : (r == CHAMELEON_CMD_TEMP || r == CHAMELEON_CMD_WAKE) ? 2U
                   : (r == CHAMELEON_CMD_ID) ? 8U : 4U;
        rc_t rc;
        memset(b, 0, sizeof(b));
        rc = txn_read(t0, r, b, len);
        if (rc != RC_OK) {
            chameleon_board_diag_line("reg", (round << 8) | r, 0, (uint32_t)rc);
            return; /* a bus fault ends the dump */
        }
        if (len == 8U) {
            chameleon_board_diag_line("id", round, le32(b), le32(b + 4));
        } else if (len == 4U) {
            chameleon_board_diag_line("reg", (round << 8) | r, le32(b), 0);
        } else if (len == 2U) {
            chameleon_board_diag_line("reg", (round << 8) | r, (uint32_t)(uint16_t)le16(b), 0);
        } else {
            chameleon_board_diag_line("reg", (round << 8) | r, b[0], 0);
        }
    }
}

void via_chameleon_im6_diag_boot(void) {
    uint32_t t0 = chameleon_board_millis();
    uint8_t b[1] = {0};
    int k;
    for (k = 0; k < 3; k++) {
        rc_t rc = txn_read(t0, CHAMELEON_CMD_STATUS, b, 1);
        diag_status_line(t0, rc, b);
        if (rc != RC_OK) return;
        sleep_bounded(t0, CHAMELEON_IM6_POLL_MS);
    }
}

void via_chameleon_im6_diag_cycle(void) {
    static const uint8_t cmd_trigger = CHAMELEON_CMD_TRIGGER;
    uint32_t t0 = chameleon_board_millis();
    uint8_t b[1] = {0};
    rc_t rc = txn_write(t0, &cmd_trigger, 1);
    chameleon_board_diag_line("trig", chameleon_board_elapsed_ms(t0), 0, (uint32_t)rc);
    if (rc != RC_OK) return;
    /* Every status read for the whole window, not stopping at FRESH. */
    while (remaining_ms(t0) >= CHAMELEON_IM6_MIN_TXN_MS) {
        rc = txn_read(t0, CHAMELEON_CMD_STATUS, b, 1);
        diag_status_line(t0, rc, b);
        if (rc != RC_OK) return;
        sleep_bounded(t0, CHAMELEON_IM6_POLL_MS);
    }
    {
        uint32_t t1 = chameleon_board_millis();
        diag_dump_regs(t1, 0);
        sleep_bounded(t1, 500U);
        diag_dump_regs(t1, 1);
    }
}
#endif /* CHAMELEON_IM6_DIAG */
