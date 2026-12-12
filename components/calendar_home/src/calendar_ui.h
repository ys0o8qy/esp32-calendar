#pragma once

#include <stdbool.h>

#include "calendar_model.h"
#include "lvgl.h"

typedef struct {
    lv_obj_t *screen;
    lv_obj_t *meta_label;
    lv_obj_t *battery_body;
    lv_obj_t *battery_fill;
    lv_obj_t *battery_cap;
    lv_obj_t *battery_label;
    lv_obj_t *date_label;
    lv_obj_t *time_label;
    lv_obj_t *divider_h;
    lv_obj_t *divider_v;
    lv_obj_t *temp_title;
    lv_obj_t *temp_value;
    lv_obj_t *hum_title;
    lv_obj_t *hum_value;
    lv_obj_t *notice_label;

    char last_meta[64];
    char last_battery[16];
    char last_date[64];
    char last_time[16];
    char last_temp[24];
    char last_hum[16];
    char last_notice[128];
    int last_battery_fill_w;
    bool initialized;
} calendar_ui_t;

void calendar_ui_create(calendar_ui_t *ui, const calendar_model_t *model);
void calendar_ui_update(calendar_ui_t *ui, const calendar_model_t *model);
