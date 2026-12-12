#include "calendar_model.h"

#include <ctype.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CALENDAR_LUNAR_START_YEAR 2024
#define CALENDAR_LUNAR_END_YEAR   2050
#define CALENDAR_LOW_BATTERY_PCT  15

/*
 * Exact Chinese lunar year table for 2024..2050 verified against ICU/CLDR.
 * Anchor: 2024-02-10 == Lunar 2024-01-01 (正月初一).
 *   bit 16:      leap month length (1 = 30 days, 0 = 29 days)
 *   bits 15..4:  months 1..12 length (bit 15 = month 1, 1 = 30 days, 0 = 29 days)
 *   bits 3..0:   leap month number (0 = none, 1..12)
 */
static const uint32_t s_lunar_info[] = {
    0x04b60, /* 2024 */
    0x0a6e6, /* 2025 */
    0x0a4e0, /* 2026 */
    0x0d260, /* 2027 */
    0x0ea65, /* 2028 */
    0x0d530, /* 2029 */
    0x05aa0, /* 2030 */
    0x076a3, /* 2031 */
    0x096d0, /* 2032 */
    0x04afb, /* 2033 */
    0x04ad0, /* 2034 */
    0x0a4d0, /* 2035 */
    0x1d0b6, /* 2036 */
    0x0d250, /* 2037 */
    0x0d520, /* 2038 */
    0x0dd45, /* 2039 */
    0x0b5a0, /* 2040 */
    0x056d0, /* 2041 */
    0x055b2, /* 2042 */
    0x049b0, /* 2043 */
    0x0a577, /* 2044 */
    0x0a4b0, /* 2045 */
    0x0aa50, /* 2046 */
    0x1b255, /* 2047 */
    0x06d20, /* 2048 */
    0x0ada0, /* 2049 */
    0x14b63, /* 2050 */
};

static const char *s_lunar_months[] = {
    "正月", "二月", "三月", "四月", "五月", "六月",
    "七月", "八月", "九月", "十月", "冬月", "腊月",
};

static const char *s_lunar_days[] = {
    "初一", "初二", "初三", "初四", "初五", "初六", "初七", "初八", "初九", "初十",
    "十一", "十二", "十三", "十四", "十五", "十六", "十七", "十八", "十九", "二十",
    "廿一", "廿二", "廿三", "廿四", "廿五", "廿六", "廿七", "廿八", "廿九", "三十",
};

static int64_t days_from_civil(int year, int month, int day)
{
    year -= (month <= 2) ? 1 : 0;
    int era = (year >= 0 ? year : year - 399) / 400;
    unsigned yoe = (unsigned)(year - era * 400);
    unsigned doy = (153u * (unsigned)(month + (month > 2 ? -3 : 9)) + 2u) / 5u + (unsigned)day - 1u;
    unsigned doe = yoe * 365u + yoe / 4u - yoe / 100u + doy;
    return (int64_t)era * 146097 + (int64_t)doe - 719468;
}

static int lunar_year_days(uint32_t info)
{
    int days = 0;
    for (int m = 1; m <= 12; m++) {
        days += (info & (0x10000u >> m)) ? 30 : 29;
    }
    if ((info & 0x0fu) != 0) {
        days += (info & 0x10000u) ? 30 : 29;
    }
    return days;
}

