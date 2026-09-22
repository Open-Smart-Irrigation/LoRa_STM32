#include "wm_temp.h"
#include "hw.h"
#include "ds18b20.h"
#include "stm32l0xx_ll_adc.h"

/* Die temperature is the board inside an above-ground enclosure. It is never
 * soil temperature. It is transmitted so the internal pull-up and pull-down
 * drift, which is what the divider calibration actually depends on, can be
 * characterised against die temperature and supply on the bench. */
static int32_t read_die_centi_c(void)
{
    uint16_t vrefint = HW_AdcReadChannel(ADC_CHANNEL_VREFINT);
    uint16_t ts = HW_AdcReadChannel(ADC_CHANNEL_TEMPSENSOR);
    if (vrefint == 0u || ts == 0u)
        return WM_UNKNOWN_TEMP_CENTI_C;
    return wm_die_to_centi_c(ts, vrefint, *VREFINT_CAL_ADDR,
                             *TEMPSENSOR_CAL1_ADDR, *TEMPSENSOR_CAL2_ADDR);
}

void WM_ReadTemperature(wm_temperature_t *t)
{
    int32_t probe = wm_ds18b20_to_centi_c(DS18B20_GetTemp_SkipRom(WM_DS18B20_SLOT));
    int32_t die = read_die_centi_c();
    wm_select_temperature(t, probe, die, 1);
}
