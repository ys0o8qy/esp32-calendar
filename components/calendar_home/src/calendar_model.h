#pragma once

#include <stdbool.h>
#include <stddef.h>

typedef struct {
    int year;
    int month;
    int day;
    int hour;
    int minute;
    int temp_tenths_c;
    int humidity_percent;
    int battery_percent;
    int battery_mv;
    bool time_valid;
    bool rtc_available;
    bool rtc_fallback_used;
    bool shtc3_available;
    bool indoor_valid;
    bool battery_valid;
    bool low_battery;
    bool wifi_configured;
    bool wifi_connected;
    const char *weekday_text;
    const char *status_notice;
} calendar_model_t;

calendar_model_t calendar_model_sample(void);
bool calendar_model_format_lunar(int year, int month, int day, char *buffer, size_t buffer_size);
void calendar_model_format_temp(const calendar_model_t *model, char *buffer, size_t buffer_size);
void calendar_model_format_humidity(const calendar_model_t *model, char *buffer, size_t buffer_size);
void calendar_model_status_text(const calendar_model_t *model, char *buffer, size_t buffer_size);
int calendar_model_battery_percent_from_mv(int mv);
bool calendar_model_parse_temp_offset_tenths(const char *text, int *out_tenths);
bool calendar_model_parse_humidity_offset(const char *text, int *out_offset);
void calendar_model_apply_sensor_calibration(float raw_temp_c,
                                             float raw_humidity_percent,
                                             int temp_offset_tenths,
                                             int humidity_offset_percent,
                                             int *out_temp_tenths_c,
                                             int *out_humidity_percent);
