/*
 * SPDX-FileCopyrightText: 2026 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Apache-2.0
 */
#include "app_config.h"
#include "app_fs.h"
#include "calendar_board_data.h"
#include "calendar_home.h"
#include "calendar_model.h"
#include "captive_dns.h"
#include "cmd_wifi.h"
#include "driver/gpio.h"
#include "driver/rtc_io.h"
#include "edge_agent_version.h"
#include "esp_board_manager_includes.h"
#include "esp_check.h"
#include "esp_err.h"
#include "esp_log.h"
#include "esp_pm.h"
#include "esp_sleep.h"
#include "esp_sntp.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "http_server.h"
#include "nvs_flash.h"
#include "wifi_manager.h"

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static const char *TAG = "app";

#define APP_KEY_BUTTON_GPIO         GPIO_NUM_18
#define APP_PA_CTRL_GPIO            GPIO_NUM_46
#define APP_RTC_STATE_MAGIC         0xCA1E0003u
#define APP_WIFI_WAIT_MS            15000
#define APP_SNTP_WAIT_MS            10000
#define APP_NTP_RETRY_BACKOFF_SEC   3600

typedef struct {
    uint32_t magic;
    int64_t last_ntp_sync_epoch;
    int64_t last_ntp_attempt_epoch;
    int64_t last_bthome_epoch;
    uint32_t wake_count;
    uint8_t bthome_packet_id;
} app_rtc_sleep_state_t;

static RTC_DATA_ATTR app_rtc_sleep_state_t s_rtc_state;

static app_config_t *s_config;
static volatile bool s_config_dirty;

static void app_apply_sensor_calibration_from_config(const app_config_t *config)
{
    int temp_off = 0;
    int hum_off = 0;

    if (config != NULL) {
        if (!calendar_model_parse_temp_offset_tenths(config->sensor_temp_offset, &temp_off)) {
            ESP_LOGW(TAG, "Invalid sensor_temp_offset '%s', using 0.0", config->sensor_temp_offset);
            temp_off = 0;
        }
        if (!calendar_model_parse_humidity_offset(config->sensor_humidity_offset, &hum_off)) {
            ESP_LOGW(TAG, "Invalid sensor_humidity_offset '%s', using 0", config->sensor_humidity_offset);
            hum_off = 0;
        }
    }
    (void)calendar_home_set_sensor_calibration(temp_off, hum_off);
}

static void app_disable_audio_pa(void)
{
    gpio_hold_dis(APP_PA_CTRL_GPIO);
    gpio_config_t pa_cfg = {
        .pin_bit_mask = BIT64(APP_PA_CTRL_GPIO),
        .mode = GPIO_MODE_OUTPUT,
        .pull_up_en = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    (void)gpio_config(&pa_cfg);
    (void)gpio_set_level(APP_PA_CTRL_GPIO, 0);
}

static void app_configure_cpu_power(void)
{
#if CONFIG_PM_ENABLE
    esp_pm_config_t pm_cfg = {
        .max_freq_mhz = CONFIG_ESP_DEFAULT_CPU_FREQ_MHZ,
        .min_freq_mhz = 80,
        .light_sleep_enable = false,
    };
    if (pm_cfg.max_freq_mhz < pm_cfg.min_freq_mhz) {
        pm_cfg.min_freq_mhz = pm_cfg.max_freq_mhz;
    }
    esp_err_t err = esp_pm_configure(&pm_cfg);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "CPU PM configure failed: %s", esp_err_to_name(err));
    }
#endif
}

static esp_err_t init_nvs(void)
{
    esp_err_t err = nvs_flash_init();
    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        err = nvs_flash_init();
    }
    return err;
}

static esp_err_t init_timezone(const char *timezone)
{
    esp_err_t ret = ESP_OK;

    ESP_GOTO_ON_FALSE(timezone && timezone[0] != '\0', ESP_ERR_INVALID_ARG, tz_default, TAG,
                      "Timezone is empty.");
    ESP_GOTO_ON_FALSE(setenv("TZ", timezone, 1) == 0, ESP_FAIL, tz_default, TAG,
                      "Failed to set TZ env");
    tzset();
    ESP_LOGI(TAG, "Timezone set to %s", timezone);
    return ESP_OK;

tz_default:
    assert(setenv("TZ", "CST-8", 1) == 0);
    tzset();
    ESP_LOGI(TAG, "Timezone set to default: CST-8");
    return ret;
}