bool calendar_model_format_lunar(int year, int month, int day, char *buffer, size_t buffer_size)
{
    if (buffer == NULL || buffer_size == 0) {
        return false;
    }
    buffer[0] = '\0';

    if (year < CALENDAR_LUNAR_START_YEAR || year > CALENDAR_LUNAR_END_YEAR ||
        month < 1 || month > 12 || day < 1 || day > 31) {
        return false;
    }

    int64_t anchor = days_from_civil(2024, 2, 10);
    int64_t offset = days_from_civil(year, month, day) - anchor;
    if (offset < 0) {
        return false;
    }

    size_t year_count = sizeof(s_lunar_info) / sizeof(s_lunar_info[0]);
    size_t idx = 0;
    while (idx < year_count) {
        int yd = lunar_year_days(s_lunar_info[idx]);
        if (offset < yd) {
            break;
        }
        offset -= yd;
        idx++;
    }
    if (idx >= year_count) {
        return false;
    }

    uint32_t info = s_lunar_info[idx];
    int leap = (int)(info & 0x0fu);
    bool is_leap = false;
    int lunar_month = 1;
    while (lunar_month <= 12) {
        int month_days;
        if (leap > 0 && lunar_month == leap + 1 && !is_leap) {
            lunar_month--;
            is_leap = true;
            month_days = (info & 0x10000u) ? 30 : 29;
        } else {
            month_days = (info & (0x10000u >> lunar_month)) ? 30 : 29;
        }

        if (offset < month_days) {
            break;
        }
        offset -= month_days;
        if (is_leap && lunar_month == leap) {
            is_leap = false;
        }
        lunar_month++;
    }

    int lunar_day = (int)offset + 1;
    if (lunar_month < 1 || lunar_month > 12 || lunar_day < 1 || lunar_day > 30) {
        return false;
    }

    snprintf(buffer,
             buffer_size,
             "%s%s%s",
             is_leap ? "闰" : "",
             s_lunar_months[lunar_month - 1],
             s_lunar_days[lunar_day - 1]);
    return true;
}

calendar_model_t calendar_model_sample(void)
{
    calendar_model_t model = {
        .year = 2026,
        .month = 12,
        .day = 12,
        .hour = 19,
        .minute = 36,
        .temp_tenths_c = 264,
        .humidity_percent = 46,
        .battery_percent = 82,
        .battery_mv = 3980,
        .time_valid = true,
        .rtc_available = true,
        .rtc_fallback_used = false,
        .shtc3_available = true,
        .indoor_valid = true,
        .battery_valid = true,
        .low_battery = false,
        .wifi_configured = true,
        .wifi_connected = false,
        .weekday_text = "周六",
        .status_notice = NULL,
    };

    return model;
}

void calendar_model_format_temp(const calendar_model_t *model, char *buffer, size_t buffer_size)
{
    if (buffer == NULL || buffer_size == 0) {
        return;
    }

    if (model == NULL || !model->indoor_valid) {
        snprintf(buffer, buffer_size, "--.-°C");
        return;
    }

    int tenths = model->temp_tenths_c;
    bool negative = tenths < 0;
    int abs_tenths = negative ? -tenths : tenths;
    snprintf(buffer,
             buffer_size,
             "%s%d.%d°C",
             negative ? "-" : "",
             abs_tenths / 10,
             abs_tenths % 10);
}

void calendar_model_format_humidity(const calendar_model_t *model, char *buffer, size_t buffer_size)
{
    if (buffer == NULL || buffer_size == 0) {
        return;
    }

    if (model == NULL || !model->indoor_valid) {
        snprintf(buffer, buffer_size, "--%%");
        return;
    }

    int rh = model->humidity_percent;
    if (rh < 0) {
        rh = 0;
    } else if (rh > 100) {
        rh = 100;
    }
    snprintf(buffer, buffer_size, "%d%%", rh);
}

static void append_notice(char *buffer, size_t buffer_size, const char *part)
{
    if (part == NULL || part[0] == '\0' || buffer_size == 0) {
        return;
    }

    size_t len = strlen(buffer);
    if (len >= buffer_size - 1) {
        return;
    }
    if (len > 0) {
        snprintf(buffer + len, buffer_size - len, " · %s", part);
    } else {
        snprintf(buffer, buffer_size, "%s", part);
    }
}

void calendar_model_status_text(const calendar_model_t *model, char *buffer, size_t buffer_size)
{
    if (buffer == NULL || buffer_size == 0) {
        return;
    }
    buffer[0] = '\0';
    if (model == NULL) {
        return;
    }

    if (model->status_notice != NULL && model->status_notice[0] != '\0') {
        append_notice(buffer, buffer_size, model->status_notice);
    }
    if (!model->time_valid) {
        append_notice(buffer, buffer_size, "时间未同步");
    }
    if (!model->indoor_valid) {
        append_notice(buffer, buffer_size, "传感器异常");
    }
    if (model->battery_valid && (model->low_battery || model->battery_percent <= CALENDAR_LOW_BATTERY_PCT)) {
        append_notice(buffer, buffer_size, "电量低 请充电");
    }
}

