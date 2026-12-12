#include "calendar_bthome.h"

#include <string.h>

#define BTHOME_AD_TYPE_FLAGS          0x01
#define BTHOME_AD_TYPE_SHORT_NAME     0x08
#define BTHOME_AD_TYPE_COMPLETE_NAME  0x09
#define BTHOME_AD_TYPE_SERVICE_DATA   0x16

#define BTHOME_FLAGS_LE_GENERAL_ONLY  0x06
#define BTHOME_UUID_LO                0xD2
#define BTHOME_UUID_HI                0xFC
#define BTHOME_V2_UNENCRYPTED         0x40

#define BTHOME_OBJ_PACKET_ID          0x00
#define BTHOME_OBJ_BATTERY_PCT        0x01
#define BTHOME_OBJ_TEMPERATURE_S16    0x02
#define BTHOME_OBJ_HUMIDITY_U16       0x03
#define BTHOME_OBJ_VOLTAGE_U16        0x0C

static int clamp_int(int value, int low, int high)
{
    if (value < low) {
        return low;
    }
    if (value > high) {
        return high;
    }
    return value;
}

size_t calendar_bthome_build_adv_payload(const calendar_bthome_reading_t *reading,
                                         const char *device_name,
                                         uint8_t *out_buf,
                                         size_t out_cap)
{
    if (reading == NULL || out_buf == NULL || out_cap < 10) {
        return 0;
    }

    size_t max_len = out_cap < CALENDAR_BTHOME_MAX_ADV_LEN ? out_cap : CALENDAR_BTHOME_MAX_ADV_LEN;
    size_t pos = 0;

    /* 1. Flags AD structure (3 bytes) */
    out_buf[pos++] = 2;
    out_buf[pos++] = BTHOME_AD_TYPE_FLAGS;
    out_buf[pos++] = BTHOME_FLAGS_LE_GENERAL_ONLY;

    /* 2. BTHome v2 Service Data AD structure (strictly ascending object IDs) */
    size_t svc_len_idx = pos++;
    out_buf[pos++] = BTHOME_AD_TYPE_SERVICE_DATA;
    out_buf[pos++] = BTHOME_UUID_LO;
    out_buf[pos++] = BTHOME_UUID_HI;
    out_buf[pos++] = BTHOME_V2_UNENCRYPTED;

    /* 0x00: Packet ID (uint8) */
    out_buf[pos++] = BTHOME_OBJ_PACKET_ID;
    out_buf[pos++] = reading->packet_id;

    /* 0x01: Battery percentage (uint8, 1%) */
    if (reading->battery_valid && pos + 2 <= max_len) {
        out_buf[pos++] = BTHOME_OBJ_BATTERY_PCT;
        out_buf[pos++] = (uint8_t)clamp_int(reading->battery_percent, 0, 100);
    }

    /* 0x02: Temperature (sint16 LE, 0.01 C) */
    if (reading->indoor_valid && pos + 3 <= max_len) {
        int32_t temp_centi = clamp_int(reading->temp_tenths_c * 10, -32768, 32767);
        uint16_t raw = (uint16_t)(int16_t)temp_centi;
        out_buf[pos++] = BTHOME_OBJ_TEMPERATURE_S16;
        out_buf[pos++] = (uint8_t)(raw & 0xFFu);
        out_buf[pos++] = (uint8_t)((raw >> 8) & 0xFFu);
    }

    /* 0x03: Humidity (uint16 LE, 0.01 %) */
    if (reading->indoor_valid && pos + 3 <= max_len) {
        uint16_t hum_centi = (uint16_t)(clamp_int(reading->humidity_percent, 0, 100) * 100);
        out_buf[pos++] = BTHOME_OBJ_HUMIDITY_U16;
        out_buf[pos++] = (uint8_t)(hum_centi & 0xFFu);
        out_buf[pos++] = (uint8_t)((hum_centi >> 8) & 0xFFu);
    }

    /* 0x0C: Battery Voltage (uint16 LE, 0.001 V = mV) */
    if (reading->battery_valid && reading->battery_mv > 0 && pos + 3 <= max_len) {
        uint16_t mv = (uint16_t)clamp_int(reading->battery_mv, 0, 65535);
        out_buf[pos++] = BTHOME_OBJ_VOLTAGE_U16;
        out_buf[pos++] = (uint8_t)(mv & 0xFFu);
        out_buf[pos++] = (uint8_t)((mv >> 8) & 0xFFu);
    }

    out_buf[svc_len_idx] = (uint8_t)(pos - svc_len_idx - 1);

    /* 3. Local Name AD structure (fits in remaining bytes of 31-byte legacy packet) */
    if (device_name != NULL && device_name[0] != '\0' && pos + 3 <= max_len) {
        size_t full_name_len = strlen(device_name);
        size_t avail_name_len = max_len - pos - 2;
        bool shortened = full_name_len > avail_name_len;
        size_t copy_len = shortened ? avail_name_len : full_name_len;

        out_buf[pos++] = (uint8_t)(copy_len + 1);
        out_buf[pos++] = shortened ? BTHOME_AD_TYPE_SHORT_NAME : BTHOME_AD_TYPE_COMPLETE_NAME;
        memcpy(&out_buf[pos], device_name, copy_len);
        pos += copy_len;
    }

    return pos;
}
