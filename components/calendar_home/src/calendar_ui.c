#include "calendar_ui.h"

#include <stdbool.h>
#include <stdio.h>
#include <string.h>

#include "calendar_font_zh.h"
#include "calendar_theme.h"

#define CALENDAR_SCREEN_W      400
#define CALENDAR_SCREEN_H      300
#define CALENDAR_MARGIN_X      16
#define CALENDAR_CONTENT_W     (CALENDAR_SCREEN_W - 2 * CALENDAR_MARGIN_X)

#define CALENDAR_BAT_BODY_X    338
#define CALENDAR_BAT_BODY_Y    14
#define CALENDAR_BAT_BODY_W    20
#define CALENDAR_BAT_BODY_H    10
#define CALENDAR_BAT_FILL_MAXW 16

static calendar_theme_t g_theme;
static bool g_theme_initialized;

static void ensure_theme(void)
{
    if (!g_theme_initialized) {
        calendar_theme_init(&g_theme);
        g_theme_initialized = true;
    }
}

static void load_screen(lv_obj_t *screen)
{
#if LVGL_VERSION_MAJOR >= 9
    lv_screen_load(screen);
#else
    lv_scr_load(screen);
#endif
}

static void set_flag_hidden(lv_obj_t *obj, bool hidden)
{
    if (hidden) {
        lv_obj_add_flag(obj, LV_OBJ_FLAG_HIDDEN);
    } else {
        lv_obj_clear_flag(obj, LV_OBJ_FLAG_HIDDEN);
    }
}

static void update_label_if_changed(lv_obj_t *label, char *cache, size_t cache_size, const char *text)
{
    if (text == NULL) {
        text = "";
    }
    if (strcmp(cache, text) == 0) {
        return;
    }
    snprintf(cache, cache_size, "%s", text);
    lv_label_set_text(label, cache);
}

static lv_obj_t *create_label_box(lv_obj_t *parent,
                                  int x,
                                  int y,
                                  int w,
                                  int h,
                                  lv_text_align_t align,
                                  const lv_font_t *font)
{
    lv_obj_t *label = lv_label_create(parent);
    lv_obj_set_pos(label, x, y);
    lv_obj_set_size(label, w, h);
    lv_label_set_long_mode(label, LV_LABEL_LONG_CLIP);
    lv_obj_set_style_text_align(label, align, 0);
    lv_obj_set_style_text_color(label, lv_color_hex(0x171717), 0);
    if (font != NULL) {
        lv_obj_set_style_text_font(label, font, 0);
    }
    lv_label_set_text(label, "");
    return label;
}

static lv_obj_t *create_divider(lv_obj_t *parent, int x, int y, int w, int h)
{
    lv_obj_t *line = lv_obj_create(parent);
    lv_obj_remove_style_all(line);
    lv_obj_add_style(line, &g_theme.divider, 0);
    lv_obj_set_pos(line, x, y);
    lv_obj_set_size(line, w, h);
    return line;
}

