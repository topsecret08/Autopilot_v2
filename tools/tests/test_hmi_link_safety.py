# -*- coding: utf-8 -*-
"""Статические проверки безопасности HMI-канала (CAN и Wi-Fi) в can_hmi.c."""

import re
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
SRC = (ROOT / "main" / "can_hmi.c").read_text(encoding="utf-8")


def case_block(label):
    start = SRC.index(f"case {label}:")
    nxt = SRC.find("    case CAN_HMI_CMD_", start + 1)
    return SRC[start:nxt if nxt > 0 else len(SRC)]


class HmiLinkSafetyTest(unittest.TestCase):
    def test_ota_commands_are_wifi_only(self):
        for label in ("CAN_HMI_CMD_OTA_BEGIN", "CAN_HMI_CMD_OTA_END",
                      "CAN_HMI_CMD_OTA_ROLLBACK", "CAN_HMI_CMD_OTA_URL",
                      "CAN_HMI_CMD_OTA_CHUNK", "CAN_HMI_CMD_OTA_CHUNK6"):
            self.assertIn("if (!via_wifi)", case_block(label), label)

    def test_ota_begin_and_url_check_guard(self):
        self.assertIn("ota_guard_check() != ESP_OK", case_block("CAN_HMI_CMD_OTA_BEGIN"))
        self.assertIn("ota_guard_check() == ESP_OK", case_block("CAN_HMI_CMD_OTA_URL"))

    def test_recipe_does_not_start_process(self):
        start = SRC.index("static void handle_recipe_chunk(")
        body = SRC[start:SRC.index("static void can_hmi_recover_if_bus_off(")]
        self.assertIsNone(re.search(r"process_control_start\(|beer_recipe_start\(", body),
                          "рецепт не должен запускать процесс без подтверждения")

    def test_settings_writes_refused_while_running(self):
        for label in ("CAN_HMI_CMD_MODE_SETTINGS_COPY", "CAN_HMI_CMD_MODE_SETTINGS_SET",
                      "CAN_HMI_CMD_MODE_SETTINGS_RESET", "CAN_HMI_CMD_PROFILE_LOAD"):
            self.assertIn("state_get()->is_running", case_block(label), label)
        self.assertIn("state_get()->is_running", case_block("CAN_HMI_CMD_PID_SET"))
        self.assertIn("state_get()->is_running", SRC.split("case CAN_HMI_CMD_SET_PARAM:")[1][:2000])

    def test_pid_period_range_checked_before_cast(self):
        self.assertIn("v >= 100.0f && v <= 60000.0f", case_block("CAN_HMI_CMD_PID_SET"))

    def test_recipe_chunk_acks_only_when_requested(self):
        self.assertEqual(SRC.count("if (ack) send_ack(seq, CAN_HMI_ACK_RECIPE"), 5)

    def test_wifi_frames_marked_as_wifi_channel(self):
        self.assertIn("handle_cmd_once(&cmd, true);", SRC)
        self.assertIn("handle_cmd_once(&cmd, false);", SRC)


if __name__ == "__main__":
    unittest.main()