int calendar_model_battery_percent_from_mv(int mv)
{
    /* Piecewise-linear discharge curve for single-cell 18650 Li-ion */
    static const struct {
        int mv;
        int pct;
    } curve[] = {
        {4150, 100},
        {4000, 85},
        {3850, 65},
        {3700, 40},
        {3550, 15},
        {3300, 5},
        {3100, 0},
    };

    if (mv >= curve[0].mv) {
        return 100;
    }
    size_t count = sizeof(curve) / sizeof(curve[0]);
    if (mv <= curve[count - 1].mv) {
        return 0;
    }

    for (size_t i = 0; i + 1 < count; i++) {
        if (mv >= curve[i + 1].mv) {
            int span_mv = curve[i].mv - curve[i + 1].mv;
            int span_pct = curve[i].pct - curve[i + 1].pct;
            int num = (mv - curve[i + 1].mv) * span_pct + span_mv / 2;
            return curve[i + 1].pct + num / span_mv;
        }
    }
    return 0;
}

bool calendar_model_parse_temp_offset_tenths(const char *text, int *out_tenths)
{
    if (out_tenths == NULL) {
        return false;
    }
    *out_tenths = 0;
    if (text == NULL) {
        return false;
    }

    while (*text && isspace((unsigned char)*text)) {
        text++;
    }
    if (*text == '\0') {
        return true;
    }

    bool negative = false;
    if (*text == '-') {
        negative = true;
        text++;
    } else if (*text == '+') {
        text++;
    }

    if (!isdigit((unsigned char)*text)) {
        return false;
    }

    int whole = 0;
    while (isdigit((unsigned char)*text)) {
        whole = whole * 10 + (*text - '0');
        if (whole > 100) {
            return false;
        }
        text++;
    }

    int frac = 0;
    if (*text == '.') {
        text++;
        if (!isdigit((unsigned char)*text)) {
            return false;
        }
        frac = *text - '0';
        text++;
        /* Optional extra fractional digit rounded to nearest tenth */
        if (isdigit((unsigned char)*text)) {
            if (*text >= '5') {
                frac++;
            }
            while (isdigit((unsigned char)*text)) {
                text++;
            }
        }
    }

    while (*text && isspace((unsigned char)*text)) {
        text++;
    }
    if (*text != '\0') {
        return false;
    }

    int total = whole * 10 + frac;
    if (negative) {
        total = -total;
    }
    if (total < -100 || total > 100) {
        return false;
    }

    *out_tenths = total;
    return true;
}

bool calendar_model_parse_humidity_offset(const char *text, int *out_offset)
{
    if (out_offset == NULL) {
        return false;
    }
    *out_offset = 0;
    if (text == NULL) {
        return false;
    }

    while (*text && isspace((unsigned char)*text)) {
        text++;
    }
    if (*text == '\0') {
        return true;
    }

    char *end = NULL;
    long value = strtol(text, &end, 10);
    if (end == text) {
        return false;
    }
    while (*end && isspace((unsigned char)*end)) {
        end++;
    }
    if (*end != '\0') {
        return false;
    }
    if (value < -25 || value > 25) {
        return false;
    }

    *out_offset = (int)value;
    return true;
}

static int round_float_to_int(float value)
{
    return (int)(value + (value >= 0.0f ? 0.5f : -0.5f));
}

void calendar_model_apply_sensor_calibration(float raw_temp_c,
                                             float raw_humidity_percent,
                                             int temp_offset_tenths,
                                             int humidity_offset_percent,
                                             int *out_temp_tenths_c,
                                             int *out_humidity_percent)
{
    if (out_temp_tenths_c != NULL) {
        *out_temp_tenths_c = round_float_to_int(raw_temp_c * 10.0f) + temp_offset_tenths;
    }
    if (out_humidity_percent != NULL) {
        int rh = round_float_to_int(raw_humidity_percent) + humidity_offset_percent;
        if (rh < 0) {
            rh = 0;
        } else if (rh > 100) {
            rh = 100;
        }
        *out_humidity_percent = rh;
    }
}
