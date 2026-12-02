#ifndef VIA_CHAMELEON_IM6_H
#define VIA_CHAMELEON_IM6_H

/* VIA Chameleon IM6 driver. Built only with -DCHAMELEON_IM6. */
#ifndef CHAMELEON_IM6
#error "via_chameleon_im6.h requires CHAMELEON_IM6"
#endif

#include <stdint.h>
#include <stddef.h>
#include "via_chameleon.h"
#include "chameleon_payload.h"

#define CHAMELEON_CMD_REF               0x24U
#define CHAMELEON_CMD_WAKE              0x42U  /* diagnostic image only */

#define CHAMELEON_IM6_STATUS_FRESH      0x01U
#define CHAMELEON_IM6_STATUS_PROBE_OK   0x02U
#define CHAMELEON_IM6_STATUS_RES_OK     0x04U

#define CHAMELEON_IM6_OPEN_OHMS         9999999U

#define CHAMELEON_IM6_BUDGET_MS         3000U  /* trigger through the last register read */
#define CHAMELEON_IM6_TXN_TIMEOUT_MS    50U    /* per-transaction cap */
#define CHAMELEON_IM6_BUS_BUSY_MS       25U    /* HAL's fixed bus-busy wait, reserved per transaction */
#define CHAMELEON_IM6_MIN_TXN_MS        75U    /* start a transaction only with this much budget left */
#define CHAMELEON_IM6_POLL_MS           50U
#define CHAMELEON_IM6_SETTLE_MS         250U   /* blind settle after readiness, before the registers */

/* Board hooks. The transaction timeout is caller-supplied. HAL_BUSY maps to
 * CHAMELEON_I2C_ERR_TIMEOUT. */
chameleon_i2c_status_t chameleon_board_i2c_write_to(uint8_t addr7, const uint8_t *data,
                                                    size_t len, uint32_t timeout_ms);
chameleon_i2c_status_t chameleon_board_i2c_read_reg_to(uint8_t addr7, uint8_t reg,
                                                       uint8_t *rdata, size_t rlen,
                                                       uint32_t timeout_ms);
void     chameleon_board_i2c_reinit(void);          /* HAL_I2C_DeInit + chameleon_i2c1_init_400khz */
uint32_t chameleon_board_millis(void);              /* TimerGetCurrentTime(), wraps at 4 194 304 000 */
uint32_t chameleon_board_elapsed_ms(uint32_t start);/* TimerGetElapsedTime(), wrap-safe */
void     chameleon_board_tick_scope(int active);    /* transaction-scoped HAL_GetTick override */
/* chameleon_board_delay_ms and chameleon_board_battery_mv come from via_chameleon.h. */

/* Boot probe: one bounded, scoped 0-byte write. Returns 1 if the module ACKs. */
int via_chameleon_im6_probe(void);

/* Trigger, wait for FRESH to clear and set again (Rule A), read the registers,
 * all inside one 3000 ms budget. Returns 1 if the sample is usable, 0 otherwise;
 * status_flags is always set. */
int via_chameleon_im6_acquire(chameleon_im6_sample_t *sample);

#ifdef CHAMELEON_IM6_DIAG
/* Bench only. One line per call: tag, then three numbers. */
void chameleon_board_diag_line(const char *tag, uint32_t a, uint32_t b, uint32_t c);
void via_chameleon_im6_diag_boot(void);   /* status only, before any trigger */
void via_chameleon_im6_diag_cycle(void);  /* trigger, 3 s of 0x41, full register dump, again 500 ms later */
#endif

#endif /* VIA_CHAMELEON_IM6_H */
