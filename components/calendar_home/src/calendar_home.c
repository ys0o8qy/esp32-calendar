#include "calendar_home.h"

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "calendar_board_data.h"
#include "calendar_bthome.h"
#include "calendar_model.h"
#include "calendar_ui.h"
#include "display_arbiter.h"
#include "driver/gpio.h"
#include "esp_board_manager_includes.h"
#include "esp_check.h"
#include "esp_heap_caps.h"
#include "esp_lcd_panel_ops.h"
#include "esp_log.h"
#include "lua_lvgl_runtime.h"
#include "lvgl.h"
#include "wifi_manager.h"

static const char *TAG = "calendar_home";

#define CALENDAR_PA_CTRL_GPIO GPIO_NUM_46

typedef struct {
    esp_lcd_panel_handle_t panel;
    lv_display_t *display;
    void *draw_buf;
    size_t draw_buf_size;
    int width;
    int height;
    calendar_ui_t ui;
    int temp_offset_tenths;
    int humidity_offset_percent;
    char status_notice[96];
    bool last_time_valid;
    struct tm last_local_time;
    calendar_model_t last_model;
    uint32_t render_count;
    uint32_t frame_commit_count;
    bool started;
} calendar_home_state_t;

static calendar_home_state_t s_home;
static const char *WEEKDAYS[] = {"周日", "周一", "周二", "周三", "周四", "周五", "周六"};

static void calendar_home_flush_cb(lv_display_t *display, const lv_area_t *area, uint8_t *px_map)
{
    if (s_home.panel && display_arbiter_is_owner(DISPLAY_ARBITER_OWNER_CALENDAR)) {
        esp_err_t err = esp_lcd_panel_draw_bitmap(s_home.panel,
                                                  area->x1,
                                                  area->y1,
                                                  area->x2 + 1,
                                                  area->y2 + 1,
                                                  px_map);
        if (err != ESP_OK) {
            ESP_LOGE(TAG, "LCD flush failed: %s", esp_err_to_name(err));
        } else {
            s_home.frame_commit_count++;
        }
    }

    lv_display_flush_ready(display);
}

static esp_err_t calendar_home_load_board_display(void)
{
#if !CONFIG_ESP_BOARD_DEV_DISPLAY_LCD_SUPPORT
    return ESP_ERR_NOT_SUPPORTED;
#else
    void *lcd_handle = NULL;
    void *lcd_config = NULL;

    ESP_RETURN_ON_ERROR(esp_board_manager_get_device_handle(ESP_BOARD_DEVICE_NAME_DISPLAY_LCD, &lcd_handle),
                        TAG,
                        "get display handle failed");
    ESP_RETURN_ON_ERROR(esp_board_manager_get_device_config(ESP_BOARD_DEVICE_NAME_DISPLAY_LCD, &lcd_config),
                        TAG,
                        "get display config failed");

    dev_display_lcd_handles_t *lcd_handles = (dev_display_lcd_handles_t *)lcd_handle;
    dev_display_lcd_config_t *lcd_cfg = (dev_display_lcd_config_t *)lcd_config;

    ESP_RETURN_ON_FALSE(lcd_handles && lcd_cfg && lcd_handles->panel_handle,
                        ESP_ERR_INVALID_STATE,
                        TAG,
                        "display_lcd handle/config is NULL");

    s_home.panel = lcd_handles->panel_handle;
    s_home.width = lcd_cfg->lcd_width;
    s_home.height = lcd_cfg->lcd_height;
    return ESP_OK;
#endif
}

static calendar_model_t calendar_home_model_from_snapshot(const calendar_board_snapshot_t *snapshot)
{
    calendar_model_t model = calendar_model_sample();
    wifi_manager_status_t wifi_status = {0};

    wifi_manager_get_status(&wifi_status);

    model.year = snapshot->local_time.tm_year + 1900;
    model.month = snapshot->local_time.tm_mon + 1;
    model.day = snapshot->local_time.tm_mday;
    model.hour = snapshot->local_time.tm_hour;
    model.minute = snapshot->local_time.tm_min;
    model.time_valid = snapshot->time_valid;
    model.rtc_available = snapshot->rtc_available;
    model.rtc_fallback_used = snapshot->rtc_fallback_used;
    model.shtc3_available = snapshot->shtc3_available;
    model.indoor_valid = snapshot->indoor_valid;
    model.wifi_configured = wifi_status.sta_configured;
    model.wifi_connected = wifi_status.sta_connected;
    model.battery_valid = snapshot->battery_valid;
    model.battery_mv = snapshot->battery_mv;
    model.battery_percent = snapshot->battery_percent;
    model.low_battery = snapshot->battery_valid && (snapshot->battery_percent <= 15);
    model.weekday_text = snapshot->time_valid && snapshot->local_time.tm_wday >= 0 && snapshot->local_time.tm_wday <= 6
                         ? WEEKDAYS[snapshot->local_time.tm_wday]
                         : "";
    model.status_notice = s_home.status_notice[0] != '\0' ? s_home.status_notice : NULL;

    if (snapshot->indoor_valid) {
        calendar_model_apply_sensor_calibration(snapshot->temperature_c,
                                                snapshot->humidity_percent,
                                                s_home.temp_offset_tenths,
                                                s_home.humidity_offset_percent,
                                                &model.temp_tenths_c,
                                                &model.humidity_percent);
    } else {
        model.temp_tenths_c = 0;
        model.humidity_percent = 0;
    }

    return model;
}

