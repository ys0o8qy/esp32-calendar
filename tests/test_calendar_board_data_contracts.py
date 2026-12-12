import pathlib
import unittest


ROOT = pathlib.Path(__file__).resolve().parents[1]
BOARD_DATA_SOURCE = ROOT / "components/calendar_home/src/calendar_board_data.c"
BOARD_DATA_HEADER = ROOT / "components/calendar_home/src/calendar_board_data.h"


class CalendarBoardDataContractTests(unittest.TestCase):
    def test_shtc3_temperature_uses_datasheet_formula_without_fixed_offset(self):
        source = BOARD_DATA_SOURCE.read_text(encoding="utf-8")

        self.assertIn("*temperature_c = 175.0f * (float)raw_temp / 65536.0f - 45.0f;", source)
        self.assertNotIn("- 45.0f -", source)

    def test_shtc3_always_sleeps_on_cleanup_path(self):
        source = BOARD_DATA_SOURCE.read_text(encoding="utf-8")

        self.assertIn("cleanup:\n    (void)calendar_i2c_write_cmd(s_shtc3_dev, SHTC3_SLEEP);", source)
        self.assertIn("goto cleanup;", source)

    def test_battery_adc_reads_gpio4_adc1_ch3_with_3x_divider_and_deinits(self):
        source = BOARD_DATA_SOURCE.read_text(encoding="utf-8")
        header = BOARD_DATA_HEADER.read_text(encoding="utf-8")

        self.assertIn("CALENDAR_BATTERY_ADC_UNIT ADC_UNIT_1", source)
        self.assertIn("CALENDAR_BATTERY_ADC_CHANNEL ADC_CHANNEL_3", source)
        self.assertIn("CALENDAR_BATTERY_DIVIDER_RATIO 3", source)
        self.assertIn("adc_oneshot_del_unit", source)
        self.assertIn("calendar_model_battery_percent_from_mv", source)
        self.assertIn("bool battery_valid;", header)
        self.assertIn("int battery_mv;", header)
        self.assertIn("int battery_percent;", header)

    def test_rtc_fallback_and_deep_sleep_rtc_resync_contract(self):
        source = BOARD_DATA_SOURCE.read_text(encoding="utf-8")
        header = BOARD_DATA_HEADER.read_text(encoding="utf-8")

        self.assertIn("s_system_time_from_rtc_fallback", source)
        self.assertIn("!s_system_time_from_rtc_fallback", source)
        self.assertIn("esp_sleep_get_wakeup_cause", source)
        self.assertIn("prefer_rtc", source)
        self.assertIn("calendar_board_data_sync_rtc_from_system_time", source)
        self.assertIn("esp_err_t calendar_board_data_sync_rtc_from_system_time(void);", header)


if __name__ == "__main__":
    unittest.main()
