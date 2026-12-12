#include <assert.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>

#include "calendar_bthome.h"
#include "calendar_model.h"

void test_png_writer(void);

static void test_sample_model_and_formatting(void)
{
    calendar_model_t model = calendar_model_sample();
    char buf[64];

    assert(model.time_valid == true);
    assert(model.indoor_valid == true);
    assert(model.battery_valid == true);
    assert(model.temp_tenths_c == 264);
    assert(model.humidity_percent == 46);
    assert(model.battery_percent == 82);

    calendar_model_format_temp(&model, buf, sizeof(buf));
    assert(strcmp(buf, "26.4°C") == 0);

    model.temp_tenths_c = -35;
    calendar_model_format_temp(&model, buf, sizeof(buf));
    assert(strcmp(buf, "-3.5°C") == 0);

    model.indoor_valid = false;
    calendar_model_format_temp(&model, buf, sizeof(buf));
    assert(strcmp(buf, "--.-°C") == 0);
    calendar_model_format_humidity(&model, buf, sizeof(buf));
    assert(strcmp(buf, "--%") == 0);

    model.indoor_valid = true;
    model.humidity_percent = 46;
    calendar_model_format_humidity(&model, buf, sizeof(buf));
    assert(strcmp(buf, "46%") == 0);
}

static void test_lunar_dates_match_known_calendar(void)
{
    char buf[32];

    assert(calendar_model_format_lunar(2024, 2, 10, buf, sizeof(buf)));
    assert(strcmp(buf, "正月初一") == 0);

    assert(calendar_model_format_lunar(2025, 1, 29, buf, sizeof(buf)));
    assert(strcmp(buf, "正月初一") == 0);

    assert(calendar_model_format_lunar(2025, 7, 25, buf, sizeof(buf)));
    assert(strcmp(buf, "闰六月初一") == 0);

    assert(calendar_model_format_lunar(2026, 6, 26, buf, sizeof(buf)));
    assert(strcmp(buf, "五月十二") == 0);

    assert(calendar_model_format_lunar(2026, 12, 12, buf, sizeof(buf)));
    assert(strcmp(buf, "冬月初四") == 0);

    assert(calendar_model_format_lunar(2028, 6, 23, buf, sizeof(buf)));
    assert(strcmp(buf, "闰五月初一") == 0);

    assert(!calendar_model_format_lunar(2020, 1, 1, buf, sizeof(buf)));
}

static void test_status_text_only_appears_for_abnormal_or_notice_states(void)
{
    calendar_model_t model = calendar_model_sample();
    char buf[128];

    calendar_model_status_text(&model, buf, sizeof(buf));
    assert(strcmp(buf, "") == 0);

    model.time_valid = false;
    model.indoor_valid = false;
    model.battery_percent = 10;
    calendar_model_status_text(&model, buf, sizeof(buf));
    assert(strcmp(buf, "时间未同步 · 传感器异常 · 电量低 请充电") == 0);

    model = calendar_model_sample();
    model.status_notice = "配置 · 192.168.1.50";
    calendar_model_status_text(&model, buf, sizeof(buf));
    assert(strcmp(buf, "配置 · 192.168.1.50") == 0);
}

static void test_battery_18650_curve(void)
{
    assert(calendar_model_battery_percent_from_mv(4200) == 100);
    assert(calendar_model_battery_percent_from_mv(4150) == 100);
    assert(calendar_model_battery_percent_from_mv(4000) == 85);
    assert(calendar_model_battery_percent_from_mv(3850) == 65);
    assert(calendar_model_battery_percent_from_mv(3700) == 40);
    assert(calendar_model_battery_percent_from_mv(3550) == 15);
    assert(calendar_model_battery_percent_from_mv(3100) == 0);
    assert(calendar_model_battery_percent_from_mv(2900) == 0);
}

