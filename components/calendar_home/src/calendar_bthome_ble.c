#include "calendar_bthome.h"

#include <stdio.h>
#include <string.h>

#include "esp_check.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

#if CONFIG_BT_ENABLED && CONFIG_CALENDAR_HOME_ENABLE_BTHOME_BLE
#include "esp_bt.h"

static const char *TAG = "bthome_ble";

#define HCI_H4_CMD              0x01
#define HCI_H4_EVT              0x04
#define HCI_EVT_CMD_COMPLETE    0x0E

#define HCI_OP_RESET            0x0C03
#define HCI_OP_LE_SET_ADV_PARAM 0x2006
#define HCI_OP_LE_SET_ADV_DATA  0x2008
#define HCI_OP_LE_SET_ADV_EN    0x200A

#define HCI_ADV_NONCONN_IND     0x03
#define HCI_CMD_TIMEOUT_MS      200

static SemaphoreHandle_t s_cmd_sem;
static volatile uint16_t s_expected_opcode;
static volatile uint8_t s_last_status;

static void vhci_controller_ready_cb(void)
{
    /* No-op: commands are serialized via Command Complete semaphore */
}

static int vhci_host_rcv_pkt_cb(uint8_t *data, uint16_t len)
{
    if (data == NULL || len < 7) {
        return 0;
    }
    if (data[0] == HCI_H4_EVT && data[1] == HCI_EVT_CMD_COMPLETE) {
        uint16_t opcode = (uint16_t)data[4] | ((uint16_t)data[5] << 8);
        if (opcode == s_expected_opcode) {
            s_last_status = data[6];
            if (s_cmd_sem != NULL) {
                BaseType_t woken = pdFALSE;
                xSemaphoreGiveFromISR(s_cmd_sem, &woken);
                if (woken) {
                    portYIELD_FROM_ISR();
                }
            }
        }
    }
    return 0;
}

static const esp_vhci_host_callback_t s_vhci_cb = {
    .notify_host_send_available = vhci_controller_ready_cb,
    .notify_host_recv = vhci_host_rcv_pkt_cb,
};

static esp_err_t hci_send_and_wait(uint16_t opcode, const uint8_t *params, uint8_t param_len)
{
    uint8_t pkt[4 + 32];
    if (param_len > 32) {
        return ESP_ERR_INVALID_SIZE;
    }

    pkt[0] = HCI_H4_CMD;
    pkt[1] = (uint8_t)(opcode & 0xFFu);
    pkt[2] = (uint8_t)((opcode >> 8) & 0xFFu);
    pkt[3] = param_len;
    if (param_len > 0 && params != NULL) {
        memcpy(&pkt[4], params, param_len);
    }

    int tries = 0;
    while (!esp_vhci_host_check_send_available() && tries < 20) {
        vTaskDelay(pdMS_TO_TICKS(5));
        tries++;
    }
    if (!esp_vhci_host_check_send_available()) {
        return ESP_ERR_TIMEOUT;
    }

    (void)xSemaphoreTake(s_cmd_sem, 0);
    s_expected_opcode = opcode;
    s_last_status = 0xFF;
    esp_vhci_host_send_packet(pkt, (uint16_t)(4 + param_len));

    if (xSemaphoreTake(s_cmd_sem, pdMS_TO_TICKS(HCI_CMD_TIMEOUT_MS)) != pdTRUE) {
        ESP_LOGW(TAG, "HCI cmd 0x%04x timed out", opcode);
        return ESP_ERR_TIMEOUT;
    }
    if (s_last_status != 0x00) {
        ESP_LOGW(TAG, "HCI cmd 0x%04x failed with status 0x%02x", opcode, s_last_status);
        return ESP_FAIL;
    }
    return ESP_OK;
}

static esp_err_t hci_set_adv_params(uint16_t interval_min, uint16_t interval_max)
{
    uint8_t params[15] = {
        (uint8_t)(interval_min & 0xFFu),
        (uint8_t)((interval_min >> 8) & 0xFFu),
        (uint8_t)(interval_max & 0xFFu),
        (uint8_t)((interval_max >> 8) & 0xFFu),
        HCI_ADV_NONCONN_IND, /* Non-connectable undirected broadcast (TX only) */
        0x00,                /* Own address type: Public */
        0x00,                /* Peer address type */
        0, 0, 0, 0, 0, 0,    /* Peer address */
        0x07,                /* Channels 37, 38, 39 */
        0x00,                /* Filter policy */
    };
    return hci_send_and_wait(HCI_OP_LE_SET_ADV_PARAM, params, sizeof(params));
}

