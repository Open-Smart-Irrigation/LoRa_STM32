#include "chameleon_payload.h"

static void put_u16_be(uint8_t *p, uint16_t v) {
    p[0] = (uint8_t)((v >> 8) & 0xFFU);
    p[1] = (uint8_t)(v & 0xFFU);
}

static void put_u32_be(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)((v >> 24) & 0xFFU);
    p[1] = (uint8_t)((v >> 16) & 0xFFU);
    p[2] = (uint8_t)((v >> 8) & 0xFFU);
    p[3] = (uint8_t)(v & 0xFFU);
}

size_t chameleon_payload_encode_v1(uint8_t *buf, size_t buf_len,
                                   const chameleon_sample_t *sample) {
    if (buf == 0 || sample == 0) { return 0; }
    if (buf_len < CHAMELEON_PAYLOAD_LEN_V1) { return 0; }

    put_u16_be(&buf[0], sample->adc_pa0_mv);
    put_u16_be(&buf[2], sample->adc_pa1_mv);
    put_u16_be(&buf[4], sample->adc_pa4_mv);
    buf[6] = sample->mod3_status;
    buf[7] = (uint8_t)(sample->battery_mv / 100U);
    buf[8] = CHAMELEON_PAYLOAD_VERSION_V1;
    buf[9] = sample->status_flags;
    put_u16_be(&buf[10], (uint16_t)sample->soil_temp_c_x100);
    put_u32_be(&buf[12], sample->r1_ohm_comp);
    put_u32_be(&buf[16], sample->r2_ohm_comp);
    put_u32_be(&buf[20], sample->r3_ohm_comp);
    put_u32_be(&buf[24], sample->r1_ohm_raw);
    put_u32_be(&buf[28], sample->r2_ohm_raw);
    put_u32_be(&buf[32], sample->r3_ohm_raw);
    for (size_t i = 0; i < 8; i++) { buf[36 + i] = sample->array_id[i]; }
    return CHAMELEON_PAYLOAD_LEN_V1;
}

#ifdef CHAMELEON_IM6
static void put_u24_be(uint8_t *p, uint32_t v, int *saturated) {
    if (v > 0xFFFFFFU) { v = 0xFFFFFFU; *saturated = 1; }
    p[0] = (uint8_t)((v >> 16) & 0xFFU);
    p[1] = (uint8_t)((v >> 8) & 0xFFU);
    p[2] = (uint8_t)(v & 0xFFU);
}

size_t chameleon_payload_encode_v3(uint8_t *buf, size_t buf_len,
                                   const chameleon_im6_sample_t *sample) {
    uint8_t flags;
    int sat[6] = {0, 0, 0, 0, 0, 0};
    uint16_t ref;
    if (buf == 0 || sample == 0) { return 0; }
    if (buf_len < CHAMELEON_PAYLOAD_LEN_V3) { return 0; }

    put_u16_be(&buf[0], sample->adc_pa0_mv);
    put_u16_be(&buf[2], sample->adc_pa1_mv);
    put_u16_be(&buf[4], sample->adc_pa4_mv);
    buf[6] = sample->mod3_status;
    buf[7] = (uint8_t)(sample->battery_mv / 100U);
    buf[8] = CHAMELEON_PAYLOAD_VERSION_V3;
    put_u16_be(&buf[10], (uint16_t)sample->soil_temp_c_x100);
    put_u24_be(&buf[12], sample->r1_ohm_comp, &sat[0]);
    put_u24_be(&buf[15], sample->r2_ohm_comp, &sat[1]);
    put_u24_be(&buf[18], sample->r3_ohm_comp, &sat[2]);
    put_u24_be(&buf[21], sample->r1_ohm_raw, &sat[3]);
    put_u24_be(&buf[24], sample->r2_ohm_raw, &sat[4]);
    put_u24_be(&buf[27], sample->r3_ohm_raw, &sat[5]);
    for (size_t i = 0; i < 8; i++) { buf[30 + i] = sample->array_id[i]; }
    buf[38] = sample->status_read ? sample->module_status : 0x00U;

    if (!sample->ref_read) {
        ref = 0xFFFFU;
    } else if (sample->ref_ohm >= 0xFFFEU) {
        ref = 0xFFFEU;
    } else {
        ref = (uint16_t)sample->ref_ohm;
    }
    put_u16_be(&buf[39], ref);

    /* A channel is open when its compensated or raw value is at or above the
     * IM6 open sentinel, whatever the caller put in status_flags. Saturation
     * implies it (0xFFFFFF > 9999999). */
    flags = (uint8_t)(sample->status_flags & 0x7FU);
    if (sat[0] || sat[3] || sample->r1_ohm_comp >= CHAMELEON_V3_OPEN_OHMS ||
        sample->r1_ohm_raw >= CHAMELEON_V3_OPEN_OHMS) flags |= CHAMELEON_FLAG_CH1_OPEN;
    if (sat[1] || sat[4] || sample->r2_ohm_comp >= CHAMELEON_V3_OPEN_OHMS ||
        sample->r2_ohm_raw >= CHAMELEON_V3_OPEN_OHMS) flags |= CHAMELEON_FLAG_CH2_OPEN;
    if (sat[2] || sat[5] || sample->r3_ohm_comp >= CHAMELEON_V3_OPEN_OHMS ||
        sample->r3_ohm_raw >= CHAMELEON_V3_OPEN_OHMS) flags |= CHAMELEON_FLAG_CH3_OPEN;
    buf[9] = flags;
    return CHAMELEON_PAYLOAD_LEN_V3;
}
#endif /* CHAMELEON_IM6 */