static void calendar_home_owner_changed(display_arbiter_owner_t owner, void *user_ctx)
{
    (void)user_ctx;

    if (!s_home.started || owner != DISPLAY_ARBITER_OWNER_CALENDAR) {
        return;
    }

    if (lua_lvgl_lock() == ESP_OK) {
        lv_obj_invalidate(s_home.ui.screen);
        lv_refr_now(s_home.display);
        lua_lvgl_unlock();
    }
}

static esp_err_t calendar_home_create_lvgl_display(void)
{
#if LVGL_VERSION_MAJOR < 9
    return ESP_ERR_NOT_SUPPORTED;
#else
    ESP_RETURN_ON_ERROR(lua_lvgl_ensure_initialized(), TAG, "init LVGL failed");

    /* Full-screen single RGB565 buffer in PSRAM -> exactly 1 SPI frame commit per render */
    s_home.draw_buf_size = (size_t)s_home.width * (size_t)s_home.height * sizeof(lv_color_t);
    s_home.draw_buf = heap_caps_malloc(s_home.draw_buf_size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!s_home.draw_buf) {
        s_home.draw_buf = heap_caps_malloc(s_home.draw_buf_size, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    }
    ESP_RETURN_ON_FALSE(s_home.draw_buf != NULL, ESP_ERR_NO_MEM, TAG, "LVGL full draw buffer alloc failed");

    s_home.display = lv_display_create(s_home.width, s_home.height);
    ESP_RETURN_ON_FALSE(s_home.display != NULL, ESP_ERR_NO_MEM, TAG, "LVGL display create failed");

    lv_display_set_buffers(s_home.display,
                           s_home.draw_buf,
                           NULL,
                           (uint32_t)s_home.draw_buf_size,
                           LV_DISPLAY_RENDER_MODE_FULL);
    lv_display_set_flush_cb(s_home.display, calendar_home_flush_cb);
    lv_display_set_default(s_home.display);
    return ESP_OK;
#endif
}

esp_err_t calendar_home_set_sensor_calibration(int temp_offset_tenths, int humidity_offset_percent)
{
    s_home.temp_offset_tenths = temp_offset_tenths;
    s_home.humidity_offset_percent = humidity_offset_percent;
    return ESP_OK;
}

esp_err_t calendar_home_set_status_notice(const char *notice)
{
    if (notice == NULL || notice[0] == '\0') {
        s_home.status_notice[0] = '\0';
    } else {
        snprintf(s_home.status_notice, sizeof(s_home.status_notice), "%s", notice);
    }
    return ESP_OK;
}

esp_err_t calendar_home_render_now(void)
{
    ESP_RETURN_ON_FALSE(s_home.started, ESP_ERR_INVALID_STATE, TAG, "calendar_home not started");

    calendar_board_snapshot_t snapshot = {0};
    ESP_RETURN_ON_ERROR(calendar_board_data_read(&snapshot), TAG, "read board data failed");

    s_home.last_time_valid = snapshot.time_valid;
    s_home.last_local_time = snapshot.local_time;
    calendar_model_t model = calendar_home_model_from_snapshot(&snapshot);
    s_home.last_model = model;

    ESP_RETURN_ON_ERROR(lua_lvgl_lock(), TAG, "lock LVGL failed");
    calendar_ui_update(&s_home.ui, &model);
    lv_obj_invalidate(s_home.ui.screen);
    lv_refr_now(s_home.display);
    lua_lvgl_unlock();

    s_home.render_count++;

    char temp_str[24];
    char hum_str[16];
    char lunar_str[32] = "";
    calendar_model_format_temp(&model, temp_str, sizeof(temp_str));
    calendar_model_format_humidity(&model, hum_str, sizeof(hum_str));
    if (model.time_valid) {
        (void)calendar_model_format_lunar(model.year, model.month, model.day, lunar_str, sizeof(lunar_str));
    }

    ESP_LOGI(TAG,
             "Rendered #%lu (commits=%lu): %04d-%02d-%02d %02d:%02d:%02d (%s) T=%s RH=%s BAT=%d%%(%dmV)",
             (unsigned long)s_home.render_count,
             (unsigned long)s_home.frame_commit_count,
             model.year,
             model.month,
             model.day,
             model.hour,
             model.minute,
             snapshot.local_time.tm_sec,
             lunar_str[0] ? lunar_str : "unsynced",
             temp_str,
             hum_str,
             model.battery_valid ? model.battery_percent : -1,
             model.battery_valid ? model.battery_mv : 0);

    return ESP_OK;
}

esp_err_t calendar_home_broadcast_bthome(uint8_t packet_id)
{
#if CONFIG_CALENDAR_HOME_ENABLE_BTHOME_BLE
    ESP_RETURN_ON_FALSE(s_home.started, ESP_ERR_INVALID_STATE, TAG, "calendar_home not started");

    calendar_bthome_reading_t reading = {
        .packet_id = packet_id,
        .indoor_valid = s_home.last_model.indoor_valid,
        .temp_tenths_c = s_home.last_model.temp_tenths_c,
        .humidity_percent = s_home.last_model.humidity_percent,
        .battery_valid = s_home.last_model.battery_valid,
        .battery_percent = s_home.last_model.battery_percent,
        .battery_mv = s_home.last_model.battery_mv,
    };
    return calendar_bthome_broadcast(&reading,
                                     CALENDAR_BTHOME_DEFAULT_NAME,
                                     CONFIG_CALENDAR_HOME_BTHOME_DURATION_MS);
#else
    (void)packet_id;
    return ESP_ERR_NOT_SUPPORTED;
#endif
}

esp_err_t calendar_home_prepare_deep_sleep(void)
{
    /* Ensure audio power amplifier GPIO46 stays LOW with no pull-up leakage */
    gpio_config_t pa_cfg = {
        .pin_bit_mask = BIT64(CALENDAR_PA_CTRL_GPIO),
        .mode = GPIO_MODE_OUTPUT,
        .pull_up_en = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    (void)gpio_config(&pa_cfg);
    (void)gpio_set_level(CALENDAR_PA_CTRL_GPIO, 0);
    (void)gpio_hold_en(CALENDAR_PA_CTRL_GPIO);

    if (s_home.panel != NULL) {
        return esp_lcd_panel_disp_sleep(s_home.panel, true);
    }
    return ESP_OK;
}

bool calendar_home_has_valid_time(void)
{
    return s_home.last_time_valid;
}

int calendar_home_seconds_until_next_minute(void)
{
    if (!s_home.last_time_valid) {
        return 60;
    }

    time_t now = time(NULL);
    struct tm local_time = {0};
    if (localtime_r(&now, &local_time) != NULL && local_time.tm_year + 1900 >= 2024) {
        int remaining = 60 - local_time.tm_sec;
        return remaining < 1 ? 60 : remaining;
    }

    int remaining = 60 - s_home.last_local_time.tm_sec;
    return remaining < 1 ? 60 : remaining;
}

esp_err_t calendar_home_start(void)
{
    if (s_home.started) {
        return ESP_OK;
    }

    ESP_RETURN_ON_ERROR(calendar_home_load_board_display(), TAG, "load board display failed");
    ESP_RETURN_ON_ERROR(calendar_board_data_init(), TAG, "init board data failed");
    ESP_RETURN_ON_ERROR(calendar_home_create_lvgl_display(), TAG, "create LVGL display failed");

    calendar_board_snapshot_t snapshot = {0};
    ESP_RETURN_ON_ERROR(calendar_board_data_read(&snapshot), TAG, "read initial data failed");
    s_home.last_time_valid = snapshot.time_valid;
    s_home.last_local_time = snapshot.local_time;
    calendar_model_t model = calendar_home_model_from_snapshot(&snapshot);
    s_home.last_model = model;

    ESP_RETURN_ON_ERROR(display_arbiter_register_owner_changed_callback(calendar_home_owner_changed, NULL),
                        TAG,
                        "register display owner callback failed");
    ESP_RETURN_ON_ERROR(display_arbiter_acquire(DISPLAY_ARBITER_OWNER_CALENDAR), TAG, "acquire calendar display failed");

    ESP_RETURN_ON_ERROR(lua_lvgl_lock(), TAG, "lock LVGL failed");
    calendar_ui_create(&s_home.ui, &model);
    lv_refr_now(s_home.display);
    lua_lvgl_unlock();

    s_home.started = true;
    s_home.render_count = 1;

    char temp_str[24];
    char hum_str[16];
    char lunar_str[32] = "";
    calendar_model_format_temp(&model, temp_str, sizeof(temp_str));
    calendar_model_format_humidity(&model, hum_str, sizeof(hum_str));
    if (model.time_valid) {
        (void)calendar_model_format_lunar(model.year, model.month, model.day, lunar_str, sizeof(lunar_str));
    }
    ESP_LOGI(TAG,
             "Calendar home ready on %dx%d (commits=%lu): %04d-%02d-%02d %02d:%02d:%02d (%s) T=%s RH=%s BAT=%d%%(%dmV)",
             s_home.width,
             s_home.height,
             (unsigned long)s_home.frame_commit_count,
             model.year,
             model.month,
             model.day,
             model.hour,
             model.minute,
             snapshot.local_time.tm_sec,
             lunar_str[0] ? lunar_str : "unsynced",
             temp_str,
             hum_str,
             model.battery_valid ? model.battery_percent : -1,
             model.battery_valid ? model.battery_mv : 0);
    return ESP_OK;
}
