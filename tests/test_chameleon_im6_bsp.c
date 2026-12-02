/* IM6 driver against the real BSP I2C wrappers (chameleon_im6_i2c.c) and a
 * stub of the bundled HAL. The stub reproduces what stm32l0xx_hal_i2c.c does
 * on a NACK, found by reading it and by a register simulation:
 *  - Master_Transmit: a NACKed data byte whose STOPF is already set returns
 *    HAL_OK with NACKF still set (I2C_WaitOnSTOPFlagUntilTimeout skips its
 *    NACK check).
 *  - Mem_Read: a NACKed read address after the repeated start returns
 *    HAL_TIMEOUT after the full timeout, NACKF and STOPF set (the RXNE wait
 *    ignores NACKF).
 * The board clock, delay, scope and re-init hooks are small host versions. */
#include "via_chameleon_im6.h"
#include "stm32l0xx_hal.h"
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

/* ---- peripheral and HAL stub ---- */

static I2C_TypeDef g_i2c;
I2C_HandleTypeDef I2cHandle1 = { &g_i2c };

typedef enum {
    B_OK,
    B_NACK_DATA_HAL_OK,   /* Master_Transmit: HAL_OK with NACKF|STOPF left set */
    B_NACK_ADDR_TIMEOUT,  /* Mem_Read: HAL_TIMEOUT after the timeout, NACKF|STOPF set */
    B_TIMEOUT,            /* HAL_TIMEOUT, no NACK flag */
    B_BUSY,               /* HAL_BUSY */
    B_ERROR_AF,           /* HAL_ERROR, flags already cleared by the HAL */
    B_TIMEOUT_NACK_BUSY,  /* HAL_TIMEOUT, NACKF set, STOPF not set, bus still BUSY */
    B_TIMEOUT_NACK_STOP_BUSY, /* HAL_TIMEOUT, NACKF|STOPF set but the bus is still BUSY */
    B_TIMEOUT_NACK_NO_STOP, /* HAL_TIMEOUT, NACKF set, STOPF not set, bus idle */
    B_TIMEOUT_STOP_ONLY   /* HAL_TIMEOUT, STOPF set, no NACKF */
} behaviour_t;

static uint64_t g_sim;
static behaviour_t g_write_beh, g_read_beh[256];
static int g_ready;
static uint32_t g_ready_delay, g_trigger_at;
static int g_triggered;
static size_t g_status_reads, g_reinits, g_scope_enters, g_scope_exits, g_open_calls;
static uint32_t g_last_icr;

/* The register simulation applies ICR writes (write-1-to-clear) at the next
 * access, as the peripheral does. */
static uint32_t isr_now(void) {
    if (g_i2c.ICR) {
        g_last_icr = g_i2c.ICR;
        g_i2c.ISR &= ~g_i2c.ICR;
        g_i2c.ICR = 0;
    }
    return g_i2c.ISR;
}

static void reset(void) {
    memset(&g_i2c, 0, sizeof(g_i2c));
    g_sim = 0; g_ready = 1; g_ready_delay = 800; g_triggered = 0; g_trigger_at = 0;
    g_write_beh = B_OK;
    memset(g_read_beh, 0, sizeof(g_read_beh));
    g_status_reads = g_reinits = g_scope_enters = g_scope_exits = g_open_calls = 0;
    g_last_icr = 0;
}

HAL_StatusTypeDef HAL_I2C_Master_Transmit(I2C_HandleTypeDef *h, uint16_t addr, uint8_t *d, uint16_t n, uint32_t to) {
    (void)h; (void)addr; (void)n;
    (void)isr_now();
    switch (g_write_beh) {
    case B_NACK_DATA_HAL_OK:
        g_sim += 3; g_i2c.ISR |= I2C_ISR_NACKF | I2C_ISR_STOPF; return HAL_OK;
    case B_TIMEOUT: g_sim += to + 25; return HAL_TIMEOUT;
    case B_TIMEOUT_NACK_BUSY:
        g_sim += to; g_i2c.ISR |= I2C_ISR_NACKF | I2C_ISR_BUSY; return HAL_TIMEOUT;
    case B_BUSY: return HAL_BUSY;
    case B_ERROR_AF: g_sim += 3; return HAL_ERROR;
    default: break;
    }
    g_sim += 3;
    if (d[0] == CHAMELEON_CMD_TRIGGER) { g_triggered = 1; g_trigger_at = (uint32_t)g_sim; }
    return HAL_OK;
}

