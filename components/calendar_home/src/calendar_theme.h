#pragma once

#include "lvgl.h"

typedef struct {
    lv_style_t screen;
    lv_style_t label_primary;
    lv_style_t label_secondary;
    lv_style_t divider;
} calendar_theme_t;

void calendar_theme_init(calendar_theme_t *theme);
