#ifndef WM_TEMP_H
#define WM_TEMP_H
#include "wm_core.h"

/* Slot 1 = PB3, slot 2 = PA9, slot 3 = PA10 (stm32l0xx_hw_conf.h). None of the
 * three collide with the WATERMARK pins PA0, PA1, PB12, PB13.
 *
 * This range must stay 1..3: ds18b20.c's DS18B20_ReadBit() dispatches on num
 * with if/else-if 1/2/3 and no final else, so any other slot falls through
 * with its local `dat` byte unset and returns it anyway. That is not a build
 * failure or a runtime error, it is a fabricated temperature that can land
 * inside a plausible range and be accepted as a real reading. */
#ifndef WM_DS18B20_SLOT
#define WM_DS18B20_SLOT 1u
#endif
#if WM_DS18B20_SLOT < 1u || WM_DS18B20_SLOT > 3u
#error "WM_DS18B20_SLOT must be 1, 2 or 3: DS18B20_ReadBit (ds18b20.c) has no branch for other slots and returns an uninitialised byte as a fabricated temperature instead of failing"
#endif

/* Reads the DS18B20 and the MCU die sensor, then applies the precedence rule.
 * Must run with interrupts enabled: the vendor DS18B20 driver blocks on
 * HAL_Delay for about 770 ms per attempt. */
void WM_ReadTemperature(wm_temperature_t *t);
#endif
