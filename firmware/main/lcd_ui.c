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
// Ripple animation state
// ---------------------------------------------------------------------------
#define RIPPLE_RING_COUNT  3
#define RIPPLE_PERIOD_MS   1200
#define RIPPLE_STAGGER_MS  700
#define RIPPLE_CYCLE_MS    (RIPPLE_RING_COUNT * RIPPLE_STAGGER_MS)

static lv_obj_t   *s_ripple_container = NULL;
static lv_obj_t   *s_ripple_rings[RIPPLE_RING_COUNT];
static lv_obj_t   *s_rec_dot = NULL;
static lv_obj_t   *s_rec_label = NULL;
static lv_timer_t *s_ripple_timer = NULL;
static uint32_t    s_cycle_start_tick = 0;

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
// Ripple animation helpers
// ---------------------------------------------------------------------------
static void ripple_timer_cb(lv_timer_t *timer) {
    uint32_t now = lv_tick_get();
    uint32_t cycle_elapsed = (now - s_cycle_start_tick) % RIPPLE_CYCLE_MS;

    for (int i = 0; i < RIPPLE_RING_COUNT; i++) {
        int32_t ring_elapsed = (int32_t)cycle_elapsed - (i * RIPPLE_STAGGER_MS);

        if (ring_elapsed < 0 || ring_elapsed >= RIPPLE_PERIOD_MS) {
            lv_obj_set_style_opa(s_ripple_rings[i], LV_OPA_0, 0);
            continue;
        }

        float progress = (float)ring_elapsed / RIPPLE_PERIOD_MS;
        int16_t scale = (int16_t)(256 + (int16_t)(progress * 256));
        lv_obj_set_style_transform_scale(s_ripple_rings[i], scale, 0);
        lv_opa_t opa = (lv_opa_t)(153 * (1.0f - progress));
        lv_obj_set_style_opa(s_ripple_rings[i], opa, 0);
    }
}

static void show_ripple(void) {
    // Hide dashboard widgets
    lv_obj_add_flag(s_win_label,   LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_flag(s_token_label, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_flag(s_arc,         LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_flag(s_pct_label,   LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_flag(s_quota_label, LV_OBJ_FLAG_HIDDEN);

    // Show ripple container
    lv_obj_remove_flag(s_ripple_container, LV_OBJ_FLAG_HIDDEN);

    // Start animation cycle
    s_cycle_start_tick = lv_tick_get();
    s_ripple_timer = lv_timer_create(ripple_timer_cb, 30, NULL);
}

static void hide_ripple(void) {
    // Stop animation timer
    if (s_ripple_timer) {
        lv_timer_delete(s_ripple_timer);
        s_ripple_timer = NULL;
    }

    // Hide ripple container
    lv_obj_add_flag(s_ripple_container, LV_OBJ_FLAG_HIDDEN);

    // Reset ring states
    for (int i = 0; i < RIPPLE_RING_COUNT; i++) {
        lv_obj_set_style_opa(s_ripple_rings[i], LV_OPA_0, 0);
        lv_obj_set_style_transform_scale(s_ripple_rings[i], LV_SCALE_NONE, 0);
    }

    // Restore dashboard widgets
    lv_obj_remove_flag(s_win_label,   LV_OBJ_FLAG_HIDDEN);
    lv_obj_remove_flag(s_token_label, LV_OBJ_FLAG_HIDDEN);
    lv_obj_remove_flag(s_arc,         LV_OBJ_FLAG_HIDDEN);
    lv_obj_remove_flag(s_pct_label,   LV_OBJ_FLAG_HIDDEN);
    lv_obj_remove_flag(s_quota_label, LV_OBJ_FLAG_HIDDEN);
}

void lcd_ui_set_recording(bool recording) {
    if (recording) {
        show_ripple();
    } else {
        hide_ripple();
    }
}

// ---------------------------------------------------------------------------
// Public API
// ---------------------------------------------------------------------------
void lcd_ui_init(void) {
    lv_obj_t *scr = lv_screen_active();

    // Screen: black background (replaces lv_theme_default_init)
    lv_obj_set_style_bg_color(scr, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(scr, LV_OPA_COVER, 0);

    // Default text font + color for screen children
    lv_obj_set_style_text_font(scr, &lv_font_montserrat_14, 0);
    lv_obj_set_style_text_color(scr, lv_color_white(), 0);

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

    // -- Ripple animation objects (hidden by default) ------------------
    s_ripple_container = lv_obj_create(scr);
    lv_obj_set_size(s_ripple_container, LV_PCT(100), LV_PCT(100));
    lv_obj_set_style_bg_opa(s_ripple_container, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(s_ripple_container, 0, 0);
    lv_obj_add_flag(s_ripple_container, LV_OBJ_FLAG_HIDDEN);
    lv_obj_remove_flag(s_ripple_container, LV_OBJ_FLAG_SCROLLABLE);

    // 3 diffusion rings (transparent background + green border)
    for (int i = 0; i < RIPPLE_RING_COUNT; i++) {
        int diameter = 128 + i * 64;  // 128, 192, 256
        s_ripple_rings[i] = lv_obj_create(s_ripple_container);
        lv_obj_set_size(s_ripple_rings[i], diameter, diameter);
        lv_obj_set_style_radius(s_ripple_rings[i], LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_border_width(s_ripple_rings[i], 12, 0);
        lv_obj_set_style_border_color(s_ripple_rings[i], lv_color_hex(0x00FF88), 0);
        lv_obj_set_style_bg_opa(s_ripple_rings[i], LV_OPA_TRANSP, 0);
        lv_obj_set_style_opa(s_ripple_rings[i], LV_OPA_0, 0);
        lv_obj_set_style_transform_scale(s_ripple_rings[i], LV_SCALE_NONE, 0);
        lv_obj_center(s_ripple_rings[i]);
        lv_obj_set_style_transform_pivot_x(s_ripple_rings[i], LV_PCT(50), 0);
        lv_obj_set_style_transform_pivot_y(s_ripple_rings[i], LV_PCT(50), 0);
    }

    // Green dot indicator
    s_rec_dot = lv_obj_create(s_ripple_container);
    lv_obj_set_size(s_rec_dot, 10, 10);
    lv_obj_set_style_radius(s_rec_dot, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(s_rec_dot, lv_color_hex(0x00FF88), 0);
    lv_obj_set_style_bg_opa(s_rec_dot, 204, 0);
    lv_obj_set_style_border_width(s_rec_dot, 0, 0);
    lv_obj_align(s_rec_dot, LV_ALIGN_CENTER, -24, 0);

    // "REC" label
    s_rec_label = lv_label_create(s_ripple_container);
    lv_label_set_text(s_rec_label, "REC");
    lv_obj_set_style_text_color(s_rec_label, lv_color_hex(0x00FF88), 0);
    lv_obj_set_style_text_font(s_rec_label, &lv_font_montserrat_14, 0);
    lv_obj_align(s_rec_label, LV_ALIGN_CENTER, 10, 0);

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
