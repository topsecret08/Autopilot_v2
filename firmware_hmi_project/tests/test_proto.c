/* Host smoke test for CAN HMI protocol pack/unpack. */
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "can_hmi_proto.h"

int main(void)
{
    uint8_t d[8];
    can_hmi_tlm_a_t a = { .seq = 7, .stage = 4, .mode_type = 2, .flags1 = CAN_HMI_F1_RUN | CAN_HMI_F1_SAFETY,
                          .flags2 = CAN_HMI_F2_EQ_LOCK, .eq_phase = 1, .estop_mode = 0, .flags3 = CAN_HMI_F3_DB_READY,
                          .reason_code = CAN_HMI_REASON_EQ_LOCK };
    can_hmi_tlm_a_t a2;
    assert(can_hmi_pack_tlm_a(d, &a));
    assert(can_hmi_unpack_tlm_a(d, &a2));
    assert(a2.seq == 7 && a2.stage == 4 && a2.mode_type == 2);
    assert(a2.flags1 == a.flags1 && a2.flags2 == a.flags2);
    assert(a2.eq_phase == 1 && a2.reason_code == CAN_HMI_REASON_EQ_LOCK);

    can_hmi_cmd_t cmd = { .seq = 9, .cmd = CAN_HMI_CMD_POWER, .p0 = 0, .p1 = 232, .p2 = 3 }; /* 1000 x10 */
    can_hmi_cmd_t cmd2;
    assert(can_hmi_pack_cmd(d, &cmd));
    assert(can_hmi_unpack_cmd(d, &cmd2));
    assert(cmd2.seq == 9 && cmd2.cmd == CAN_HMI_CMD_POWER);
    assert(can_hmi_u16(&d[3]) == 1000);

    assert(!can_hmi_test_supported(-1) && !can_hmi_test_supported(0));
    assert(!can_hmi_test_supported(1) && !can_hmi_test_supported(7));
    assert(!can_hmi_test_supported(8) && !can_hmi_test_supported(9));
    cmd = (can_hmi_cmd_t){ .seq = 10, .cmd = CAN_HMI_CMD_ACTUATOR_TEST,
        .p0 = 4, .p1 = 0xB8, .p2 = 0x0B, .p3 = CAN_HMI_TEST_MARKER };
    assert(can_hmi_pack_cmd(d, &cmd) && can_hmi_unpack_cmd(d, &cmd2));
    assert(can_hmi_test_supported(cmd2.p0) && cmd2.p3 == CAN_HMI_TEST_MARKER);
    assert(can_hmi_u16(&d[3]) == CAN_HMI_TEST_MAX_MS);

    can_hmi_ack_t ack = { .seq = 9, .kind = CAN_HMI_ACK_ACK, .ok = 1, .err_code = CAN_HMI_ERR_OK };
    can_hmi_ack_t ack2;
    assert(can_hmi_pack_ack(d, &ack));
    assert(can_hmi_unpack_ack(d, &ack2));
    assert(ack2.ok == 1 && ack2.kind == CAN_HMI_ACK_ACK);

    can_hmi_tlm_h_t h = { .seq = 3, .scale_g_x10 = 12345, .scale_flow_x10 = -25,
                          .flags = CAN_HMI_SCALE_READY | CAN_HMI_SCALE_VALID };
    can_hmi_tlm_h_t h2;
    assert(can_hmi_pack_tlm_h(d, &h));
    assert(can_hmi_unpack_tlm_h(d, &h2));
    assert(h2.seq == 3 && h2.scale_g_x10 == 12345 && h2.scale_flow_x10 == -25);

    can_hmi_tlm_i_t ti = { .seq = 4, .scale_ml = 4321, .fraction = 1, .zmpt_ctrl = 220 };
    can_hmi_tlm_i_t ti2;
    assert(can_hmi_pack_tlm_i(d, &ti));
    assert(can_hmi_unpack_tlm_i(d, &ti2));
    assert(ti2.seq == 4 && ti2.scale_ml == 4321 && ti2.fraction == 1 && ti2.zmpt_ctrl == 220);

    puts("PROTO TEST OK");
    return 0;
}
