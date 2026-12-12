#include "calendar_theme.h"

#include "calendar_font_zh.h"

void calendar_theme_init(calendar_theme_t *theme)
{
    lv_style_init(&theme->screen);
    lv_style_set_bg_color(&theme->screen, lv_color_hex(0xffffff));
    lv_style_set_bg_opa(&theme->screen, LV_OPA_COVER);
    lv_style_set_text_color(&theme->screen, lv_color_hex(0x171717));
    lv_style_set_text_font(&theme->screen, &calendar_font_zh_16);
    lv_style_set_pad_all(&theme->screen, 0);
    lv_style_set_border_width(&theme->screen, 0);

    lv_style_init(&theme->label_primary);
    lv_style_set_text_color(&theme->label_primary, lv_color_hex(0x171717));
    lv_style_set_text_font(&theme->label_primary, &calendar_font_zh_20);

    lv_style_init(&theme->label_secondary);
    lv_style_set_text_color(&theme->label_secondary, lv_color_hex(0x171717));
    lv_style_set_text_font(&theme->label_secondary, &calendar_font_zh_16);

    lv_style_init(&theme->divider);
    lv_style_set_bg_color(&theme->divider, lv_color_hex(0x171717));
    lv_style_set_bg_opa(&theme->divider, LV_OPA_COVER);
    lv_style_set_border_width(&theme->divider, 0);
    lv_style_set_radius(&theme->divider, 0);
    lv_style_set_pad_all(&theme->divider, 0);
}
