#ifndef WM_TEMP_H
#define WM_TEMP_H
#include "wm_core.h"

/* Slot 1 = PB3, slot 2 = PA9, slot 3 = PA10 (stm32l0xx_hw_conf.h). None of the
 * three collide with the WATERMARK pins PA0, PA1, PB12, PB13. */
#ifndef WM_DS18B20_SLOT
#define WM_DS18B20_SLOT 1u
#endif
#if WM_DS18B20_SLOT < 1u || WM_DS18B20_SLOT > 3u
#error "WM_DS18B20_SLOT must be 1, 2 or 3"
#endif

/* Reads the DS18B20 and the MCU die sensor, then applies the precedence rule.
 * Must run with interrupts enabled: the vendor DS18B20 driver blocks on
 * HAL_Delay for about 770 ms per attempt. */
void WM_ReadTemperature(wm_temperature_t *t);
#endif
