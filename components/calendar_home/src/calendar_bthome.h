#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef ESP_PLATFORM
#include "esp_err.h"
#endif

#ifdef __cplusplus
extern "C" {
#endif

#define CALENDAR_BTHOME_MAX_ADV_LEN 31
#define CALENDAR_BTHOME_DEFAULT_NAME "ESP-RLCD"

typedef struct {
    uint8_t packet_id;
    bool indoor_valid;
    int temp_tenths_c;
    int humidity_percent;
    bool battery_valid;
    int battery_percent;
    int battery_mv;
} calendar_bthome_reading_t;

/*
 * Builds a complete legacy BLE advertising payload (<= 31 bytes) containing:
 *   - Flags (0x01): LE General Discoverable, BR/EDR Not Supported (0x06)
 *   - Service Data 16-bit UUID (0x16): 0xFCD2, BTHome v2 unencrypted (0x40),
 *     object IDs in ascending order: 0x00 packet_id, 0x01 battery %,
 *     0x02 temperature (0.01 C, sint16 LE), 0x03 humidity (0.01 %, uint16 LE),
 *     0x0C voltage (0.001 V, uint16 LE)
 *   - Local Name (0x09 complete or 0x08 shortened if truncated to fit 31 bytes)
 *
 * Returns total byte length written to out_buf, or 0 on invalid arguments.
 */
size_t calendar_bthome_build_adv_payload(const calendar_bthome_reading_t *reading,
                                         const char *device_name,
                                         uint8_t *out_buf,
                                         size_t out_cap);

#ifdef ESP_PLATFORM
esp_err_t calendar_bthome_broadcast(const calendar_bthome_reading_t *reading,
                                    const char *device_name,
                                    int duration_ms);
#endif

#ifdef __cplusplus
}
#endif