HAL_StatusTypeDef HAL_I2C_IsDeviceReady(I2C_HandleTypeDef *h, uint16_t addr, uint32_t trials, uint32_t to) {
    (void)h; (void)addr; (void)trials; (void)to;
    (void)isr_now();
    g_sim += 3;
    return HAL_OK;
}

static int completed(void) { return g_triggered && g_sim >= g_trigger_at + g_ready_delay; }

HAL_StatusTypeDef HAL_I2C_Mem_Read(I2C_HandleTypeDef *h, uint16_t addr, uint16_t reg, uint16_t sz,
                                   uint8_t *p, uint16_t n, uint32_t to) {
    (void)h; (void)addr; (void)sz;
    (void)isr_now();
    switch (g_read_beh[reg & 0xFF]) {
    case B_NACK_ADDR_TIMEOUT:
        g_sim += to; g_i2c.ISR |= I2C_ISR_NACKF | I2C_ISR_STOPF; return HAL_TIMEOUT;
    case B_TIMEOUT: g_sim += to + 25; return HAL_TIMEOUT;
    case B_TIMEOUT_NACK_BUSY:
        g_sim += to; g_i2c.ISR |= I2C_ISR_NACKF | I2C_ISR_BUSY; return HAL_TIMEOUT;
    case B_TIMEOUT_NACK_STOP_BUSY:
        g_sim += to; g_i2c.ISR |= I2C_ISR_NACKF | I2C_ISR_STOPF | I2C_ISR_BUSY; return HAL_TIMEOUT;
    case B_TIMEOUT_NACK_NO_STOP:
        g_sim += to; g_i2c.ISR |= I2C_ISR_NACKF; return HAL_TIMEOUT;
    case B_TIMEOUT_STOP_ONLY:
        g_sim += to; g_i2c.ISR |= I2C_ISR_STOPF; return HAL_TIMEOUT;
    case B_BUSY: return HAL_BUSY;
    case B_ERROR_AF: g_sim += 3; return HAL_ERROR;
    default: break;
    }
    g_sim += 3;
    memset(p, 0, n);
    switch (reg) {
    case CHAMELEON_CMD_STATUS:
        g_status_reads++;
        p[0] = (g_triggered && !completed()) ? 0x06 : 0x07;
        break;
    case CHAMELEON_CMD_TEMP: p[0] = 0xC3; p[1] = 0x07; break;           /* 1987 */
    case CHAMELEON_CMD_RES_CAL1: p[0] = 0x4C; p[1] = 0x04; break;       /* 1100 */
    case CHAMELEON_CMD_RES_CAL2: p[0] = 0x10; p[1] = 0x27; break;       /* 10000 */
    case CHAMELEON_CMD_RES_CAL3: p[0] = 0x50; p[1] = 0x8B; p[2] = 0x01; break;
    case CHAMELEON_CMD_RES_RAW1: p[0] = 0xB0; p[1] = 0x04; break;
    case CHAMELEON_CMD_RES_RAW2: p[0] = 0xF8; p[1] = 0x27; break;
    case CHAMELEON_CMD_RES_RAW3: p[0] = 0x38; p[1] = 0x8F; p[2] = 0x01; break;
    case CHAMELEON_CMD_REF: p[0] = 0x10; p[1] = 0x27; break;
    case CHAMELEON_CMD_ID: p[0] = 0x28; p[1] = 0x6D; p[2] = 0x6A; p[3] = 0xDB; p[4] = 0x0F; p[7] = 0xF1; break;
    default: break;
    }
    return HAL_OK;
}

/* ---- board hooks the driver needs besides the I2C pair ---- */

#define RTC_MOD 4194304000ULL
uint32_t chameleon_board_millis(void) { return (uint32_t)(g_sim % RTC_MOD); }
uint32_t chameleon_board_elapsed_ms(uint32_t start) {
    return (uint32_t)(((g_sim % RTC_MOD) + RTC_MOD - start) % RTC_MOD);
}
void chameleon_board_delay_ms(uint32_t ms) { g_sim += ms; }
uint16_t chameleon_board_battery_mv(void) { return 3300; }
void chameleon_board_i2c_reinit(void) { g_reinits++; (void)isr_now(); }
void chameleon_board_tick_scope(int active) { if (active) g_scope_enters++; else g_scope_exits++; }
int chameleon_board_i2c_is_ready(void) { g_open_calls++; return g_ready; }

/* ---- tests ---- */