static void test_sensor_calibration_parsing_and_application(void)
{
    int temp_off = 999;
    int hum_off = 999;

    assert(calendar_model_parse_temp_offset_tenths("", &temp_off) && temp_off == 0);
    assert(calendar_model_parse_temp_offset_tenths("-1.5", &temp_off) && temp_off == -15);
    assert(calendar_model_parse_temp_offset_tenths("+2.3", &temp_off) && temp_off == 23);
    assert(calendar_model_parse_temp_offset_tenths("0.0", &temp_off) && temp_off == 0);
    assert(!calendar_model_parse_temp_offset_tenths("15.0", &temp_off));
    assert(!calendar_model_parse_temp_offset_tenths("abc", &temp_off));

    assert(calendar_model_parse_humidity_offset("", &hum_off) && hum_off == 0);
    assert(calendar_model_parse_humidity_offset("-4", &hum_off) && hum_off == -4);
    assert(calendar_model_parse_humidity_offset("+6", &hum_off) && hum_off == 6);
    assert(!calendar_model_parse_humidity_offset("30", &hum_off));
    assert(!calendar_model_parse_humidity_offset("bad", &hum_off));

    int out_t = 0;
    int out_h = 0;
    calendar_model_apply_sensor_calibration(27.64f, 98.2f, -15, 5, &out_t, &out_h);
    assert(out_t == 261);
    assert(out_h == 100);

    calendar_model_apply_sensor_calibration(18.0f, 2.0f, 0, -10, &out_t, &out_h);
    assert(out_t == 180);
    assert(out_h == 0);
}

static void test_bthome_v2_adv_payload_encoding(void)
{
    calendar_bthome_reading_t reading = {
        .packet_id = 7,
        .indoor_valid = true,
        .temp_tenths_c = 264,   /* 26.40 C -> 2640 = 0x0A50 */
        .humidity_percent = 46, /* 46.00 % -> 4600 = 0x11F8 */
        .battery_valid = true,
        .battery_percent = 82,
        .battery_mv = 3980,     /* 3.980 V -> 3980 = 0x0F8C */
    };
    uint8_t buf[31];
    size_t len = calendar_bthome_build_adv_payload(&reading, "ESP-RLCD", buf, sizeof(buf));

    const uint8_t expected[31] = {
        0x02, 0x01, 0x06,
        0x11, 0x16, 0xD2, 0xFC, 0x40,
        0x00, 0x07,
        0x01, 82,
        0x02, 0x50, 0x0A,
        0x03, 0xF8, 0x11,
        0x0C, 0x8C, 0x0F,
        0x09, 0x09, 'E', 'S', 'P', '-', 'R', 'L', 'C', 'D',
    };
    assert(len == sizeof(expected));
    assert(memcmp(buf, expected, sizeof(expected)) == 0);

    /* Negative temperature (-3.5 C -> -350 = 0xFEA2 -> A2 FE) and no battery */
    calendar_bthome_reading_t neg = {
        .packet_id = 12,
        .indoor_valid = true,
        .temp_tenths_c = -35,
        .humidity_percent = 50,
        .battery_valid = false,
        .battery_percent = 0,
        .battery_mv = 0,
    };
    len = calendar_bthome_build_adv_payload(&neg, "ESP-RLCD", buf, sizeof(buf));
    assert(len == 26);
    assert(buf[3] == 0x0C); /* 1(type)+2(uuid)+1(info)+2(pid)+3(temp)+3(hum) */
    assert(buf[10] == 0x02 && buf[11] == 0xA2 && buf[12] == 0xFE);
    assert(buf[13] == 0x03 && buf[14] == 0x88 && buf[15] == 0x13);
}

int main(void)
{
    test_sample_model_and_formatting();
    test_lunar_dates_match_known_calendar();
    test_status_text_only_appears_for_abnormal_or_notice_states();
    test_battery_18650_curve();
    test_sensor_calibration_parsing_and_application();
    test_bthome_v2_adv_payload_encoding();
    test_png_writer();
    puts("calendar_model tests passed");
    return 0;
}
