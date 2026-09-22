#ifndef WM_CORE_H
#define WM_CORE_H
#include <stdint.h>

/* Experimental two-probe profile: PA0/PB12 and PA1/PB13. */
#define WM_PORT 11u
#define WM_SENSOR_COUNT 2u
#define WM_PAYLOAD_BYTES 27u
#define WM_PROTOCOL 0xA2u
#define WM_PROFILE 3u
#define WM_INVALID_ADC 0xFFFFu
#define WM_ADC_ERROR 0x01u
#define WM_TIMING_ERROR 0x02u
#define WM_UNSETTLED 0x04u
#define WM_SETUP_ERROR 0x08u
#define WM_CHARGE_IMBALANCE 0x10u
#define WM_EXPERIMENTAL 0x20u
#define WM_UNKNOWN_TEMP_CENTI_C (-32768)
/* Reckenholz 20 cm, 2016-2025 daily mean rounded to 0.1 C. Not measured here. */
#ifndef WM_DEFAULT_TEMP_CENTI_C
#define WM_DEFAULT_TEMP_CENTI_C 1250
#endif
#if WM_DEFAULT_TEMP_CENTI_C != WM_UNKNOWN_TEMP_CENTI_C && \
    (WM_DEFAULT_TEMP_CENTI_C < 0 || WM_DEFAULT_TEMP_CENTI_C > 5000)
#error "Soil temperature must be unknown or between 0 and 5000 centi-degrees C"
#endif
#define WM_PHASE_US 100u

#define WM_PHASE_TOLERANCE_US 5u

/* Frame status byte. Temperature provenance is a property of the frame, not of
 * a probe, so it lives here rather than in the per-probe flags. */
#define WM_STATUS_SOURCE_MASK     0x03u
#define WM_STATUS_SOURCE_UNKNOWN  0x00u
#define WM_STATUS_SOURCE_CONSTANT 0x01u
#define WM_STATUS_SOURCE_PROBE    0x02u
#define WM_STATUS_PROBE_FAILED    0x04u
#define WM_STATUS_DIE_INVALID     0x08u
#define WM_STATUS_RESERVED_MASK   0xF0u

typedef struct {
    int16_t soil_centi_c;   /* value the tension equations consume */
    int16_t die_centi_c;    /* MCU die; never soil temperature */
    uint8_t status;
} wm_temperature_t;

typedef struct {
    uint16_t early[2];
    uint16_t late[2];
    uint8_t flags;
} wm_result_t;

/* All callbacks must terminate. adc() has an absolute phase deadline of 95 us.
 * elapsed() uses an unsigned 16-bit microsecond timer. Called with IRQs masked.
 * idle() releases ALL FOUR sensor pins to analogue/no-pull.
 */
typedef struct {
    void *ctx;
    void (*excite)(void *ctx, unsigned direction);
    void (*idle)(void *ctx);
    uint16_t (*elapsed)(void *ctx);
    int (*wait_until)(void *ctx, uint16_t us);
    int (*adc)(void *ctx, uint16_t *value);
} wm_io_t;

void wm_result_init(wm_result_t *r);
void wm_acquire(const wm_io_t *io, wm_result_t *r);
int32_t wm_ds18b20_to_centi_c(float celsius);
int32_t wm_die_to_centi_c(uint16_t ts_data, uint16_t vrefint_data,
                          uint16_t vrefint_cal, uint16_t ts_cal1, uint16_t ts_cal2);
void wm_select_temperature(wm_temperature_t *t, int32_t probe_centi_c,
                           int32_t die_centi_c, int probe_attempted);
void wm_pack(uint8_t out[WM_PAYLOAD_BYTES], uint16_t supply_mv,
             const wm_result_t r[WM_SENSOR_COUNT], const wm_temperature_t *t);
#endif