static void test_bsp_healthy(void) {
    chameleon_im6_sample_t s;
    reset();
    ASSERT_EQ(via_chameleon_im6_acquire(&s), 1, "healthy through the BSP wrappers");
    ASSERT_EQ(s.status_flags, 0, "no flags");
    ASSERT_EQ(s.module_status, 0x07, "status");
    ASSERT_EQ(s.r2_ohm_comp, 10000, "values");
    ASSERT_EQ(s.ref_read, 1, "ref read");
    ASSERT_EQ(g_reinits, 0, "no re-init");
    ASSERT_EQ(g_scope_enters, g_scope_exits, "scopes balanced");
    ASSERT_EQ(isr_now() & (I2C_ISR_NACKF | I2C_ISR_STOPF), 0, "no flag left behind");
}

/* Finding 1: the HAL returns HAL_OK for a NACKed trigger byte. The cycle must
 * end with I2C_MISSING and not read status at all. */
static void test_bsp_trigger_byte_nack_is_nack(void) {
    chameleon_im6_sample_t s;
    reset();
    g_write_beh = B_NACK_DATA_HAL_OK;
    ASSERT_EQ(via_chameleon_im6_acquire(&s), 0, "NACKed trigger: not usable");
    ASSERT_TRUE(s.status_flags & CHAMELEON_FLAG_I2C_MISSING, "I2C_MISSING");
    ASSERT_EQ(g_status_reads, 0, "zero status reads after a trigger-byte NACK");
    (void)isr_now();
    ASSERT_TRUE((g_last_icr & (I2C_ICR_NACKCF | I2C_ICR_STOPCF)) == (I2C_ICR_NACKCF | I2C_ICR_STOPCF), "NACKF and STOPF cleared");
    ASSERT_EQ(isr_now() & (I2C_ISR_NACKF | I2C_ISR_STOPF), 0, "no flag left for the next transaction");
    ASSERT_EQ(g_reinits, 0, "a clean NACK does not re-init");
    ASSERT_TRUE(g_sim < 100, "returns at once");
    /* the next cycle is not poisoned by a stale flag */
    g_write_beh = B_OK;
    ASSERT_EQ(via_chameleon_im6_acquire(&s), 1, "next cycle healthy");
}

/* Finding 2: a repeated-start NACK on 0x24 comes back from the HAL as a
 * timeout. It is a clean NACK: sample kept, ref_read 0, no re-init. */
static void test_bsp_ref_repeated_start_nack_keeps_sample(void) {
    chameleon_im6_sample_t s;
    reset();
    g_read_beh[CHAMELEON_CMD_REF] = B_NACK_ADDR_TIMEOUT;
    ASSERT_EQ(via_chameleon_im6_acquire(&s), 1, "usable");
    ASSERT_EQ(s.ref_read, 0, "ref not read");
    ASSERT_EQ(s.status_flags, 0, "no flags");
    ASSERT_EQ(s.r2_ohm_comp, 10000, "data kept");
    ASSERT_EQ(g_reinits, 0, "NACK is not a bus fault: no re-init");
    ASSERT_EQ(isr_now() & (I2C_ISR_NACKF | I2C_ISR_STOPF), 0, "flags cleared");
    ASSERT_TRUE(g_sim <= 3000, "in budget");
}

static void test_bsp_ref_real_timeout_is_i2c_missing(void) {
    chameleon_im6_sample_t s;
    reset();
    g_read_beh[CHAMELEON_CMD_REF] = B_TIMEOUT;
    ASSERT_EQ(via_chameleon_im6_acquire(&s), 0, "not usable");
    ASSERT_TRUE(s.status_flags & CHAMELEON_FLAG_I2C_MISSING, "I2C_MISSING");
    ASSERT_EQ(g_reinits, 1, "I2C re-init");
    ASSERT_EQ(s.r2_ohm_comp, 0, "data dropped");
}

/* Review round 2, finding 1: HAL_TIMEOUT with NACKF but no completed STOP, or a
 * bus still BUSY, is a bus fault: I2C_MISSING and an I2C1 re-init, never a
 * usable sample. Only NACKF|STOPF with an idle bus is a clean NACK. */
