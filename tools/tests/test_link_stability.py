"""Регрессии стабильности связи HMI—контроллер (без оборудования)."""
from pathlib import Path
import unittest

ROOT = Path(__file__).resolve().parents[2]


def text(name):
    return (ROOT / name).read_text(encoding="utf-8")


class LinkStability(unittest.TestCase):
    def test_reserve_stack_and_buffers(self):
        server = text("main/net/wifi_reserve.c")
        client = text("firmware_hmi_project/main/hmi_wifi_reserve.c")
        self.assertIn("LARGE_BSS_ATTR", server)
        self.assertIn("s_tx_mtx", server)
        self.assertNotIn("uint8_t buf[WIFI_RESERVE_RXBUF]", server)
        self.assertIn("static uint8_t s_tx_buf", client)
        self.assertNotIn("uint8_t frame[WIFI_HMI_FRAME_MAX_PAYLOAD", client)

    def test_protocol_explicit_length(self):
        proto = text("protocol/wifi_hmi/wifi_hmi_proto.h")
        self.assertIn('"AWH2"', proto)
        self.assertIn("WIFI_HMI_FRAME_LEN_LEN", proto)
        self.assertIn("WIFI_HMI_TAG_RESULT", proto)
        self.assertIn("WIFI_HMI_FRAME_MAGIC_V1", proto)

    def test_command_dedup_and_start(self):
        ctrl = text("main/can_hmi.c")
        self.assertIn("s_cmd_mtx", ctrl)
        self.assertIn("now - s_last_cmd_us < 5000000LL", ctrl)
        self.assertIn("memcmp(cmd, &s_last_command, sizeof(*cmd))", ctrl)
        self.assertIn("process_control_start(mode_id)", ctrl)
        self.assertIn("err = CAN_HMI_ERR_MODE", ctrl)
        self.assertNotIn("if (!have_mode) type = state_get()->type;", ctrl)

    def test_separate_media_and_can_recovery(self):
        hmi = text("firmware_hmi_project/main/hmi_can.c")
        self.assertIn("hmi_tlm_acc_t can_acc", hmi)
        self.assertIn("hmi_tlm_acc_t wifi_acc", hmi)
        self.assertIn("if (!s_can_link) {", hmi)
        self.assertIn("hmi_can_get_link_info", hmi)
        self.assertIn("CAN HMI unavailable; using reserve link only", hmi)

    def test_doser_watchdog_and_reserve_ping(self):
        dose = text("main/control/ctrl_dose.c")
        block = dose[dose.index("void ctrl_dose_task"):dose.index("bool ctrl_dose_volume")]
        self.assertGreaterEqual(block.count('WD_FEED("doser")'), 2)
        self.assertIn("doser queue unavailable", block)
        main = text("main/main.c")
        self.assertIn('memcpy(&reply[4], &payload[4], len - 4)', main)
        hmi = text("firmware_hmi_project/main/hmi_can.c")
        self.assertIn("s_ping_nonce", hmi)
        self.assertIn("hmi_wait_result(WIFI_HMI_RESULT_RECIPE", hmi)
        self.assertIn("hmi_wait_result(WIFI_HMI_RESULT_OTA", hmi)

    def test_wifi_reconnect_and_scan(self):
        hmi_wifi = text("firmware_hmi_project/main/hmi_wifi.c")
        self.assertIn("hmi_wifi_schedule_retry", hmi_wifi)
        self.assertIn("hmi_wifi_start_ap", hmi_wifi)
        self.assertIn("esp_timer_start_once", hmi_wifi)
        prov = text("main/net/wifi_prov.c")
        self.assertIn("was_connected && link_alive", prov)
        self.assertNotIn("bool resume_sta = s_scan_busy &&", prov)
        ui = text("firmware_hmi_project/main/ui/ui_gen_content.c")
        self.assertIn("UI_ST_LINK", ui)
        self.assertIn("hmi_link_cfg_save(&cfg)", ui)
        self.assertIn("link_edit_open_cb", ui)


if __name__ == "__main__":
    unittest.main()
