#ifndef HAL_STUB_STM32L0XX_HAL_H
#define HAL_STUB_STM32L0XX_HAL_H
/* Just enough of the STM32L0 HAL and CMSIS I2C register map for
 * chameleon_im6_i2c.c to compile on the host. Bit positions match the device
 * header. The test supplies the HAL functions. */
#include <stdint.h>

typedef enum { HAL_OK = 0, HAL_ERROR = 1, HAL_BUSY = 2, HAL_TIMEOUT = 3 } HAL_StatusTypeDef;

typedef struct {
    volatile uint32_t CR2;
    volatile uint32_t ISR;
    volatile uint32_t ICR;
} I2C_TypeDef;

typedef struct {
    I2C_TypeDef *Instance;
} I2C_HandleTypeDef;

#define I2C_ISR_NACKF      (1U << 4)
#define I2C_ISR_STOPF      (1U << 5)
#define I2C_ISR_BUSY       (1U << 15)
#define I2C_ICR_NACKCF     (1U << 4)
#define I2C_ICR_STOPCF     (1U << 5)
#define I2C_CR2_SADD       (0x3FFU)
#define I2C_CR2_RD_WRN     (1U << 10)
#define I2C_CR2_HEAD10R    (1U << 12)
#define I2C_CR2_NBYTES     (0xFFU << 16)
#define I2C_CR2_RELOAD     (1U << 24)
#define I2C_MEMADD_SIZE_8BIT 1U

HAL_StatusTypeDef HAL_I2C_Master_Transmit(I2C_HandleTypeDef *hi2c, uint16_t DevAddress, uint8_t *pData, uint16_t Size, uint32_t Timeout);
HAL_StatusTypeDef HAL_I2C_Mem_Read(I2C_HandleTypeDef *hi2c, uint16_t DevAddress, uint16_t MemAddress, uint16_t MemAddSize, uint8_t *pData, uint16_t Size, uint32_t Timeout);
HAL_StatusTypeDef HAL_I2C_IsDeviceReady(I2C_HandleTypeDef *hi2c, uint16_t DevAddress, uint32_t Trials, uint32_t Timeout);

#endif