static void create_battery_indicator(calendar_ui_t *ui)
{
    ui->battery_body = lv_obj_create(ui->screen);
    lv_obj_remove_style_all(ui->battery_body);
    lv_obj_set_pos(ui->battery_body, CALENDAR_BAT_BODY_X, CALENDAR_BAT_BODY_Y);
    lv_obj_set_size(ui->battery_body, CALENDAR_BAT_BODY_W, CALENDAR_BAT_BODY_H);
    lv_obj_set_style_bg_color(ui->battery_body, lv_color_hex(0xffffff), 0);
    lv_obj_set_style_bg_opa(ui->battery_body, LV_OPA_COVER, 0);
    lv_obj_set_style_border_color(ui->battery_body, lv_color_hex(0x171717), 0);
    lv_obj_set_style_border_width(ui->battery_body, 1, 0);
    lv_obj_set_style_radius(ui->battery_body, 1, 0);
    lv_obj_set_style_pad_all(ui->battery_body, 0, 0);

    ui->battery_fill = lv_obj_create(ui->battery_body);
    lv_obj_remove_style_all(ui->battery_fill);
    lv_obj_set_pos(ui->battery_fill, 1, 1);
    lv_obj_set_size(ui->battery_fill, 0, CALENDAR_BAT_BODY_H - 4);
    lv_obj_set_style_bg_color(ui->battery_fill, lv_color_hex(0x171717), 0);
    lv_obj_set_style_bg_opa(ui->battery_fill, LV_OPA_COVER, 0);

    ui->battery_cap = lv_obj_create(ui->screen);
    lv_obj_remove_style_all(ui->battery_cap);
    lv_obj_set_pos(ui->battery_cap, CALENDAR_BAT_BODY_X + CALENDAR_BAT_BODY_W, CALENDAR_BAT_BODY_Y + 3);
    lv_obj_set_size(ui->battery_cap, 2, 4);
    lv_obj_set_style_bg_color(ui->battery_cap, lv_color_hex(0x171717), 0);
    lv_obj_set_style_bg_opa(ui->battery_cap, LV_OPA_COVER, 0);

    ui->battery_label = create_label_box(ui->screen,
                                         CALENDAR_BAT_BODY_X + CALENDAR_BAT_BODY_W + 4,
                                         13,
                                         22,
                                         14,
                                         LV_TEXT_ALIGN_RIGHT,
                                         &calendar_font_zh_16);
}

static void update_battery_indicator(calendar_ui_t *ui, const calendar_model_t *model)
{
    char bat_text[16];
    int fill_w = 0;

    if (model->battery_valid) {
        int pct = model->battery_percent;
        if (pct < 0) {
            pct = 0;
        } else if (pct > 100) {
            pct = 100;
        }
        snprintf(bat_text, sizeof(bat_text), "%d%%", pct);
        fill_w = (pct * CALENDAR_BAT_FILL_MAXW + 50) / 100;
        if (pct > 0 && fill_w < 2) {
            fill_w = 2;
        }
    } else {
        snprintf(bat_text, sizeof(bat_text), "--%%");
        fill_w = 0;
    }

    if (fill_w != ui->last_battery_fill_w) {
        ui->last_battery_fill_w = fill_w;
        lv_obj_set_width(ui->battery_fill, fill_w);
    }
    update_label_if_changed(ui->battery_label, ui->last_battery, sizeof(ui->last_battery), bat_text);
}

void calendar_ui_update(calendar_ui_t *ui, const calendar_model_t *model)
{
    if (ui == NULL || !ui->initialized || model == NULL) {
        return;
    }

    char meta_text[64];
    char date_text[64];
    char time_text[16];
    char temp_text[24];
    char hum_text[16];
    char notice_text[128];

    if (model->time_valid) {
        char lunar_text[32];
        if (calendar_model_format_lunar(model->year, model->month, model->day, lunar_text, sizeof(lunar_text))) {
            snprintf(meta_text, sizeof(meta_text), "%d年 · 农历%s", model->year, lunar_text);
        } else {
            snprintf(meta_text, sizeof(meta_text), "%d年", model->year);
        }
        snprintf(date_text,
                 sizeof(date_text),
                 "%d月%d日  %s",
                 model->month,
                 model->day,
                 model->weekday_text != NULL ? model->weekday_text : "");
        snprintf(time_text, sizeof(time_text), "%02d:%02d", model->hour, model->minute);
    } else {
        snprintf(meta_text, sizeof(meta_text), "待校时");
        snprintf(date_text, sizeof(date_text), "等待时间同步");
        snprintf(time_text, sizeof(time_text), "--:--");
    }

    calendar_model_format_temp(model, temp_text, sizeof(temp_text));
    calendar_model_format_humidity(model, hum_text, sizeof(hum_text));
    calendar_model_status_text(model, notice_text, sizeof(notice_text));

    update_label_if_changed(ui->meta_label, ui->last_meta, sizeof(ui->last_meta), meta_text);
    update_battery_indicator(ui, model);
    update_label_if_changed(ui->date_label, ui->last_date, sizeof(ui->last_date), date_text);
    update_label_if_changed(ui->time_label, ui->last_time, sizeof(ui->last_time), time_text);
    update_label_if_changed(ui->temp_value, ui->last_temp, sizeof(ui->last_temp), temp_text);
    update_label_if_changed(ui->hum_value, ui->last_hum, sizeof(ui->last_hum), hum_text);

    bool has_notice = notice_text[0] != '\0';
    set_flag_hidden(ui->notice_label, !has_notice);
    if (has_notice) {
        update_label_if_changed(ui->notice_label, ui->last_notice, sizeof(ui->last_notice), notice_text);
    } else {
        ui->last_notice[0] = '\0';
    }
}