static void test_bsp_ref_mixed_timeout_status_is_fault(void) {
    chameleon_im6_sample_t s;
    behaviour_t cases[4] = { B_TIMEOUT_NACK_BUSY, B_TIMEOUT_NACK_STOP_BUSY, B_TIMEOUT_NACK_NO_STOP, B_TIMEOUT_STOP_ONLY };
    int i;
    for (i = 0; i < 4; i++) {
        reset();
        g_read_beh[CHAMELEON_CMD_REF] = cases[i];
        ASSERT_EQ(via_chameleon_im6_acquire(&s), 0, "mixed-status timeout: sample not usable");
        ASSERT_TRUE(s.status_flags & CHAMELEON_FLAG_I2C_MISSING, "mixed-status timeout: I2C_MISSING");
        ASSERT_EQ(g_reinits, 1, "mixed-status timeout: I2C re-init");
        ASSERT_EQ(s.r2_ohm_comp, 0, "mixed-status timeout: data dropped");
    }
    /* trigger write: NACKF + BUSY, no STOPF, as a timeout */
    reset();
    g_write_beh = B_TIMEOUT_NACK_BUSY;
    ASSERT_EQ(via_chameleon_im6_acquire(&s), 0, "write mixed-status timeout: not usable");
    ASSERT_EQ(g_reinits, 1, "write mixed-status timeout: re-init");
    ASSERT_EQ(g_status_reads, 0, "write mixed-status timeout: no status read");
}

static void test_bsp_ref_busy_is_i2c_missing(void) {
    chameleon_im6_sample_t s;
    reset();
    g_read_beh[CHAMELEON_CMD_REF] = B_BUSY;
    ASSERT_EQ(via_chameleon_im6_acquire(&s), 0, "not usable");
    ASSERT_TRUE(s.status_flags & CHAMELEON_FLAG_I2C_MISSING, "I2C_MISSING");
    ASSERT_EQ(g_reinits, 1, "I2C re-init");
}

static void test_bsp_status_busy_and_timeout_reinit(void) {
    chameleon_im6_sample_t s;
    reset();
    g_read_beh[CHAMELEON_CMD_STATUS] = B_BUSY;
    ASSERT_EQ(via_chameleon_im6_acquire(&s), 0, "busy status: not usable");
    ASSERT_TRUE(s.status_flags & CHAMELEON_FLAG_I2C_MISSING, "busy: I2C_MISSING");
    ASSERT_EQ(g_reinits, 1, "busy: re-init");
    ASSERT_EQ(s.status_read, 0, "status not read");
    reset();
    g_read_beh[CHAMELEON_CMD_STATUS] = B_TIMEOUT;
    ASSERT_EQ(via_chameleon_im6_acquire(&s), 0, "timeout status: not usable");
    ASSERT_EQ(g_reinits, 1, "timeout: re-init");
    ASSERT_TRUE(g_sim <= 100, "returns within 100 ms");
}

static void test_bsp_status_nack_no_reinit(void) {
    chameleon_im6_sample_t s;
    reset();
    g_read_beh[CHAMELEON_CMD_STATUS] = B_NACK_ADDR_TIMEOUT;
    ASSERT_EQ(via_chameleon_im6_acquire(&s), 0, "NACK on status: not usable");
    ASSERT_TRUE(s.status_flags & CHAMELEON_FLAG_I2C_MISSING, "I2C_MISSING");
    ASSERT_EQ(g_reinits, 0, "NACK: no re-init");
    g_read_beh[CHAMELEON_CMD_STATUS] = B_ERROR_AF;
    ASSERT_EQ(via_chameleon_im6_acquire(&s), 0, "HAL_ERROR on status: not usable");
    ASSERT_EQ(g_reinits, 0, "HAL_ERROR: no re-init");
}

static void test_bsp_not_ready_is_nack(void) {
    chameleon_im6_sample_t s;
    reset();
    g_ready = 0;
    ASSERT_EQ(via_chameleon_im6_acquire(&s), 0, "I2C not initialised");
    ASSERT_TRUE(s.status_flags & CHAMELEON_FLAG_I2C_MISSING, "I2C_MISSING");
    ASSERT_EQ(g_status_reads, 0, "no status read");
    ASSERT_EQ(via_chameleon_im6_probe(), 0, "probe fails");
}

int main(void) {
    test_bsp_healthy();
    test_bsp_trigger_byte_nack_is_nack();
    test_bsp_ref_repeated_start_nack_keeps_sample();
    test_bsp_ref_real_timeout_is_i2c_missing();
    test_bsp_ref_mixed_timeout_status_is_fault();
    test_bsp_ref_busy_is_i2c_missing();
    test_bsp_status_busy_and_timeout_reinit();
    test_bsp_status_nack_no_reinit();
    test_bsp_not_ready_is_nack();
    printf("test_chameleon_im6_bsp OK\n");
    return 0;
}
