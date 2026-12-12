#include "can_hmi_proto.h"

#include <string.h>

bool can_hmi_pack_tlm_a(uint8_t d[8], const can_hmi_tlm_a_t *s) {
    if (!d || !s) return false;
    d[0] = s->seq; d[1] = s->stage; d[2] = s->mode_type; d[3] = s->flags1;
    d[4] = s->flags2; d[5] = s->eq_phase;
    d[6] = (uint8_t)((s->estop_mode & 0x0Fu) | (s->flags3 & 0xF0u));
    d[7] = s->reason_code;
    return true;
}
bool can_hmi_unpack_tlm_a(const uint8_t d[8], can_hmi_tlm_a_t *s) {
    if (!d || !s) return false;
    s->seq = d[0]; s->stage = d[1]; s->mode_type = d[2]; s->flags1 = d[3];
    s->flags2 = d[4]; s->eq_phase = d[5];
    s->estop_mode = (uint8_t)(d[6] & 0x0Fu);
    s->flags3 = (uint8_t)(d[6] & 0xF0u);
    s->reason_code = d[7];
    return true;
}
bool can_hmi_pack_tlm_b(uint8_t d[8], const can_hmi_tlm_b_t *s) {
    if (!d || !s) return false;
    d[0] = s->seq;
    can_hmi_put_i16(&d[1], s->cube_x100);
    can_hmi_put_i16(&d[3], s->column_x100);
    can_hmi_put_i16(&d[5], s->deph_x100);
    d[7] = (uint8_t)s->reserved;
    return true;
}
bool can_hmi_unpack_tlm_b(const uint8_t d[8], can_hmi_tlm_b_t *s) {
    if (!d || !s) return false;
    s->seq = d[0];
    s->cube_x100 = can_hmi_i16(&d[1]);
    s->column_x100 = can_hmi_i16(&d[3]);
    s->deph_x100 = can_hmi_i16(&d[5]);
    s->reserved = (int8_t)d[7];
    return true;
}
bool can_hmi_pack_tlm_c(uint8_t d[8], const can_hmi_tlm_c_t *s) {
    if (!d || !s) return false;
    d[0] = s->seq;
    can_hmi_put_i16(&d[1], s->jacket_x100);
    can_hmi_put_i16(&d[3], s->tank_x100);
    can_hmi_put_i16(&d[5], s->ambient_x100);
    d[7] = s->level_pct;
    return true;
}
bool can_hmi_unpack_tlm_c(const uint8_t d[8], can_hmi_tlm_c_t *s) {
    if (!d || !s) return false;
    s->seq = d[0];
    s->jacket_x100 = can_hmi_i16(&d[1]);
    s->tank_x100 = can_hmi_i16(&d[3]);
    s->ambient_x100 = can_hmi_i16(&d[5]);
    s->level_pct = d[7];
    return true;
}
bool can_hmi_pack_tlm_d(uint8_t d[8], const can_hmi_tlm_d_t *s) {
    if (!d || !s) return false;
    d[0] = s->seq;
    can_hmi_put_i16(&d[1], s->pressure_x1000);
    can_hmi_put_i16(&d[3], s->vacuum_x10);
    can_hmi_put_u16(&d[5], s->flow_x100);
    d[7] = s->power_x2;
    return true;
}
bool can_hmi_unpack_tlm_d(const uint8_t d[8], can_hmi_tlm_d_t *s) {
    if (!d || !s) return false;
    s->seq = d[0];
    s->pressure_x1000 = can_hmi_i16(&d[1]);
    s->vacuum_x10 = can_hmi_i16(&d[3]);
    s->flow_x100 = can_hmi_u16(&d[5]);
    s->power_x2 = d[7];
    return true;
}
bool can_hmi_pack_tlm_e(uint8_t d[8], const can_hmi_tlm_e_t *s) {
    if (!d || !s) return false;
    d[0] = s->seq;
    can_hmi_put_u16(&d[1], s->heads_ml);
    can_hmi_put_u16(&d[3], s->body_ml);
    can_hmi_put_u16(&d[5], s->tails_ml);
    d[7] = s->lsa_duty_x2;
    return true;
}
bool can_hmi_unpack_tlm_e(const uint8_t d[8], can_hmi_tlm_e_t *s) {
    if (!d || !s) return false;
    s->seq = d[0];
    s->heads_ml = can_hmi_u16(&d[1]);
    s->body_ml = can_hmi_u16(&d[3]);
    s->tails_ml = can_hmi_u16(&d[5]);
    s->lsa_duty_x2 = d[7];
    return true;
}
bool can_hmi_pack_tlm_f(uint8_t d[8], const can_hmi_tlm_f_t *s) {
    if (!d || !s) return false;
    d[0] = s->seq;
    can_hmi_put_i16(&d[1], s->pt506_x1000);
    can_hmi_put_i16(&d[3], s->xgzp_x10);
    d[5] = s->zmpt_v1; d[6] = s->zmpt_v2; d[7] = s->zmpt_v3;
    /* В кадре F (seq + 2×int16 + 3×uint8) свободных байт нет, поэтому
     * zmpt_fault_phase здесь не передаётся. Поле в структуре оставлено для
     * будущего расширения (отдельный кадр/ACK), чтобы не менять API. */
    (void)s->zmpt_fault_phase;
    return true;
}
bool can_hmi_unpack_tlm_f(const uint8_t d[8], can_hmi_tlm_f_t *s) {
    if (!d || !s) return false;
    s->seq = d[0];
    s->pt506_x1000 = can_hmi_i16(&d[1]);
    s->xgzp_x10 = can_hmi_i16(&d[3]);
    s->zmpt_v1 = d[5]; s->zmpt_v2 = d[6]; s->zmpt_v3 = d[7];
    s->zmpt_fault_phase = 0;
    return true;
}
bool can_hmi_pack_ack(uint8_t d[8], const can_hmi_ack_t *s) {
    if (!d || !s) return false;
    d[0] = s->seq; d[1] = s->kind; d[2] = s->ok; d[3] = s->err_code;
    memcpy(&d[4], s->data, 4);
    return true;
}
bool can_hmi_unpack_ack(const uint8_t d[8], can_hmi_ack_t *s) {
    if (!d || !s) return false;
    s->seq = d[0]; s->kind = d[1]; s->ok = d[2]; s->err_code = d[3];
    memcpy(s->data, &d[4], 4);
    return true;
}
bool can_hmi_pack_tlm_g(uint8_t d[8], const can_hmi_tlm_g_t *s) {
    if (!d || !s) return false;
    d[0] = s->seq;
    can_hmi_put_i16(&d[1], s->target_x100);
    can_hmi_put_i16(&d[3], s->deph_x100);
    can_hmi_put_u16(&d[5], s->elapsed_lo);
    d[7] = s->elapsed_hi;
    return true;
}
bool can_hmi_unpack_tlm_g(const uint8_t d[8], can_hmi_tlm_g_t *s) {
    if (!d || !s) return false;
    s->seq = d[0];
    s->target_x100 = can_hmi_i16(&d[1]);
    s->deph_x100 = can_hmi_i16(&d[3]);
    s->elapsed_lo = can_hmi_u16(&d[5]);
    s->elapsed_hi = d[7];
    s->reserved = 0;
    return true;
}
bool can_hmi_pack_tlm_h(uint8_t d[8], const can_hmi_tlm_h_t *s) {
    if (!d || !s) return false;
    d[0] = s->seq;
    can_hmi_put_u32(&d[1], (uint32_t)s->scale_g_x10);
    can_hmi_put_i16(&d[5], s->scale_flow_x10);
    d[7] = s->flags;
    return true;
}
bool can_hmi_unpack_tlm_h(const uint8_t d[8], can_hmi_tlm_h_t *s) {
    if (!d || !s) return false;
    s->seq = d[0];
    s->scale_g_x10 = (int32_t)can_hmi_u32(&d[1]);
    s->scale_flow_x10 = can_hmi_i16(&d[5]);
    s->flags = d[7];
    return true;
}
bool can_hmi_pack_tlm_i(uint8_t d[8], const can_hmi_tlm_i_t *s) {
    if (!d || !s) return false;
    d[0] = s->seq;
    can_hmi_put_u16(&d[1], s->scale_ml);
    d[3] = s->fraction;
    d[4] = s->zmpt_ctrl;
    d[5] = 0; d[6] = 0; d[7] = 0;
    return true;
}
bool can_hmi_unpack_tlm_i(const uint8_t d[8], can_hmi_tlm_i_t *s) {
    if (!d || !s) return false;
    s->seq = d[0];
    s->scale_ml = can_hmi_u16(&d[1]);
    s->fraction = d[3];
    s->zmpt_ctrl = d[4];
    s->reserved[0] = d[5]; s->reserved[1] = d[6]; s->reserved[2] = d[7];
    return true;
}
bool can_hmi_pack_cmd(uint8_t d[8], const can_hmi_cmd_t *s) {
    if (!d || !s) return false;
    d[0] = s->seq; d[1] = s->cmd;
    d[2] = s->p0; d[3] = s->p1; d[4] = s->p2; d[5] = s->p3; d[6] = s->p4; d[7] = s->p5;
    return true;
}
bool can_hmi_unpack_cmd(const uint8_t d[8], can_hmi_cmd_t *s) {
    if (!d || !s) return false;
    s->seq = d[0]; s->cmd = d[1];
    s->p0 = d[2]; s->p1 = d[3]; s->p2 = d[4]; s->p3 = d[5]; s->p4 = d[6]; s->p5 = d[7];
    return true;
}
bool can_hmi_pack_log(uint8_t d[8], const can_hmi_log_t *s) {
    if (!d || !s) return false;
    d[0] = s->seq; d[1] = s->rec; d[2] = s->type; d[3] = s->flags;
    memcpy(&d[4], s->data, 4);
    return true;
}
bool can_hmi_unpack_log(const uint8_t d[8], can_hmi_log_t *s) {
    if (!d || !s) return false;
    s->seq = d[0]; s->rec = d[1]; s->type = d[2]; s->flags = d[3];
    memcpy(s->data, &d[4], 4);
    return true;
}

