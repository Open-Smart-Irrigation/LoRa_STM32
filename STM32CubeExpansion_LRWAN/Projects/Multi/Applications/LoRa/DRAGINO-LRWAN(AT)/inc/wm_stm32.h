#ifndef WM_STM32_H
#define WM_STM32_H
#include "wm_core.h"
#include "stm32l0xx_hal.h"
#ifdef DEBUG
#error "Dragino DEBUG drives PB12/PB13; it cannot coexist with WATERMARK"
#endif
void WM_InitPins(void);
void WM_ReadADC(ADC_HandleTypeDef *hadc, wm_result_t result[WM_SENSOR_COUNT]);
/* Implemented beside Dragino's private ADC handle by the integration patch. */
void HW_WatermarkRead(wm_result_t result[WM_SENSOR_COUNT]);
#endif