static esp_err_t main_load_config(app_config_t *config)
{
    return app_config_load(config);
}

static esp_err_t main_save_config(const app_config_t *config)
{
    ESP_RETURN_ON_FALSE(config, ESP_ERR_INVALID_ARG, TAG, "config is NULL");
    ESP_RETURN_ON_ERROR(app_config_validate_wifi(config, NULL), TAG, "Invalid Wi-Fi config");

    esp_err_t err = app_config_save(config);
    if (err != ESP_OK) {
        return err;
    }

    if (s_config != NULL) {
        *s_config = *config;
    }
    init_timezone(app_config_get_timezone(config));
    app_apply_sensor_calibration_from_config(config);
    s_config_dirty = true;
    return ESP_OK;
}

static esp_err_t main_get_wifi_status(http_server_wifi_status_t *status)
{
    ESP_RETURN_ON_FALSE(status, ESP_ERR_INVALID_ARG, TAG, "status is NULL");

    wifi_manager_status_t wifi_status = {0};
    wifi_manager_get_status(&wifi_status);
    status->wifi_connected = wifi_status.sta_connected;
    status->ip = wifi_status.sta_ip;
    status->ap_active = wifi_status.ap_active;
    status->ap_ssid = wifi_status.ap_ssid;
    status->ap_ip = wifi_status.ap_ip;
    status->wifi_mode = wifi_status.mode;
    return ESP_OK;
}

static void main_restart_task(void *arg)
{
    (void)arg;
    vTaskDelay(pdMS_TO_TICKS(500));
    esp_restart();
}

static esp_err_t main_restart_device(void)
{
    BaseType_t ok = xTaskCreate(main_restart_task, "http_restart", 2048, NULL, 5, NULL);
    ESP_RETURN_ON_FALSE(ok == pdPASS, ESP_ERR_NO_MEM, TAG, "Failed to create restart task");
    return ESP_OK;
}

static bool app_run_sntp_sync(int timeout_ms)
{
    if (esp_sntp_enabled()) {
        esp_sntp_stop();
    }
    esp_sntp_setoperatingmode(ESP_SNTP_OPMODE_POLL);
    esp_sntp_setservername(0, "ntp.aliyun.com");
    esp_sntp_setservername(1, "pool.ntp.org");
    esp_sntp_init();

    int waited = 0;
    bool synced = false;
    while (waited < timeout_ms) {
        if (sntp_get_sync_status() == SNTP_SYNC_STATUS_COMPLETED) {
            synced = true;
            break;
        }
        vTaskDelay(pdMS_TO_TICKS(200));
        waited += 200;
    }
    esp_sntp_stop();

    if (synced) {
        esp_err_t rtc_err = calendar_board_data_sync_rtc_from_system_time();
        if (rtc_err != ESP_OK) {
            ESP_LOGW(TAG, "PCF85063 sync after SNTP failed: %s", esp_err_to_name(rtc_err));
        } else {
            ESP_LOGI(TAG, "SNTP synced and written to PCF85063 RTC");
        }
        s_rtc_state.last_ntp_sync_epoch = (int64_t)time(NULL);
        s_rtc_state.last_ntp_attempt_epoch = s_rtc_state.last_ntp_sync_epoch;
        return true;
    }

    ESP_LOGW(TAG, "SNTP sync timed out after %d ms", timeout_ms);
    s_rtc_state.last_ntp_attempt_epoch = (int64_t)time(NULL);
    return false;
}

static void app_stop_wifi_cleanly(void)
{
    (void)esp_wifi_disconnect();
    (void)esp_wifi_stop();
    (void)esp_wifi_deinit();
}

