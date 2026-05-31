# LCD 录音波纹指示器 — Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** 在 GC9A01 圆屏上实现录音状态的全屏绿色扩散波纹动画 + "● REC" 指示器

**Architecture:** ws_client.c 检测录音状态变化 → 通过 lcd_queue 发送 LCD_UPDATE_RECORDING → lcd.c 透传 → lcd_ui.c 隐藏/显示仪表盘 + 启动/停止波纹动画（基于 LVGL lv_timer）

**Tech Stack:** C (gnu17), LVGL v9.x, FreeRTOS Queue, ESP-IDF v5.5.4

**Design spec:** [docs/superpowers/specs/2026-05-29-lcd-recording-ripple-design.md](../specs/2026-05-29-lcd-recording-ripple-design.md)

---

### Task 1: ws_client.h — 新增 LCD_UPDATE_RECORDING 类型

**Files:**
- Modify: `firmware/main/ws_client.h:25-41`

- [ ] **Step 1: 在枚举和 struct 中加入 recording 更新类型**

在 `lcd_update_type_t` 枚举末尾添加 `LCD_UPDATE_RECORDING`，在 `lcd_update_t` union 中添加 `bool recording` 字段：

```c
typedef enum {
    LCD_UPDATE_WINDOW = 0,
    LCD_UPDATE_TOKENS,
    LCD_UPDATE_RECORDING,
} lcd_update_type_t;

typedef struct {
    lcd_update_type_t type;
    union {
        char window_name[64];
        struct {
            int session_total;
            int daily_total;
            int daily_limit;
        } tokens;
        bool recording;
    };
} lcd_update_t;
```

- [ ] **Step 2: 验证 ws_client.h 无编译错误**

```bash
cd firmware && idf.py build 2>&1 | tail -5
```
Expected: 编译成功（仅头文件变更，功能未实现阶段会有 warning 但不应有 error）

---

### Task 2: lcd_ui.h — 新增 set_recording API

**Files:**
- Modify: `firmware/main/lcd_ui.h`

- [ ] **Step 1: 添加函数声明**

在文件末尾 `#endif` 之前添加：

```c
void lcd_ui_set_recording(bool recording);
```

完整文件变为：

```c
#ifndef LCD_UI_H
#define LCD_UI_H

void lcd_ui_init(void);
void lcd_ui_update_window(const char *name);
void lcd_ui_update_tokens(int session_total, int daily_total, int daily_limit);
void lcd_ui_set_recording(bool recording);

#endif
```

- [ ] **Step 2: 验证头文件编译**

```bash
cd firmware && idf.py build 2>&1 | tail -5
```
Expected: 编译成功，`lcd_ui_set_recording` 会报 "undefined reference" linker warning（暂无实现），或者有 implicit declaration warning。确认没有其他错误。

---

### Task 3: lcd_ui.c — 波纹动画核心实现

**Files:**
- Modify: `firmware/main/lcd_ui.c`

这是最大的变更。分步进行：

- [ ] **Step 1: 添加波纹动画常量和静态变量**

在 `lcd_ui.c` 文件顶部、现有 `static` 变量区域后面添加：

```c
// -- Ripple animation state --------------------------------------------
#define RIPPLE_RING_COUNT  3
#define RIPPLE_PERIOD_MS   1200    // 单环扩散周期
#define RIPPLE_STAGGER_MS  700     // 环间错开间隔
#define RIPPLE_CYCLE_MS    (RIPPLE_RING_COUNT * RIPPLE_STAGGER_MS)  // 总循环 = 2100ms

static lv_obj_t   *s_ripple_container = NULL;
static lv_obj_t   *s_ripple_rings[RIPPLE_RING_COUNT];
static lv_obj_t   *s_rec_dot = NULL;
static lv_obj_t   *s_rec_label = NULL;
static lv_timer_t *s_ripple_timer = NULL;
static uint32_t    s_cycle_start_tick = 0;
```

- [ ] **Step 2: 在 lcd_ui_init() 中创建波纹对象（默认隐藏）**

在 `lcd_ui_init()` 函数末尾（`ESP_LOGI(TAG, "UI widgets created");` 之后，`}` 之前）添加创建代码。

