import pathlib
import unittest


ROOT = pathlib.Path(__file__).resolve().parents[1]
UI_SOURCE = ROOT / "components/calendar_home/src/calendar_ui.c"
MODEL_SOURCE = ROOT / "components/calendar_home/src/calendar_model.c"
KCONFIG_SOURCE = ROOT / "components/calendar_home/Kconfig"


class CalendarUiLayoutTests(unittest.TestCase):
    def test_centered_clock_layout_removes_calendar_todo_assistant_and_mic_clutter(self):
        source = UI_SOURCE.read_text(encoding="utf-8")

        self.assertNotIn("lv_calendar_create", source)
        self.assertNotIn("add_todo_placeholder", source)
        self.assertNotIn("add_assistant_card", source)
        self.assertNotIn("麦克风", source)
        self.assertNotIn("语音待命", source)
        self.assertNotIn("lv_obj_clean", source)

    def test_centered_layout_uses_large_clock_date_lunar_battery_and_sensors(self):
        source = UI_SOURCE.read_text(encoding="utf-8")

        self.assertIn("&calendar_font_zh_20", source)
        self.assertIn("&calendar_font_digits_84", source)
        self.assertIn("&calendar_font_digits_36", source)
        self.assertIn("LV_TEXT_ALIGN_CENTER", source)
        self.assertIn("calendar_model_format_lunar", source)
        self.assertIn("calendar_model_format_temp", source)
        self.assertIn("calendar_model_format_humidity", source)
        self.assertIn("create_battery_indicator", source)
        self.assertIn('"温度"', source)
        self.assertIn('"湿度"', source)
        self.assertNotIn("lv_font_montserrat", source)

    def test_notice_row_is_hidden_during_normal_operation(self):
        source = UI_SOURCE.read_text(encoding="utf-8")
        model_source = MODEL_SOURCE.read_text(encoding="utf-8")

        self.assertIn("set_flag_hidden(ui->notice_label, !has_notice);", source)
        self.assertIn("calendar_model_status_text", source)
        self.assertIn('"时间未同步"', model_source)
        self.assertIn('"传感器异常"', model_source)
        self.assertIn('"电量低 请充电"', model_source)

    def test_deep_sleep_and_battery_adc_kconfig_options_exist(self):
        source = KCONFIG_SOURCE.read_text(encoding="utf-8")

        self.assertIn("config CALENDAR_HOME_ENABLE_BATTERY_ADC", source)
        self.assertIn("config CALENDAR_HOME_DEEP_SLEEP", source)
        self.assertIn("config CALENDAR_HOME_NTP_SYNC_INTERVAL_SEC", source)
        self.assertIn("config CALENDAR_HOME_CONFIG_TIMEOUT_SEC", source)


if __name__ == "__main__":
    unittest.main()
