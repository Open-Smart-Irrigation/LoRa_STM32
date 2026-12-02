/* IM6 I2C transactions at the HAL boundary. Built only with -DCHAMELEON_IM6.
 *
 * The bundled HAL (stm32l0xx_hal_i2c.c, not edited) reports some NACKs as
 * success or as a timeout:
 *  - HAL_I2C_Master_Transmit: I2C_WaitOnSTOPFlagUntilTimeout skips its NACK
 *    check when STOPF is already set, so a NACKed data byte returns HAL_OK
 *    with NACKF still set.
 *  - HAL_I2C_Mem_Read: the RXNE wait after the repeated start ignores NACKF,
 *    so a NACKed read address returns HAL_TIMEOUT after the full timeout.
 * This file decides from the peripheral flags, not the return code alone, and
 * clears what the HAL left behind. HAL_BUSY, a timeout with no NACK and a
 * timeout whose NACK did not complete a STOP on an idle bus are a bus fault (CHAMELEON_I2C_ERR_TIMEOUT: the caller re-initialises I2C1). */
#include "stm32l0xx_hal.h"
#include "via_chameleon_im6.h"

extern I2C_HandleTypeDef I2cHandle1;

/* Classify a finished HAL call. hs is the HAL return value. */
static chameleon_i2c_status_t im6_finish(HAL_StatusTypeDef hs)
{
    uint32_t isr;
    int nack;
    if (hs == HAL_BUSY) {
        return CHAMELEON_I2C_ERR_TIMEOUT;     /* nothing started; leave the registers alone */
    }
    isr = I2cHandle1.Instance->ISR;
    nack = (isr & I2C_ISR_NACKF) != 0U;
    if (hs == HAL_TIMEOUT && nack) {
        /* A timeout is a clean NACK only if the NACK completed its STOP and
         * the bus is idle again. The HAL waits for the RXNE flag with
         * I2C_WaitOnFlagUntilTimeout, which neither looks at NACKF nor touches
         * a flag on timeout; after a NACKed read address the peripheral's
         * automatic STOP leaves NACKF and STOPF set and BUSY clear. NACKF
         * without STOPF, or with BUSY still set, is a hung transfer: a bus
         * timeout, so the caller re-initialises I2C1 (which clears the flags). */
        if ((isr & I2C_ISR_STOPF) == 0U || (isr & I2C_ISR_BUSY) != 0U) {
            return CHAMELEON_I2C_ERR_TIMEOUT;
        }
    }
    if (nack) {
        /* Same recovery the HAL does for a NACK it notices itself. */
        I2cHandle1.Instance->ICR = I2C_ICR_NACKCF | I2C_ICR_STOPCF;
        I2cHandle1.Instance->CR2 &= ~(I2C_CR2_SADD | I2C_CR2_HEAD10R | I2C_CR2_NBYTES |
                                      I2C_CR2_RELOAD | I2C_CR2_RD_WRN);
        return CHAMELEON_I2C_ERR_NACK;
    }
    if (hs == HAL_OK)      return CHAMELEON_I2C_OK;
    if (hs == HAL_TIMEOUT) return CHAMELEON_I2C_ERR_TIMEOUT;
    return CHAMELEON_I2C_ERR_NACK;            /* HAL_ERROR: the HAL cleared its own NACK */
}

chameleon_i2c_status_t chameleon_board_i2c_write_to(uint8_t addr7, const uint8_t *data,
                                                    size_t len, uint32_t timeout_ms)
{
    uint16_t addr8 = (uint16_t)((uint16_t)addr7 << 1);
    if (!chameleon_board_i2c_is_ready()) { return CHAMELEON_I2C_ERR_NACK; }
    if (len == 0) {
        return im6_finish(HAL_I2C_IsDeviceReady(&I2cHandle1, addr8, 1, timeout_ms));
    }
    return im6_finish(HAL_I2C_Master_Transmit(&I2cHandle1, addr8, (uint8_t *)data,
                                              (uint16_t)len, timeout_ms));
}

chameleon_i2c_status_t chameleon_board_i2c_read_reg_to(uint8_t addr7, uint8_t reg,
                                                       uint8_t *rdata, size_t rlen,
                                                       uint32_t timeout_ms)
{
    if (!chameleon_board_i2c_is_ready()) { return CHAMELEON_I2C_ERR_NACK; }
    return im6_finish(HAL_I2C_Mem_Read(&I2cHandle1, (uint16_t)((uint16_t)addr7 << 1), reg,
                                       I2C_MEMADD_SIZE_8BIT, rdata, (uint16_t)rlen, timeout_ms));
}
