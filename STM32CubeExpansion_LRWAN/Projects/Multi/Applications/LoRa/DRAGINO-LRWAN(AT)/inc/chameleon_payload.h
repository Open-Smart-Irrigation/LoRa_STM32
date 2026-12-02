#ifndef CHAMELEON_PAYLOAD_H
#define CHAMELEON_PAYLOAD_H

#include <stdint.h>
#include <stddef.h>

#define CHAMELEON_PAYLOAD_VERSION_V1   0x01
#define CHAMELEON_PAYLOAD_LEN_V1       44U

#define CHAMELEON_FLAG_I2C_MISSING     (1U << 0)
#define CHAMELEON_FLAG_TIMEOUT         (1U << 1)
#define CHAMELEON_FLAG_TEMP_FAULT      (1U << 2)
#define CHAMELEON_FLAG_ID_FAULT        (1U << 3)
#define CHAMELEON_FLAG_CH1_OPEN        (1U << 4)
#define CHAMELEON_FLAG_CH2_OPEN        (1U << 5)
#define CHAMELEON_FLAG_CH3_OPEN        (1U << 6)
#define CHAMELEON_FLAG_COMP_PENDING    (1U << 7)  /* CAL[i] == RAW[i] for at least one non-open channel after retry */

typedef struct {
    uint16_t adc_pa0_mv;
    uint16_t adc_pa1_mv;
    uint16_t adc_pa4_mv;
    uint8_t  mod3_status;
    uint16_t battery_mv;
    uint8_t  status_flags;
    int16_t  soil_temp_c_x100;
    uint32_t r1_ohm_comp;
    uint32_t r2_ohm_comp;
    uint32_t r3_ohm_comp;
    uint32_t r1_ohm_raw;
    uint32_t r2_ohm_raw;
    uint32_t r3_ohm_raw;
    uint8_t  array_id[8];
} chameleon_sample_t;

/* Encode a sample into a 44-byte stock-MOD=3-aligned big-endian frame.
 * Returns the number of bytes written (always 44 for v1) on success, 0 if buf
 * is NULL, sample is NULL, or buf_len < 44. */
size_t chameleon_payload_encode_v1(uint8_t *buf, size_t buf_len,
                                   const chameleon_sample_t *sample);

#ifdef CHAMELEON_IM6
#define CHAMELEON_PAYLOAD_VERSION_V3   0x03
#define CHAMELEON_PAYLOAD_LEN_V3       41U
#define CHAMELEON_V3_OPEN_OHMS         9999999U  /* IM6 open-circuit value */

/* IM6 sample: the V1 fields plus the module status and the reference reading.
 * status_read / ref_read are false unless the register was actually read. */
typedef struct {
    uint16_t adc_pa0_mv;
    uint16_t adc_pa1_mv;
    uint16_t adc_pa4_mv;
    uint8_t  mod3_status;
    uint16_t battery_mv;
    uint8_t  status_flags;
    int16_t  soil_temp_c_x100;
    uint32_t r1_ohm_comp;
    uint32_t r2_ohm_comp;
    uint32_t r3_ohm_comp;
    uint32_t r1_ohm_raw;
    uint32_t r2_ohm_raw;
    uint32_t r3_ohm_raw;
    uint8_t  array_id[8];
    uint8_t  module_status;
    uint8_t  status_read;
    uint8_t  ref_read;
    uint32_t ref_ohm;
} chameleon_im6_sample_t;

/* Encode a V3 (IM6) frame: 41 bytes, big-endian. Returns 41, or 0 if buf or
 * sample is NULL or buf_len < 41. Flag byte 9 is passed through with the
 * reserved bit 0x80 cleared; a resistance too large for uint24 saturates to
 * 0xFFFFFF and also sets that channel's open bit. */
size_t chameleon_payload_encode_v3(uint8_t *buf, size_t buf_len,
                                   const chameleon_im6_sample_t *sample);
#endif /* CHAMELEON_IM6 */

#endif /* CHAMELEON_PAYLOAD_H */