esp_err_t calendar_bthome_broadcast(const calendar_bthome_reading_t *reading,
                                    const char *device_name,
                                    int duration_ms)
{
    ESP_RETURN_ON_FALSE(reading != NULL, ESP_ERR_INVALID_ARG, TAG, "reading is NULL");
    if (duration_ms < 100) {
        duration_ms = 100;
    }

    uint8_t adv_payload[CALENDAR_BTHOME_MAX_ADV_LEN];
    size_t adv_len = calendar_bthome_build_adv_payload(
        reading,
        device_name != NULL ? device_name : CALENDAR_BTHOME_DEFAULT_NAME,
        adv_payload,
        sizeof(adv_payload));
    ESP_RETURN_ON_FALSE(adv_len > 0, ESP_ERR_INVALID_ARG, TAG, "failed to encode BTHome v2 payload");

    int64_t start_us = esp_timer_get_time();
    esp_err_t ret = ESP_OK;
    bool ctrl_inited = false;
    bool ctrl_enabled = false;
    bool adv_started = false;

    if (s_cmd_sem == NULL) {
        s_cmd_sem = xSemaphoreCreateBinary();
        ESP_RETURN_ON_FALSE(s_cmd_sem != NULL, ESP_ERR_NO_MEM, TAG, "sem alloc failed");
    }

    esp_bt_controller_config_t bt_cfg = BT_CONTROLLER_INIT_CONFIG_DEFAULT();
    ret = esp_bt_controller_init(&bt_cfg);
    ESP_GOTO_ON_ERROR(ret, cleanup, TAG, "bt controller init failed");
    ctrl_inited = true;

    ret = esp_bt_controller_enable(ESP_BT_MODE_BLE);
    ESP_GOTO_ON_ERROR(ret, cleanup, TAG, "bt controller enable failed");
    ctrl_enabled = true;

    ret = esp_vhci_host_register_callback(&s_vhci_cb);
    ESP_GOTO_ON_ERROR(ret, cleanup, TAG, "vhci callback register failed");

    ret = hci_send_and_wait(HCI_OP_RESET, NULL, 0);
    ESP_GOTO_ON_ERROR(ret, cleanup, TAG, "HCI reset failed");

    /* 40..50 ms interval (0x0040..0x0050); fallback to 100ms if controller requires it */
    ret = hci_set_adv_params(0x0040, 0x0050);
    if (ret != ESP_OK) {
        ret = hci_set_adv_params(0x00A0, 0x00B0);
        ESP_GOTO_ON_ERROR(ret, cleanup, TAG, "HCI set adv params failed");
    }

    uint8_t adv_data_param[32] = {0};
    adv_data_param[0] = (uint8_t)adv_len;
    memcpy(&adv_data_param[1], adv_payload, adv_len);
    ret = hci_send_and_wait(HCI_OP_LE_SET_ADV_DATA, adv_data_param, sizeof(adv_data_param));
    ESP_GOTO_ON_ERROR(ret, cleanup, TAG, "HCI set adv data failed");

    uint8_t enable = 1;
    ret = hci_send_and_wait(HCI_OP_LE_SET_ADV_EN, &enable, 1);
    ESP_GOTO_ON_ERROR(ret, cleanup, TAG, "HCI adv enable failed");
    adv_started = true;

    vTaskDelay(pdMS_TO_TICKS(duration_ms));

    uint8_t disable = 0;
    (void)hci_send_and_wait(HCI_OP_LE_SET_ADV_EN, &disable, 1);
    adv_started = false;

    char hex[CALENDAR_BTHOME_MAX_ADV_LEN * 2 + 1];
    for (size_t i = 0; i < adv_len; i++) {
        snprintf(&hex[i * 2], 3, "%02X", adv_payload[i]);
    }
    hex[adv_len * 2] = '\0';
    int64_t elapsed_ms = (esp_timer_get_time() - start_us) / 1000LL;
    ESP_LOGI(TAG,
             "BTHome v2 broadcast ok: pid=%u len=%u elapsed=%lldms payload=%s",
             (unsigned)reading->packet_id,
             (unsigned)adv_len,
             (long long)elapsed_ms,
             hex);

cleanup:
    if (adv_started) {
        uint8_t disable = 0;
        (void)hci_send_and_wait(HCI_OP_LE_SET_ADV_EN, &disable, 1);
    }
    if (ctrl_enabled) {
        (void)esp_bt_controller_disable();
    }
    if (ctrl_inited) {
        (void)esp_bt_controller_deinit();
    }
    return ret;
}

#else

esp_err_t calendar_bthome_broadcast(const calendar_bthome_reading_t *reading,
                                    const char *device_name,
                                    int duration_ms)
{
    (void)reading;
    (void)device_name;
    (void)duration_ms;
    return ESP_ERR_NOT_SUPPORTED;
}

#endif