void calendar_ui_create(calendar_ui_t *ui, const calendar_model_t *model)
{
    if (ui == NULL) {
        return;
    }

    ensure_theme();
    memset(ui, 0, sizeof(*ui));
    ui->last_battery_fill_w = -1;

    ui->screen = lv_obj_create(NULL);
    lv_obj_remove_style_all(ui->screen);
    lv_obj_add_style(ui->screen, &g_theme.screen, 0);
    lv_obj_set_size(ui->screen, CALENDAR_SCREEN_W, CALENDAR_SCREEN_H);

    /* Top bar: year + lunar on left, battery icon + percent on right */
    ui->meta_label = create_label_box(ui->screen,
                                      CALENDAR_MARGIN_X,
                                      13,
                                      296,
                                      16,
                                      LV_TEXT_ALIGN_LEFT,
                                      &calendar_font_zh_16);
    create_battery_indicator(ui);

    /* Centered primary date & weekday */
    ui->date_label = create_label_box(ui->screen,
                                      CALENDAR_MARGIN_X,
                                      42,
                                      CALENDAR_CONTENT_W,
                                      26,
                                      LV_TEXT_ALIGN_CENTER,
                                      &calendar_font_zh_20);

    /* Centered hero clock (HH:MM) */
    ui->time_label = create_label_box(ui->screen,
                                      CALENDAR_MARGIN_X,
                                      82,
                                      CALENDAR_CONTENT_W,
                                      86,
                                      LV_TEXT_ALIGN_CENTER,
                                      &calendar_font_digits_84);

    /* Clean horizontal & vertical hairline dividers */
    ui->divider_h = create_divider(ui->screen, 24, 180, CALENDAR_SCREEN_W - 48, 1);
    ui->divider_v = create_divider(ui->screen, CALENDAR_SCREEN_W / 2, 194, 1, 68);

    /* Left sensor column: Temperature (0.1°C) */
    ui->temp_title = create_label_box(ui->screen,
                                      CALENDAR_MARGIN_X,
                                      194,
                                      180,
                                      16,
                                      LV_TEXT_ALIGN_CENTER,
                                      &calendar_font_zh_16);
    lv_label_set_text(ui->temp_title, "温度");
    ui->temp_value = create_label_box(ui->screen,
                                      CALENDAR_MARGIN_X,
                                      220,
                                      180,
                                      40,
                                      LV_TEXT_ALIGN_CENTER,
                                      &calendar_font_digits_36);

    /* Right sensor column: Humidity (%) */
    ui->hum_title = create_label_box(ui->screen,
                                     204,
                                     194,
                                     180,
                                     16,
                                     LV_TEXT_ALIGN_CENTER,
                                     &calendar_font_zh_16);
    lv_label_set_text(ui->hum_title, "湿度");
    ui->hum_value = create_label_box(ui->screen,
                                     204,
                                     220,
                                     180,
                                     40,
                                     LV_TEXT_ALIGN_CENTER,
                                     &calendar_font_digits_36);

    /* Conditional bottom notice row (hidden when everything is normal) */
    ui->notice_label = create_label_box(ui->screen,
                                        CALENDAR_MARGIN_X,
                                        276,
                                        CALENDAR_CONTENT_W,
                                        16,
                                        LV_TEXT_ALIGN_CENTER,
                                        &calendar_font_zh_16);
    set_flag_hidden(ui->notice_label, true);

    ui->initialized = true;
    calendar_ui_update(ui, model);
    load_screen(ui->screen);
}
