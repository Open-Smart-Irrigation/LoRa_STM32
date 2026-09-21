#ifndef WM_CORE_H
#define WM_CORE_H
#include <stdint.h>

/* Experimental two-probe profile: PA0/PB12 and PA1/PB13. */
#define WM_PORT 10u
#define WM_SENSOR_COUNT 2u
#define WM_PAYLOAD_BYTES 24u
#define WM_PROTOCOL 0xA2u
#define WM_PROFILE 2u
#define WM_INVALID_ADC 0xFFFFu
#define WM_ADC_ERROR 0x01u
#define WM_TIMING_ERROR 0x02u
#define WM_UNSETTLED 0x04u
#define WM_SETUP_ERROR 0x08u
#define WM_EXPERIMENTAL 0x20u
#define WM_ASSUMED_TEMPERATURE 0x40u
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
void wm_pack(uint8_t out[WM_PAYLOAD_BYTES], uint16_t battery_mv,
             const wm_result_t r[WM_SENSOR_COUNT], int16_t temperature_centi_c);
#endif
