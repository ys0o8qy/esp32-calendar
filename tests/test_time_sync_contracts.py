import pathlib
import unittest


ROOT = pathlib.Path(__file__).resolve().parents[1]
CAP_SYSTEM_SOURCE = ROOT / "components/claw_capabilities/cap_system/src/cap_system.c"
MAIN_SOURCE = ROOT / "main/main.c"


class TimeSyncContractTests(unittest.TestCase):
    def test_time_sync_service_refreshes_valid_rtc_time_with_sntp(self):
        source = CAP_SYSTEM_SOURCE.read_text(encoding="utf-8")

        self.assertIn("bool had_valid_time = cap_system_is_time_valid();", source)
        self.assertIn("err = cap_system_sync_time_now(output, sizeof(output));", source)
        self.assertIn("cap_system_notify_time_sync_success(had_valid_time);", source)

    def test_app_syncs_sntp_to_pcf85063_rtc_and_throttles_retries(self):
        main_source = MAIN_SOURCE.read_text(encoding="utf-8")

        self.assertIn("esp_sntp_init();", main_source)
        self.assertIn("calendar_board_data_sync_rtc_from_system_time()", main_source)
        self.assertIn("APP_NTP_RETRY_BACKOFF_SEC", main_source)
        self.assertIn("last_ntp_sync_epoch", main_source)


if __name__ == "__main__":
    unittest.main()