static void app_run_quick_ntp_sync(void)
{
    ESP_LOGI(TAG, "Starting quick Wi-Fi NTP sync (ssid=%s)", s_config->wifi_ssid);
    if (wifi_manager_init() != ESP_OK) {
        ESP_LOGW(TAG, "wifi_manager_init failed");
        s_rtc_state.last_ntp_attempt_epoch = (int64_t)time(NULL);
        return;
    }

    esp_err_t err = wifi_manager_start(&(wifi_manager_config_t) {
        .sta_ssid = s_config->wifi_ssid,
        .sta_password = s_config->wifi_password,
        .ap_ssid = s_config->ap_ssid[0] ? s_config->ap_ssid : NULL,
        .ap_password = s_config->ap_password[0] ? s_config->ap_password : NULL,
        .ap_behavior = "close_on_sta",
    });
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "wifi_manager_start failed: %s", esp_err_to_name(err));
        s_rtc_state.last_ntp_attempt_epoch = (int64_t)time(NULL);
        app_stop_wifi_cleanly();
        return;
    }
    (void)esp_wifi_set_ps(WIFI_PS_MIN_MODEM);

    if (wifi_manager_wait_connected(APP_WIFI_WAIT_MS) == ESP_OK) {
        if (app_run_sntp_sync(APP_SNTP_WAIT_MS)) {
            (void)calendar_home_render_now();
        }
    } else {
        ESP_LOGW(TAG, "Wi-Fi STA connect timed out during quick NTP sync");
        s_rtc_state.last_ntp_attempt_epoch = (int64_t)time(NULL);
    }

    app_stop_wifi_cleanly();
}