// CRC-16/CCITT-FALSE
uint16_t can_hmi_crc16(const uint8_t *data, size_t len) {
    uint16_t crc = 0xFFFFu;
    for (size_t i = 0; i < len; i++) {
        crc ^= (uint16_t)data[i] << 8;
        for (int b = 0; b < 8; b++) {
            if (crc & 0x8000u) crc = (uint16_t)((crc << 1) ^ 0x1021u);
            else crc <<= 1;
        }
    }
    return crc;
}

bool can_hmi_recipe_hdr_pack(uint8_t d[CAN_HMI_RECIPE_HDR_SIZE], const can_hmi_recipe_hdr_t *h) {
    if (!d || !h) return false;
    memcpy(d, CAN_HMI_RECIPE_MAGIC, 4);
    d[4] = h->type;
    d[5] = h->flags;
    can_hmi_put_u16(&d[6], h->payload_len);
    can_hmi_put_u16(&d[8], h->crc16);
    can_hmi_put_u16(&d[10], h->reserved);
    return true;
}

bool can_hmi_recipe_hdr_unpack(const uint8_t d[CAN_HMI_RECIPE_HDR_SIZE], can_hmi_recipe_hdr_t *h) {
    if (!d || !h) return false;
    if (memcmp(d, CAN_HMI_RECIPE_MAGIC, 4) != 0) return false;
    h->type = d[4];
    h->flags = d[5];
    h->payload_len = can_hmi_u16(&d[6]);
    h->crc16 = can_hmi_u16(&d[8]);
    h->reserved = can_hmi_u16(&d[10]);
    return true;
}

bool can_hmi_recipe_validate(const uint8_t *buf, size_t len, can_hmi_recipe_hdr_t *hdr_out) {
    if (!buf || len < CAN_HMI_RECIPE_HDR_SIZE) return false;
    can_hmi_recipe_hdr_t h;
    if (!can_hmi_recipe_hdr_unpack(buf, &h)) return false;
    if ((size_t)h.payload_len + CAN_HMI_RECIPE_HDR_SIZE > len) return false;
    uint16_t crc = can_hmi_crc16(buf + CAN_HMI_RECIPE_HDR_SIZE, h.payload_len);
    if (crc != h.crc16) return false;
    if (hdr_out) *hdr_out = h;
    return true;
}
