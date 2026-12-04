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
/* The IM6 radio path sends the ordinary 32-byte V2 frame (FPort 2). */
#define CHAMELEON_PAYLOAD_VERSION_V2   0x02
#define CHAMELEON_PAYLOAD_LEN_V2       32U

#define CHAMELEON_V2_FLAG_DATA_INVALID (1U << 0)
#define CHAMELEON_V2_FLAG_TEMP_FAULT   (1U << 1)
#define CHAMELEON_V2_FLAG_ID_FAULT     (1U << 2)

#define CHAMELEON_IM6_OPEN_OHMS        9999999U   /* IM6 open-circuit value */
#define CHAMELEON_V2_OPEN_OHMS         10000000U  /* the V2 decoder's open sentinel */
#define CHAMELEON_IM6_REF_MIN_OHMS     9500U      /* gross-reference window, inclusive */
#define CHAMELEON_IM6_REF_MAX_OHMS     10500U

/* IM6 sample: the V1 fields plus the module status and the reference reading.
 * status_read / ref_read are false unless the register was actually read.
 * module_status, ref_ohm and the raw resistances are for the UART log and the
 * V2 translation only; none of them has a slot in the frame. */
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

/* Encode the plain 32-byte V2 frame: 0-5 ADC, 6 MOD3, 7 battery/100, 8 = 0x02,
 * 9 flags (0x01 data invalid, 0x02 temp fault, 0x04 ID fault), 10-11 temp,
 * 12-23 compensated R1-R3 (u32), 24-31 array ID. No raw fields. Returns 32, or
 * 0 if buf or sample is NULL or buf_len < 32. Flags other than the V1 I2C_MISSING,
 * TIMEOUT, TEMP_FAULT and ID_FAULT bits are ignored. */
size_t chameleon_payload_encode_v2(uint8_t *buf, size_t buf_len,
                                   const chameleon_sample_t *sample);

/* Translate an IM6 sample and encode it as V2. Per channel, comp or raw at or
 * above 9,999,999 ohm or the channel's CH_OPEN flag writes exactly 10,000,000
 * into that channel's compensated slot; any other compensated value is copied
 * exactly. Data invalid (0x01) is set for I2C_MISSING, TIMEOUT, a gross
 * reference (read and outside 9,500-10,500 ohm) or a module status read with
 * PROBE_OK clear. An unread reference is not a fault. Returns 32, or 0 on a
 * NULL argument or a short buffer. */
size_t chameleon_payload_encode_v2_im6(uint8_t *buf, size_t buf_len,
                                       const chameleon_im6_sample_t *sample);
#endif /* CHAMELEON_IM6 */

#endif /* CHAMELEON_PAYLOAD_H */
