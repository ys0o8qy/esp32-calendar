#pragma once

#include <stdbool.h>

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

esp_err_t calendar_home_start(void);
esp_err_t calendar_home_set_sensor_calibration(int temp_offset_tenths, int humidity_offset_percent);
esp_err_t calendar_home_set_status_notice(const char *notice);
esp_err_t calendar_home_render_now(void);
esp_err_t calendar_home_broadcast_bthome(uint8_t packet_id);
esp_err_t calendar_home_prepare_deep_sleep(void);
bool calendar_home_has_valid_time(void);
int calendar_home_seconds_until_next_minute(void);

#ifdef __cplusplus
}
#endif
