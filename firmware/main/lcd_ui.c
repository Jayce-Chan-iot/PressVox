#include "lcd_ui.h"
#include "lvgl.h"
#include "esp_log.h"
#include <stdio.h>

static const char *TAG = "lcd_ui";

static lv_obj_t *s_win_label;
static lv_obj_t *s_token_label;
static lv_obj_t *s_arc;
static lv_obj_t *s_pct_label;
static lv_obj_t *s_quota_label;

// ---------------------------------------------------------------------------
// Helpers
// ---------------------------------------------------------------------------
static void format_token_str(int n, char *buf, size_t len) {
    if (n >= 1000000) {
        snprintf(buf, len, "%.1fM", n / 1000000.0);
    } else if (n >= 1000) {
        snprintf(buf, len, "%dK", n / 1000);
    } else {
        snprintf(buf, len, "%d", n);
    }
}

static lv_color_t arc_color_for_pct(int pct) {
    if (pct >= 90) return lv_palette_main(LV_PALETTE_RED);
    if (pct >= 70) return lv_palette_main(LV_PALETTE_ORANGE);
    return lv_palette_main(LV_PALETTE_GREEN);
}

// ---------------------------------------------------------------------------
// Public API
// ---------------------------------------------------------------------------
void lcd_ui_init(void) {
    lv_obj_t *scr = lv_screen_active();
    lv_obj_set_style_bg_color(scr, lv_color_black(), 0);

    // -- Window name (top) -----------------------------------------------
    s_win_label = lv_label_create(scr);
    lv_label_set_text(s_win_label, "---");
    lv_obj_set_style_text_color(s_win_label, lv_color_hex(0xAAAAAA), 0);
    lv_obj_set_style_text_font(s_win_label, &lv_font_montserrat_14, 0);
    lv_obj_align(s_win_label, LV_ALIGN_TOP_MID, 0, 20);

    // -- Session token count (center) ------------------------------------
    s_token_label = lv_label_create(scr);
    lv_label_set_text(s_token_label, "0");
    lv_obj_set_style_text_color(s_token_label, lv_color_white(), 0);
    lv_obj_set_style_text_font(s_token_label, &lv_font_montserrat_32, 0);
    lv_obj_align(s_token_label, LV_ALIGN_CENTER, 0, -50);

    // -- Arc (progress ring) ---------------------------------------------
    s_arc = lv_arc_create(scr);
    lv_obj_set_size(s_arc, 200, 200);
    lv_obj_align(s_arc, LV_ALIGN_CENTER, 0, 60);
    lv_obj_remove_style(s_arc, NULL, LV_PART_KNOB);   // hide knob
    lv_obj_set_style_arc_width(s_arc, 15, 0);
    lv_obj_set_style_arc_width(s_arc, 15, LV_PART_INDICATOR);
    lv_obj_set_style_arc_color(s_arc, lv_color_hex(0x333333), 0);
    lv_arc_set_range(s_arc, 0, 1000);
    lv_arc_set_value(s_arc, 0);
    lv_arc_set_rotation(s_arc, 150);  // 240-degree arc, bottom gap
    lv_arc_set_bg_angles(s_arc, 0, 240);

    // -- Percentage label (inside arc) -----------------------------------
    s_pct_label = lv_label_create(scr);
    lv_label_set_text(s_pct_label, "0%");
    lv_obj_set_style_text_color(s_pct_label, lv_color_white(), 0);
    lv_obj_set_style_text_font(s_pct_label, &lv_font_montserrat_18, 0);
    lv_obj_align_to(s_pct_label, s_arc, LV_ALIGN_CENTER, 0, 0);

    // -- Quota label (below arc) -----------------------------------------
    s_quota_label = lv_label_create(scr);
    lv_label_set_text(s_quota_label, "0 / 0");
    lv_obj_set_style_text_color(s_quota_label, lv_color_hex(0x888888), 0);
    lv_obj_set_style_text_font(s_quota_label, &lv_font_montserrat_12, 0);
    lv_obj_align_to(s_quota_label, s_arc, LV_ALIGN_OUT_BOTTOM_MID, 0, 10);

    ESP_LOGI(TAG, "UI widgets created");
}

void lcd_ui_update_window(const char *name) {
    if (name && name[0]) {
        lv_label_set_text(s_win_label, name);
    } else {
        lv_label_set_text(s_win_label, "---");
    }
}

void lcd_ui_update_tokens(int session_total, int daily_total, int daily_limit) {
    // Session token label
    char buf[32];
    format_token_str(session_total, buf, sizeof(buf));
    lv_label_set_text(s_token_label, buf);

    // Arc + percentage
    int pct = 0;
    if (daily_limit > 0 && daily_total > 0) {
        pct = (daily_total * 100) / daily_limit;
        if (pct > 100) pct = 100;
    }
    lv_arc_set_value(s_arc, pct * 10);  // range is 0-1000 → 0.1% resolution

    lv_color_t color = arc_color_for_pct(pct);
    lv_obj_set_style_arc_color(s_arc, color, LV_PART_INDICATOR);

    char pct_buf[8];
    snprintf(pct_buf, sizeof(pct_buf), "%d%%", pct);
    lv_label_set_text(s_pct_label, pct_buf);

    // Quota: "450K / 1M"
    char daily_str[16];
    char limit_str[16];
    format_token_str(daily_total, daily_str, sizeof(daily_str));
    format_token_str(daily_limit, limit_str, sizeof(limit_str));
    char quota_buf[48];
    snprintf(quota_buf, sizeof(quota_buf), "%s / %s", daily_str, limit_str);
    lv_label_set_text(s_quota_label, quota_buf);
}
