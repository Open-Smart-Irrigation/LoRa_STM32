#include "chameleon_payload.h"
#ifdef CHAMELEON_IM6
#include "via_chameleon_im6.h"  /* CHAMELEON_CHAMELEON_IM6_STATUS_PROBE_OK, one definition for driver and adapter */
#endif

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
static uint32_t v2_comp_ohm(uint32_t comp, uint32_t raw, uint8_t open_flag) {
    if (open_flag || comp >= CHAMELEON_IM6_OPEN_OHMS || raw >= CHAMELEON_IM6_OPEN_OHMS) {
        return CHAMELEON_V2_OPEN_OHMS;
    }
    return comp;
}

static uint8_t v2_chameleon_status(uint8_t v1_flags) {
    uint8_t out = 0;
    if (v1_flags & (CHAMELEON_FLAG_I2C_MISSING | CHAMELEON_FLAG_TIMEOUT)) {
        out |= CHAMELEON_V2_FLAG_DATA_INVALID;
    }
    if (v1_flags & CHAMELEON_FLAG_TEMP_FAULT) {
        out |= CHAMELEON_V2_FLAG_TEMP_FAULT;
    }
    if (v1_flags & CHAMELEON_FLAG_ID_FAULT) {
        out |= CHAMELEON_V2_FLAG_ID_FAULT;
    }
    return out;
}

size_t chameleon_payload_encode_v2(uint8_t *buf, size_t buf_len,
                                   const chameleon_sample_t *sample) {
    if (buf == 0 || sample == 0) { return 0; }
    if (buf_len < CHAMELEON_PAYLOAD_LEN_V2) { return 0; }

    put_u16_be(&buf[0], sample->adc_pa0_mv);
    put_u16_be(&buf[2], sample->adc_pa1_mv);
    put_u16_be(&buf[4], sample->adc_pa4_mv);
    buf[6] = sample->mod3_status;
    buf[7] = (uint8_t)(sample->battery_mv / 100U);
    buf[8] = CHAMELEON_PAYLOAD_VERSION_V2;
    buf[9] = v2_chameleon_status(sample->status_flags);
    put_u16_be(&buf[10], (uint16_t)sample->soil_temp_c_x100);
    put_u32_be(&buf[12], sample->r1_ohm_comp);
    put_u32_be(&buf[16], sample->r2_ohm_comp);
    put_u32_be(&buf[20], sample->r3_ohm_comp);
    for (size_t i = 0; i < 8; i++) { buf[24 + i] = sample->array_id[i]; }
    return CHAMELEON_PAYLOAD_LEN_V2;
}

size_t chameleon_payload_encode_v2_im6(uint8_t *buf, size_t buf_len,
                                       const chameleon_im6_sample_t *s) {
    chameleon_sample_t v2;
    size_t n, i;
    int invalid;
    if (buf == 0 || s == 0) { return 0; }

    v2.adc_pa0_mv = s->adc_pa0_mv;
    v2.adc_pa1_mv = s->adc_pa1_mv;
    v2.adc_pa4_mv = s->adc_pa4_mv;
    v2.mod3_status = s->mod3_status;
    v2.battery_mv = s->battery_mv;
    v2.status_flags = s->status_flags;
    v2.soil_temp_c_x100 = s->soil_temp_c_x100;
    v2.r1_ohm_comp = v2_comp_ohm(s->r1_ohm_comp, s->r1_ohm_raw, s->status_flags & CHAMELEON_FLAG_CH1_OPEN);
    v2.r2_ohm_comp = v2_comp_ohm(s->r2_ohm_comp, s->r2_ohm_raw, s->status_flags & CHAMELEON_FLAG_CH2_OPEN);
    v2.r3_ohm_comp = v2_comp_ohm(s->r3_ohm_comp, s->r3_ohm_raw, s->status_flags & CHAMELEON_FLAG_CH3_OPEN);
    v2.r1_ohm_raw = v2.r2_ohm_raw = v2.r3_ohm_raw = 0;
    for (i = 0; i < 8; i++) { v2.array_id[i] = s->array_id[i]; }

    n = chameleon_payload_encode_v2(buf, buf_len, &v2);
    if (n == 0) { return 0; }

    invalid = (s->ref_read && (s->ref_ohm < CHAMELEON_IM6_REF_MIN_OHMS ||
                               s->ref_ohm > CHAMELEON_IM6_REF_MAX_OHMS)) ||
              (s->status_read && !(s->module_status & CHAMELEON_IM6_STATUS_PROBE_OK));
    if (invalid) { buf[9] |= CHAMELEON_V2_FLAG_DATA_INVALID; }
    return n;
}
#endif /* CHAMELEON_IM6 */