static void app_configure_key_button_input(void)
{
    rtc_gpio_deinit(APP_KEY_BUTTON_GPIO);
    gpio_config_t btn_cfg = {
        .pin_bit_mask = BIT64(APP_KEY_BUTTON_GPIO),
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_ENABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    (void)gpio_config(&btn_cfg);
}

static void app_run_online_config_mode(void)
{
    ESP_LOGI(TAG, "Entering online config mode (timeout=%ds)", CONFIG_CALENDAR_HOME_CONFIG_TIMEOUT_SEC);
    app_configure_key_button_input();

    if (app_fs_init() != ESP_OK) {
        ESP_LOGW(TAG, "app_fs_init failed; continuing with embedded WebUI");
    }

    if (wifi_manager_init() != ESP_OK) {
        ESP_LOGE(TAG, "wifi_manager_init failed in online config mode");
        return;
    }

    (void)http_server_init(&(http_server_config_t) {
        .storage_base_path = app_fs_storage_base_path(),
        .services = {
            .load_config = main_load_config,
            .save_config = main_save_config,
            .get_wifi_status = main_get_wifi_status,
            .restart_device = main_restart_device,
        },
    });

    esp_err_t wifi_err = wifi_manager_start(&(wifi_manager_config_t) {
        .sta_ssid = s_config->wifi_ssid,
        .sta_password = s_config->wifi_password,
        .ap_ssid = s_config->ap_ssid[0] ? s_config->ap_ssid : NULL,
        .ap_password = s_config->ap_password[0] ? s_config->ap_password : NULL,
        .ap_behavior = "close_on_sta",
    });
    if (wifi_err != ESP_OK) {
        ESP_LOGE(TAG, "wifi_manager_start failed: %s", esp_err_to_name(wifi_err));
        app_stop_wifi_cleanly();
        return;
    }
    (void)esp_wifi_set_ps(WIFI_PS_MIN_MODEM);
    (void)http_server_start();
    (void)captive_dns_start(&(captive_dns_config_t) {
        .ap_netif = wifi_manager_get_ap_netif(),
        .configure_dhcp_dns = true,
    });
    register_wifi_command();

    if (s_config->wifi_ssid[0] != '\0' && wifi_manager_wait_connected(APP_WIFI_WAIT_MS) == ESP_OK) {
        (void)app_run_sntp_sync(APP_SNTP_WAIT_MS);
    }

    wifi_manager_status_t status = {0};
    wifi_manager_get_status(&status);
    char notice[96];
    if (status.sta_connected && status.sta_ip && status.sta_ip[0] != '\0') {
        snprintf(notice, sizeof(notice), "配置 · %s", status.sta_ip);
        ESP_LOGI(TAG, "Config WebUI ready: http://%s/", status.sta_ip);
    } else if (status.ap_active && status.ap_ssid && status.ap_ssid[0] != '\0') {
        snprintf(notice, sizeof(notice), "配网 · %s", status.ap_ssid);
        ESP_LOGW(TAG, "Provisioning portal: SSID=\"%s\" URL=http://%s/", status.ap_ssid, status.ap_ip);
    } else {
        snprintf(notice, sizeof(notice), "配置模式");
    }
    (void)calendar_home_set_status_notice(notice);
    (void)calendar_home_render_now();

    /* Wait for KEY release first so wakeup press does not immediately exit config mode */
    while (gpio_get_level(APP_KEY_BUTTON_GPIO) == 0) {
        vTaskDelay(pdMS_TO_TICKS(50));
    }

    int64_t deadline_us = esp_timer_get_time() + (int64_t)CONFIG_CALENDAR_HOME_CONFIG_TIMEOUT_SEC * 1000000LL;
    int last_minute = -1;
    while (esp_timer_get_time() < deadline_us) {
        if (s_config_dirty) {
            s_config_dirty = false;
            (void)calendar_home_render_now();
            deadline_us = esp_timer_get_time() + (int64_t)CONFIG_CALENDAR_HOME_CONFIG_TIMEOUT_SEC * 1000000LL;
        }

        if (gpio_get_level(APP_KEY_BUTTON_GPIO) == 0) {
            vTaskDelay(pdMS_TO_TICKS(60));
            if (gpio_get_level(APP_KEY_BUTTON_GPIO) == 0) {
                ESP_LOGI(TAG, "KEY pressed, exiting online config mode");
                while (gpio_get_level(APP_KEY_BUTTON_GPIO) == 0) {
                    vTaskDelay(pdMS_TO_TICKS(30));
                }
                break;
            }
        }

        time_t now = time(NULL);
        struct tm tm_now = {0};
        if (localtime_r(&now, &tm_now) != NULL && tm_now.tm_year + 1900 >= 2024) {
            if (last_minute != -1 && tm_now.tm_min != last_minute) {
                (void)calendar_home_render_now();
            }
            last_minute = tm_now.tm_min;
        }

        vTaskDelay(pdMS_TO_TICKS(200));
    }

    (void)calendar_home_set_status_notice(NULL);
    (void)calendar_home_render_now();
    (void)http_server_stop();
    app_stop_wifi_cleanly();
}

static void app_enter_deep_sleep(int64_t boot_us, bool cold_boot)
{
    int sleep_sec = calendar_home_seconds_until_next_minute();
    uint64_t sleep_us = (uint64_t)sleep_sec * 1000000ULL + 150000ULL;
    int64_t active_ms = (esp_timer_get_time() - boot_us) / 1000LL;

    ESP_LOGI(TAG,
             "Deep sleep: wake=#%lu active=%lldms next_wake=%ds (KEY GPIO%d wakes config)",
             (unsigned long)s_rtc_state.wake_count,
             (long long)active_ms,
             sleep_sec,
             (int)APP_KEY_BUTTON_GPIO);

    /* Brief flush delay on cold boot so USB Serial/JTAG captures diagnostics cleanly */
    vTaskDelay(pdMS_TO_TICKS(cold_boot ? 1200 : 80));

    (void)calendar_home_prepare_deep_sleep();

    /* Configure KEY button (GPIO18, active LOW) as EXT0 wakeup */
    rtc_gpio_init(APP_KEY_BUTTON_GPIO);
    rtc_gpio_set_direction(APP_KEY_BUTTON_GPIO, RTC_GPIO_MODE_INPUT_ONLY);
    rtc_gpio_pullup_en(APP_KEY_BUTTON_GPIO);
    rtc_gpio_pulldown_dis(APP_KEY_BUTTON_GPIO);
    esp_err_t ext0_err = esp_sleep_enable_ext0_wakeup(APP_KEY_BUTTON_GPIO, 0);
    if (ext0_err != ESP_OK) {
        ESP_LOGW(TAG, "EXT0 wakeup setup failed: %s", esp_err_to_name(ext0_err));
    }

    ESP_ERROR_CHECK(esp_sleep_enable_timer_wakeup(sleep_us));
    esp_deep_sleep_start();
}

void app_main(void)
{
    int64_t boot_us = esp_timer_get_time();
    esp_sleep_wakeup_cause_t wakeup_cause = esp_sleep_get_wakeup_cause();
    bool cold_boot = (wakeup_cause == ESP_SLEEP_WAKEUP_UNDEFINED);
    bool key_wake = (wakeup_cause == ESP_SLEEP_WAKEUP_EXT0);

    if (s_rtc_state.magic != APP_RTC_STATE_MAGIC) {
        memset(&s_rtc_state, 0, sizeof(s_rtc_state));
        s_rtc_state.magic = APP_RTC_STATE_MAGIC;
    }
    s_rtc_state.wake_count++;

    esp_log_level_set("esp-x509-crt-bundle", ESP_LOG_WARN);
    esp_log_level_set("http_reuse", ESP_LOG_WARN);

    app_disable_audio_pa();
    app_configure_cpu_power();

    ESP_LOGI(TAG,
             "Boot #%lu (cause=%d, version=%s)",
             (unsigned long)s_rtc_state.wake_count,
             (int)wakeup_cause,
             edge_agent_get_version());

    s_config = calloc(1, sizeof(*s_config));
    ESP_ERROR_CHECK(s_config != NULL ? ESP_OK : ESP_ERR_NO_MEM);
    ESP_ERROR_CHECK(init_nvs());
    ESP_ERROR_CHECK(app_config_init());
    ESP_ERROR_CHECK(app_config_load(s_config));
    init_timezone(app_config_get_timezone(s_config));
    app_apply_sensor_calibration_from_config(s_config);

    ESP_ERROR_CHECK(esp_board_manager_init());
    ESP_ERROR_CHECK(calendar_home_start());

#if CONFIG_CALENDAR_HOME_DEEP_SLEEP
    bool time_valid = calendar_home_has_valid_time();
    bool wifi_configured = (s_config->wifi_ssid[0] != '\0');
    int64_t now_epoch = (int64_t)time(NULL);
    bool ntp_due = (!time_valid) ||
                   (s_rtc_state.last_ntp_sync_epoch <= 0) ||
                   (now_epoch - s_rtc_state.last_ntp_sync_epoch >= CONFIG_CALENDAR_HOME_NTP_SYNC_INTERVAL_SEC);
    bool retry_allowed = (s_rtc_state.last_ntp_attempt_epoch <= 0) ||
                         (now_epoch - s_rtc_state.last_ntp_attempt_epoch >= APP_NTP_RETRY_BACKOFF_SEC) ||
                         cold_boot;

    if (key_wake || (!time_valid && !wifi_configured)) {
        app_run_online_config_mode();
    } else if (wifi_configured && ntp_due && retry_allowed) {
        app_run_quick_ntp_sync();
    }

#if CONFIG_CALENDAR_HOME_ENABLE_BTHOME_BLE
    int64_t bthome_now = (int64_t)time(NULL);
    int64_t bthome_interval_sec = (int64_t)CONFIG_CALENDAR_HOME_BTHOME_INTERVAL_MIN * 60LL;
    bool bthome_due = cold_boot ||
                      key_wake ||
                      (s_rtc_state.last_bthome_epoch <= 0) ||
                      (calendar_home_has_valid_time()
                           ? (bthome_now - s_rtc_state.last_bthome_epoch >= bthome_interval_sec - 10)
                           : ((s_rtc_state.wake_count % (uint32_t)CONFIG_CALENDAR_HOME_BTHOME_INTERVAL_MIN) == 1));
    if (bthome_due) {
        esp_err_t ble_err = calendar_home_broadcast_bthome(s_rtc_state.bthome_packet_id);
        if (ble_err == ESP_OK) {
            s_rtc_state.bthome_packet_id++;
            s_rtc_state.last_bthome_epoch = bthome_now;
        } else {
            ESP_LOGW(TAG, "BTHome BLE broadcast failed: %s", esp_err_to_name(ble_err));
        }
    }
#endif

    free(s_config);
    s_config = NULL;
    app_enter_deep_sleep(boot_us, cold_boot);
#else
    app_run_online_config_mode();
    free(s_config);
    s_config = NULL;
#endif
}