将原有末尾：
```c
    ESP_LOGI(TAG, "UI widgets created");
}
```

替换为：
```c
    // -- Ripple animation objects (hidden by default) ------------------
    s_ripple_container = lv_obj_create(scr);
    lv_obj_set_size(s_ripple_container, LV_PCT(100), LV_PCT(100));
    lv_obj_set_style_bg_opa(s_ripple_container, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(s_ripple_container, 0, 0);
    lv_obj_add_flag(s_ripple_container, LV_OBJ_FLAG_HIDDEN);
    lv_obj_remove_flag(s_ripple_container, LV_OBJ_FLAG_SCROLLABLE);

    // 3 个扩散圆环（透明背景 + 绿色边框）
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

    // 绿点指示器
    s_rec_dot = lv_obj_create(s_ripple_container);
    lv_obj_set_size(s_rec_dot, 10, 10);
    lv_obj_set_style_radius(s_rec_dot, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(s_rec_dot, lv_color_hex(0x00FF88), 0);
    lv_obj_set_style_bg_opa(s_rec_dot, 204, 0);  // 80%
    lv_obj_set_style_border_width(s_rec_dot, 0, 0);
    lv_obj_align(s_rec_dot, LV_ALIGN_CENTER, -24, 0);  // left of center

    // "REC" 文字
    s_rec_label = lv_label_create(s_ripple_container);
    lv_label_set_text(s_rec_label, "REC");
    lv_obj_set_style_text_color(s_rec_label, lv_color_hex(0x00FF88), 0);
    lv_obj_set_style_text_font(s_rec_label, &lv_font_montserrat_14, 0);
    lv_obj_align(s_rec_label, LV_ALIGN_CENTER, 10, 0);  // right of center

    ESP_LOGI(TAG, "UI widgets created");
}
```

- [ ] **Step 3: 添加波纹动画定时器回调**

在 `lcd_ui.c` 中 `lcd_ui_update_tokens()` 函数之前，添加波纹动画函数：

```c
// -- Ripple animation helpers ------------------------------------------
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
        // Scale: LV_SCALE_NONE(256)=100% → max ~200% = 512
        int16_t scale = (int16_t)(256 + (int16_t)(progress * 256));
        lv_obj_set_style_transform_scale(s_ripple_rings[i], scale, 0);
        // Opacity: 60%(153) → 0%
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

    // Show ripple container + indicator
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
```

- [ ] **Step 4: 编译验证 lcd_ui.c**

```bash
cd firmware && idf.py build 2>&1 | tail -10
```
Expected: 编译成功。如有 warning 则修复。

---

### Task 4: lcd.c — 处理 LCD_UPDATE_RECORDING

**Files:**
- Modify: `firmware/main/lcd.c:209-233`

- [ ] **Step 1: 在 lcd_task 的 switch 中添加 case**

在 `lcd_task()` 的 switch 语句中（`lcd.c:216-225`），在 `LCD_UPDATE_TOKENS` case 之后添加：

```c
                case LCD_UPDATE_RECORDING:
                    lcd_ui_set_recording(upd.recording);
                    break;
```

完整的 switch 变为：

```c
                switch (upd.type) {
                case LCD_UPDATE_WINDOW:
                    lcd_ui_update_window(upd.window_name);
                    break;
                case LCD_UPDATE_TOKENS:
                    lcd_ui_update_tokens(upd.tokens.session_total,
                                         upd.tokens.daily_total,
                                         upd.tokens.daily_limit);
                    break;
                case LCD_UPDATE_RECORDING:
                    lcd_ui_set_recording(upd.recording);
                    break;
                }
```

- [ ] **Step 2: 编译验证 lcd.c**

```bash
cd firmware && idf.py build 2>&1 | tail -10
```
Expected: 编译成功。

---

### Task 5: ws_client.c — 状态变化时发送录制状态

**Files:**
- Modify: `firmware/main/ws_client.c:31-105` (handle_text)
- Modify: `firmware/main/ws_client.c:198-229` (CMD handlers)

- [ ] **Step 1: 创建辅助宏/helper**

在 `ws_client.c` 文件顶部、`send_json()` 函数后面添加：

```c
static void notify_lcd_recording(bool recording) {
    if (s_lcd_queue) {
        lcd_update_t upd = { .type = LCD_UPDATE_RECORDING, .recording = recording };
        xQueueSend(s_lcd_queue, &upd, 0);
    }
}
```

- [ ] **Step 2: handle_text() 中添加 LCD 通知 — "recording" 状态**

在 `handle_text()` 的 `"recording"` 分支（行 50-55），在 LED 事件后添加 LCD 通知：

```c
        if (strcmp(state->valuestring, "recording") == 0) {
            s_recording = true;
            s_was_recording = true;
            led_event_t evt = LED_SET_RECORDING;
            xQueueSend(s_led_queue, &evt, 0);
            notify_lcd_recording(true);                          // ← ADD
            ESP_LOGI(TAG, "State: RECORDING");
```

- [ ] **Step 3: handle_text() — "transcribing" 状态**

```c
        } else if (strcmp(state->valuestring, "transcribing") == 0) {
            s_recording = false;
            s_was_recording = false;
            led_event_t evt = LED_SET_TRANSCRIBING;
            xQueueSend(s_led_queue, &evt, 0);
            notify_lcd_recording(false);                         // ← ADD
            ESP_LOGI(TAG, "State: TRANSCRIBING");
```

- [ ] **Step 4: handle_text() — "result" 消息**

```c
        s_recording = false;
        led_event_t evt = LED_SET_IDLE;
        xQueueSend(s_led_queue, &evt, 0);
        notify_lcd_recording(false);                             // ← ADD
```

- [ ] **Step 5: CMD_STOP 处理中添加 LCD 通知**

```c
            case CMD_STOP:
                send_json("{\"type\":\"stop\"}");
                s_recording = false;
                s_was_recording = false;
                notify_lcd_recording(false);                     // ← ADD
                break;
```

- [ ] **Step 6: CMD_AGENT 处理中添加 LCD 通知**

```c
            case CMD_AGENT:
                send_json("{\"type\":\"agent\",\"press\":\"enter\"}");
                s_recording = false;
                s_was_recording = false;
                notify_lcd_recording(false);                     // ← ADD
                break;
```

- [ ] **Step 7: CMD_CANCEL 处理中添加 LCD 通知**

```c
            case CMD_CANCEL:
                s_recording = false;
                s_was_recording = false;
                if (s_audio_reset_cb) s_audio_reset_cb();
                {
                    led_event_t evt = LED_SET_IDLE;
                    xQueueSend(s_led_queue, &evt, 0);
                }
                notify_lcd_recording(false);                     // ← ADD
                ESP_LOGI(TAG, "Session cancelled");
                break;
```

- [ ] **Step 8: 完整编译验证**

```bash
cd firmware && idf.py build 2>&1 | tail -15
```
Expected: 编译成功，无 error，无 warning。输出类似 `PressVox-esp32s3.bin (1,3xx,xxx bytes)`。

---

### Task 6: 整体验证与提交

- [ ] **Step 1: 检查编译产物大小**

```bash
ls -la firmware/build/PressVox-esp32s3.bin
```

- [ ] **Step 2: 确认二进制未超 3MB 分区**

```bash
cd firmware && idf.py size-components | head -20
```

- [ ] **Step 3: Git commit**

```bash
git add firmware/main/ws_client.h \
        firmware/main/ws_client.c \
        firmware/main/lcd_ui.h \
        firmware/main/lcd_ui.c \
        firmware/main/lcd.c \
        docs/superpowers/specs/2026-05-29-lcd-recording-ripple-design.md \
        docs/superpowers/plans/2026-05-29-lcd-recording-ripple-plan.md

git commit -m "feat(lcd): add recording ripple animation on GC9A01 round display

- Add LCD_UPDATE_RECORDING to ws_client.h protocol
- Implement 3-ring green diffusion wave animation in lcd_ui.c
- Full-screen overlay with dot+REC indicator during recording
- Send recording state from ws_client.c via lcd_queue
- Restore dashboard widgets when recording stops

Animation: 3 rings staggered 700ms, 1200ms period, green #00FF88,
fading opacity 60%→0%, powered by LVGL lv_timer at 30ms tick"
```

- [ ] **Step 4: Push**

```bash
git push origin main
```
