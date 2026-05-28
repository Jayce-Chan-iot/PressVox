# LCD Dashboard Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Add GC9A01 240×240 round LCD dashboard to ESP32-S3 firmware showing current window name, session tokens, and daily quota progress bar, with data sourced from ccsswitch SQLite via the existing PressVox Server WebSocket channel.

**Architecture:** PressVox Server gains a `DashboardCollector` background coroutine that polls ccsswitch SQLite (session/daily tokens) and `pygetwindow` (foreground window title) every 1-2s, pushing `window_info` and `token_usage` JSON messages over the existing WebSocket. ESP32 receives these in `ws_client`, dispatches `lcd_update_t` structs to a new `lcd_task` via a FreeRTOS queue, and a new `lcd_ui` module renders LVGL widgets (label + arc) on the GC9A01 SPI display.

**Tech Stack:** ESP-IDF v5.x, LVGL v9.x, GC9A01 SPI driver, cJSON, Python 3 (FastAPI + sqlite3 + pygetwindow + PyYAML)

---

### Task 1: Server - dashboard.py module

**Files:**
- Create: `server/server/dashboard.py`

- [ ] **Step 1: Write dashboard.py with DashboardCollector class**

```python
"""Dashboard data collector: polls ccsswitch SQLite + active window
   and pushes updates to ESP32 via WebSocket."""

from __future__ import annotations

import asyncio
import sqlite3
import logging

logger = logging.getLogger("pressvox.dashboard")


def _get_active_window_title() -> str:
    """Return the foreground window's short title, or empty string."""
    try:
        import pygetwindow as gw
        win = gw.getActiveWindow()
        if not win or not win.title:
            return ""
        title = win.title.strip()
        for suffix in [" — PressVox", " - VSCode", " - Claude Code"]:
            if title.endswith(suffix):
                title = title[: -len(suffix)]
        return title[:48]
    except Exception:
        return ""


class DashboardCollector:
    """Polls ccsswitch SQLite and active window, pushes JSON over WebSocket.

    Usage:
        collector = DashboardCollector(db_path, daily_limit=1_000_000)
        dashboard_task = asyncio.create_task(collector.run(websocket))
    """

    def __init__(
        self,
        ccswitch_db_path: str,
        daily_limit: int = 1_000_000,
        window_interval: float = 1.0,
        db_interval: float = 2.0,
    ) -> None:
        self._db_path = ccswitch_db_path
        self._daily_limit = daily_limit
        self._window_interval = window_interval
        self._db_interval = db_interval

        self._last_window = ""
        self._last_session: int = -1
        self._last_daily: int = -1

        # Track when DB was last read so we don't hit it every 1s
        self._last_db_read = 0.0

    # ------------------------------------------------------------------
    def _read_ccswitch_usage(self) -> tuple[int, int]:
        """Return (session_total, daily_total) from ccsswitch SQLite.

        Accesses the DB read-only.  Returns (0, 0) on any error so the
        dashboard keeps working even when ccsswitch is not installed yet.
        """
        try:
            conn = sqlite3.connect(
                f"file:{self._db_path}?mode=ro", uri=True
            )
            cur = conn.cursor()

            # -- current active session ---------------------------------
            cur.execute("""
                SELECT COALESCE(SUM(input_tokens + output_tokens), 0)
                FROM usage_records
                WHERE session_id = (
                    SELECT id FROM sessions
                    ORDER BY last_active_at DESC LIMIT 1
                )
            """)
            session_total = cur.fetchone()[0]

            # -- today's total ------------------------------------------
            cur.execute("""
                SELECT COALESCE(SUM(input_tokens + output_tokens), 0)
                FROM usage_records
                WHERE date(timestamp / 1000, 'unixepoch') = date('now')
            """)
            daily_total = cur.fetchone()[0]

            conn.close()
            return session_total, daily_total
        except Exception:
            return 0, 0

    # ------------------------------------------------------------------
    async def run(self, ws) -> None:
        """Run forever: poll and push changed data over *ws*.

        Stops cleanly when the WebSocket disconnects.
        """
        logger.info(
            "Dashboard collector started (window=%.1fs, db=%.1fs)",
            self._window_interval,
            self._db_interval,
        )

        try:
            while True:
                # -- window check every cycle ---------------------------
                win = _get_active_window_title()
                if win != self._last_window:
                    self._last_window = win
                    await ws.send_json({
                        "type": "window_info",
                        "name": win,
                    })

                # -- token check every db_interval ----------------------
                now = asyncio.get_running_loop().time()
                if now - self._last_db_read >= self._db_interval:
                    self._last_db_read = now
                    session, daily = self._read_ccswitch_usage()
                    if (
                        session != self._last_session
                        or daily != self._last_daily
                    ):
                        self._last_session = session
                        self._last_daily = daily
                        await ws.send_json({
                            "type": "token_usage",
                            "session_total": session,
                            "daily_total": daily,
                            "daily_limit": self._daily_limit,
                        })

                await asyncio.sleep(self._window_interval)

        except Exception as exc:
            # WebSocket closed or send failed – collector shuts down
            logger.info("Dashboard collector stopped: %s", exc)
```

- [ ] **Step 2: Commit**

```bash
git add server/server/dashboard.py
git commit -m "feat: add DashboardCollector for ccsswitch SQLite + window polling"
```

---

### Task 2: Server - config.yaml + main.py integration

**Files:**
- Create: `server/config.yaml`
- Modify: `server/server/main.py`
- Modify: `server/requirements.txt` (if it exists, else note)

- [ ] **Step 1: Create config.yaml**

```yaml
# PressVox Server configuration
# Copy to config.local.yaml and edit for your machine.

# Path to ccsswitch's SQLite database (Windows example)
ccswitch_db: "C:\\Users\\Administrator\\AppData\\Roaming\\com.ccswitch.app\\cc-switch.db"

dashboard:
  daily_token_limit: 1000000
  window_poll_sec: 1
  db_poll_sec: 2

transcription:
  model: "base"
  language: "zh"
```

- [ ] **Step 2: Modify server/server/main.py — import + startup**

The file starts with imports and a FastAPI app startup block. Add the import and modify `websocket_handler` to create the DashboardCollector.

**Add import** (after existing imports, around line 28):

```python
import yaml

from server.dashboard import DashboardCollector
```

**Add config load** in `ws_endpoint` (replace `await ws.accept()` block, line 61-63):

```python
@app.websocket("/ws")
async def ws_endpoint(ws: WebSocket) -> None:
    await ws.accept()

    # Load config (with fallback for missing file)
    config = {}
    config_path = os.path.join(os.path.dirname(__file__), "..", "config.yaml")
    try:
        with open(config_path) as f:
            config = yaml.safe_load(f) or {}
    except FileNotFoundError:
        logger.warning("config.yaml not found at %s, dashboard disabled", config_path)

    session = Session()

    # Start dashboard collector if config is present
    dashboard_task = None
    db_path = config.get("ccswitch_db", "")
    dash_cfg = config.get("dashboard", {})
    if db_path:
        collector = DashboardCollector(
            ccswitch_db_path=db_path,
            daily_limit=dash_cfg.get("daily_token_limit", 1_000_000),
            window_interval=dash_cfg.get("window_poll_sec", 1.0),
            db_interval=dash_cfg.get("db_poll_sec", 2.0),
        )
        dashboard_task = asyncio.create_task(collector.run(ws))

    try:
        while True:
            data = await ws.receive()
            # ... rest of existing handler unchanged ...
```

**Edit note**: The existing `try` block at line 65-67 that contains the `while True` receive loop should be moved inside the outer try added above. The original:

```python
    try:
        while True:
            data = await ws.receive()
            ...
    except WebSocketDisconnect:
        ...
```

Becomes nested inside the new outer try:

```python
    try:
        try:
            while True:
                data = await ws.receive()
                ...
        except WebSocketDisconnect:
            ...
        except Exception as exc:
            ...
    finally:
        if dashboard_task:
            dashboard_task.cancel()
```

Actually, the simpler approach — just add the dashboard_task creation after `ws.accept()` and add a cancellation guard using the existing exception handlers. The key structural change is minimal.

Here is the exact edit. **Find** (line 62-63):
```python
    await ws.accept()
    session = Session()
```

**Replace with**:
```python
    await ws.accept()
    session = Session()

    # -- dashboard collector (graceful when config is missing) ----------
    config_path = os.path.join(os.path.dirname(__file__), "..", "config.yaml")
    config: dict = {}
    try:
        with open(config_path) as f:
            config = yaml.safe_load(f) or {}
    except FileNotFoundError:
        pass

    dashboard_task = None
    db_path = config.get("ccswitch_db", "")
    if db_path:
        dash_cfg = config.get("dashboard", {})
        collector = DashboardCollector(
            ccswitch_db_path=db_path,
            daily_limit=dash_cfg.get("daily_token_limit", 1_000_000),
            window_interval=dash_cfg.get("window_poll_sec", 1.0),
            db_interval=dash_cfg.get("db_poll_sec", 2.0),
        )
        dashboard_task = asyncio.create_task(collector.run(ws))
        logger.info("Dashboard collector started")
    # ------------------------------------------------------------------
```

Also, surround the existing `try/except` block so that on disconnect we cancel the dashboard task. **Find** (line 80-87):
```python
    except WebSocketDisconnect:
        logger.info("WebSocket disconnected, session=%s", session.session_id)
    except Exception as exc:
        logger.exception("WebSocket error: %s", exc)
        try:
            await ws.send_json({"type": "error", "message": str(exc)})
        except Exception:
            pass
```

**Replace with**:
```python
    except WebSocketDisconnect:
        logger.info("WebSocket disconnected, session=%s", session.session_id)
    except Exception as exc:
        logger.exception("WebSocket error: %s", exc)
        try:
            await ws.send_json({"type": "error", "message": str(exc)})
        except Exception:
            pass
    finally:
        if dashboard_task is not None:
            dashboard_task.cancel()
            try:
                await dashboard_task
            except asyncio.CancelledError:
                pass
```

- [ ] **Step 3: Install new Python dependencies**

Run: `pip install pygetwindow PyYAML`
(Note: `pygetwindow` may need `pywin32` on Windows)

- [ ] **Step 4: Commit**

```bash
git add server/config.yaml server/server/main.py
git commit -m "feat: integrate DashboardCollector into WS handler with config.yaml"
```

---

### Task 3: ESP32 - lcd.h header

**Files:**
- Create: `firmware/main/lcd.h`

- [ ] **Step 1: Write lcd.h**

```c
#ifndef LCD_H
#define LCD_H

#include <stdint.h>

void lcd_init(void);
void lcd_task(void *arg);

#endif
```

- [ ] **Step 2: Commit**

```bash
git add firmware/main/lcd.h
git commit -m "feat: add lcd.h header for GC9A01 + LVGL module"
```

---

### Task 4: ESP32 - lcd.c (GC9A01 SPI + LVGL driver)

**Files:**
- Create: `firmware/main/lcd.c`

- [ ] **Step 1: Write lcd.c with full SPI init, GC9A01 init sequence, and LVGL display driver**

```c
#include "lcd.h"
#include "board_pins.h"
#include "app_config.h"
#include "driver/spi_master.h"
#include "driver/gpio.h"
#include "driver/ledc.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/timer.h"
#include "lvgl.h"
#include "lcd_ui.h"

static const char *TAG = "lcd";

#define LCD_H_RES 240
#define LCD_V_RES 240
#define LVGL_BUF_LINES 20
#define LVGL_TICK_MS 5

static spi_device_handle_t s_spi;

// ---------------------------------------------------------------------------
// SPI helpers
// ---------------------------------------------------------------------------
static inline void lcd_cs_low(void)  { gpio_set_level(DISPLAY_CS_IO, 0); }
static inline void lcd_cs_high(void) { gpio_set_level(DISPLAY_CS_IO, 1); }
static inline void lcd_dc_cmd(void)  { gpio_set_level(DISPLAY_DC_IO, 0); }
static inline void lcd_dc_data(void) { gpio_set_level(DISPLAY_DC_IO, 1); }

static void lcd_spi_send(const uint8_t *data, size_t len) {
    spi_transaction_t t = {
        .length = len * 8,
        .tx_buffer = data,
    };
    spi_device_transmit(s_spi, &t);
}

static void lcd_send_cmd(uint8_t cmd) {
    lcd_dc_cmd();
    lcd_cs_low();
    lcd_spi_send(&cmd, 1);
    lcd_cs_high();
}

static void lcd_send_data(const uint8_t *data, size_t len) {
    lcd_dc_data();
    lcd_cs_low();
    lcd_spi_send(data, len);
    lcd_cs_high();
}

static void lcd_send_byte(uint8_t byte) {
    lcd_send_data(&byte, 1);
}

// ---------------------------------------------------------------------------
// GC9A01 hardware init sequence
// ---------------------------------------------------------------------------
static void lcd_set_window(uint16_t xs, uint16_t ys, uint16_t xe, uint16_t ye) {
    lcd_send_cmd(0x2A);
    lcd_send_byte(xs >> 8);
    lcd_send_byte(xs & 0xFF);
    lcd_send_byte(xe >> 8);
    lcd_send_byte(xe & 0xFF);

    lcd_send_cmd(0x2B);
    lcd_send_byte(ys >> 8);
    lcd_send_byte(ys & 0xFF);
    lcd_send_byte(ye >> 8);
    lcd_send_byte(ye & 0xFF);

    lcd_send_cmd(0x2C);
}

static void lcd_gc9a01_init(void) {
    // Hardware reset
    gpio_set_level(DISPLAY_RST_IO, 1);
    vTaskDelay(pdMS_TO_TICKS(10));
    gpio_set_level(DISPLAY_RST_IO, 0);
    vTaskDelay(pdMS_TO_TICKS(10));
    gpio_set_level(DISPLAY_RST_IO, 1);
    vTaskDelay(pdMS_TO_TICKS(120));

    // Inter register enable 1 & 2
    lcd_send_cmd(0xFE);
    lcd_send_cmd(0xEF);

    // TE: scan frame sync
    lcd_send_cmd(0x35); lcd_send_byte(0x00);

    // Frame rate = 60Hz
    lcd_send_cmd(0xE8); lcd_send_byte(0x12); lcd_send_byte(0x00);

    // Power control
    lcd_send_cmd(0x64); lcd_send_byte(0x03);
    lcd_send_cmd(0x65); lcd_send_byte(0x06);
    lcd_send_cmd(0x66); lcd_send_byte(0x07);
    lcd_send_cmd(0x67); lcd_send_byte(0x20);
    lcd_send_cmd(0x68); lcd_send_byte(0x0D);

    // Pixel format: 16-bit RGB565
    lcd_send_cmd(0x3A); lcd_send_byte(0x05);

    // Memory access control
    lcd_send_cmd(0x36); lcd_send_byte(0x00);

    // Gamma
    lcd_send_cmd(0x26); lcd_send_byte(0x01);

    // Brightness
    lcd_send_cmd(0x51); lcd_send_byte(0xFF);

    // Display inversion on (per GC9A01 datasheet suggestion)
    lcd_send_cmd(0x21);

    // Sleep out
    lcd_send_cmd(0x11);
    vTaskDelay(pdMS_TO_TICKS(120));

    // Display on
    lcd_send_cmd(0x29);
    vTaskDelay(pdMS_TO_TICKS(20));

    ESP_LOGI(TAG, "GC9A01 init complete");
}

// ---------------------------------------------------------------------------
// Backlight PWM
// ---------------------------------------------------------------------------
static void lcd_backlight_init(void) {
    ledc_timer_config_t timer = {
        .speed_mode = LEDC_LOW_SPEED_MODE,
        .duty_resolution = LEDC_TIMER_10_BIT,
        .timer_num = LEDC_TIMER_0,
        .freq_hz = 5000,
        .clk_cfg = LEDC_AUTO_CLK,
    };
    ledc_timer_config(&timer);

    ledc_channel_config_t ch = {
        .gpio_num = DISPLAY_BL_IO,
        .speed_mode = LEDC_LOW_SPEED_MODE,
        .channel = LEDC_CHANNEL_0,
        .timer_sel = LEDC_TIMER_0,
        .duty = 512,  // 50%
        .hpoint = 0,
    };
    ledc_channel_config(&ch);
    ESP_LOGI(TAG, "Backlight PWM on GPIO %d", DISPLAY_BL_IO);
}

// ---------------------------------------------------------------------------
// LVGL display flush callback
// ---------------------------------------------------------------------------
static void lcd_lvgl_flush_cb(lv_display_t *disp, const lv_area_t *area,
                              uint8_t *px_map) {
    uint16_t w = area->x2 - area->x1 + 1;
    uint16_t h = area->y2 - area->y1 + 1;

    lcd_set_window(area->x1, area->y1, area->x2, area->y2);

    lcd_dc_data();
    lcd_cs_low();

    // SPI max transaction is 4092 bytes; chunk if needed
    size_t total = (size_t)w * h * 2;
    size_t offset = 0;
    while (offset < total) {
        size_t chunk = total - offset;
        if (chunk > 4092) chunk = 4092;
        lcd_spi_send(px_map + offset, chunk);
        offset += chunk;
    }

    lcd_cs_high();
    lv_display_flush_ready(disp);
}

// ---------------------------------------------------------------------------
// FreeRTOS tick source for LVGL
// ---------------------------------------------------------------------------
static void lvgl_tick_timer_cb(TimerHandle_t unused) {
    lv_tick_inc(LVGL_TICK_MS);
}

// ---------------------------------------------------------------------------
// Public API
// ---------------------------------------------------------------------------
void lcd_init(void) {
    // 1. GPIO: CS, DC, RST
    gpio_config_t io = {
        .pin_bit_mask = (1ULL << DISPLAY_CS_IO) | (1ULL << DISPLAY_DC_IO)
                      | (1ULL << DISPLAY_RST_IO),
        .mode = GPIO_MODE_OUTPUT,
        .pull_up_en = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    gpio_config(&io);
    lcd_cs_high();

    // 2. SPI bus
    spi_bus_config_t bus = {
        .mosi_io_num = DISPLAY_MOSI_IO,
        .miso_io_num = -1,  // no read
        .sclk_io_num = DISPLAY_SCLK_IO,
        .quadwp_io_num = -1,
        .quadhd_io_num = -1,
        .max_transfer_sz = 4092,
    };
    spi_bus_initialize(SPI2_HOST, &bus, SPI_DMA_CH_AUTO);

    // 3. SPI device
    spi_device_interface_config_t dev = {
        .mode = 0,
        .clock_speed_hz = 40 * 1000 * 1000,  // 40 MHz
        .spics_io_num = -1,  // manual CS
        .queue_size = 1,
    };
    spi_device_acquire_bus(s_spi, SPI2_HOST);  // prevent other device usage
    spi_bus_add_device(SPI2_HOST, &dev, &s_spi);

    // 4. GC9A01 init
    lcd_gc9a01_init();

    // 5. Backlight
    lcd_backlight_init();

    // 6. LVGL init
    lv_init();

    // 7. Display
    static uint8_t lvgl_buf[LCD_H_RES * LVGL_BUF_LINES * 2];  // RGB565
    lv_display_t *disp = lv_display_create(LCD_H_RES, LCD_V_RES);
    lv_display_set_flush_cb(disp, lcd_lvgl_flush_cb);
    lv_display_set_buffers(disp, lvgl_buf, NULL, sizeof(lvgl_buf),
                           LV_DISPLAY_RENDER_MODE_PARTIAL);

    // 8. Tick source
    TimerHandle_t tick_timer = xTimerCreate(
        "lvgl_tick", pdMS_TO_TICKS(LVGL_TICK_MS), pdTRUE, NULL,
        lvgl_tick_timer_cb);
    xTimerStart(tick_timer, 0);

    // 9. Default theme
    lv_theme_default_init(disp, lv_palette_main(LV_PALETTE_BLUE),
                          lv_palette_main(LV_PALETTE_GREEN),
                          false, LV_FONT_DEFAULT);

    // 10. UI
    lcd_ui_init();

    ESP_LOGI(TAG, "LCD + LVGL ready");
}

void lcd_task(void *arg) {
    while (1) {
        // LVGL timer handler (call every ~5ms)
        uint32_t delay = lv_timer_handler();
        if (delay > 100) delay = 100;
        if (delay < 1)  delay = 1;
        vTaskDelay(pdMS_TO_TICKS(delay));
    }
}
```

- [ ] **Step 2: Commit**

```bash
git add firmware/main/lcd.c
git commit -m "feat: add GC9A01 SPI driver + LVGL display init in lcd.c"
```

---

### Task 5: ESP32 - lcd_ui.h + lcd_ui.c (LVGL widgets)

**Files:**
- Create: `firmware/main/lcd_ui.h`
- Create: `firmware/main/lcd_ui.c`

- [ ] **Step 1: Write lcd_ui.h**

```c
#ifndef LCD_UI_H
#define LCD_UI_H

void lcd_ui_init(void);
void lcd_ui_update_window(const char *name);
void lcd_ui_update_tokens(int session_total, int daily_total, int daily_limit);

#endif
```

- [ ] **Step 2: Write lcd_ui.c**

```c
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
    if (n >= 1'000'000) {
        snprintf(buf, len, "%.1fM", n / 1'000'000.0);
    } else if (n >= 1'000) {
        snprintf(buf, len, "%dK", n / 1'000);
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
```

- [ ] **Step 3: Commit**

```bash
git add firmware/main/lcd_ui.h firmware/main/lcd_ui.c
git commit -m "feat: add LVGL dashboard UI widgets (label + arc)"
```

---

### Task 6: ESP32 - ws_client.h/c modifications

**Files:**
- Modify: `firmware/main/ws_client.h`
- Modify: `firmware/main/ws_client.c`

- [ ] **Step 1: Add lcd_update_t types and lcd_queue parameter to ws_client.h**

**Edit `firmware/main/ws_client.h`**: add `lcd_update_t` after the `led_event_t` enum, and update `ws_client_init` signature.

The current file has typedefs for `cmd_event_t` and `led_event_t`, then `ws_client_init`. Add after the `led_event_t` enum (around line 21):

```c
// LCD dashboard update types
typedef enum {
    LCD_UPDATE_WINDOW = 0,
    LCD_UPDATE_TOKENS,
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
    };
} lcd_update_t;

typedef int (*ws_audio_read_cb_t)(uint8_t *buf, int max_len);

void ws_client_init(ws_audio_read_cb_t audio_read_cb,
                    QueueHandle_t cmd_queue,
                    QueueHandle_t led_queue,
                    QueueHandle_t lcd_queue);
```

Note: the old `ws_client_init` line with only `cmd_queue, led_queue` is replaced. Also note `ws_audio_read_cb_t` moved after the new types.

- [ ] **Step 2: Update ws_client.c — add s_lcd_queue and handle new message types**

**Edit `firmware/main/ws_client.c`**:

First, add `s_lcd_queue` static variable (after `s_led_queue`, around line 16):

```c
static QueueHandle_t s_lcd_queue = NULL;
```

Update `ws_client_init` (line 143-148). **Find**:
```c
void ws_client_init(ws_audio_read_cb_t audio_read_cb,
                    QueueHandle_t cmd_queue,
                    QueueHandle_t led_queue) {
    s_audio_read_cb = audio_read_cb;
    s_cmd_queue = cmd_queue;
    s_led_queue = led_queue;
}
```

**Replace with**:
```c
void ws_client_init(ws_audio_read_cb_t audio_read_cb,
                    QueueHandle_t cmd_queue,
                    QueueHandle_t led_queue,
                    QueueHandle_t lcd_queue) {
    s_audio_read_cb = audio_read_cb;
    s_cmd_queue = cmd_queue;
    s_led_queue = led_queue;
    s_lcd_queue = lcd_queue;
}
```

Add two new message handlers in `handle_text()`. **Find** the `result` handler block (around line 62-69):

```c
    } else if (strcmp(type_str, "result") == 0) {
```

**Insert before that line**:

```c
    } else if (strcmp(type_str, "window_info") == 0) {
        cJSON *name = cJSON_GetObjectItem(root, "name");
        if (s_lcd_queue) {
            lcd_update_t upd = { .type = LCD_UPDATE_WINDOW };
            const char *n = (name && cJSON_IsString(name))
                            ? name->valuestring : "";
            strlcpy(upd.window_name, n, sizeof(upd.window_name));
            xQueueSend(s_lcd_queue, &upd, 0);
        }
    } else if (strcmp(type_str, "token_usage") == 0) {
        if (s_lcd_queue) {
            lcd_update_t upd = { .type = LCD_UPDATE_TOKENS };
            cJSON *st = cJSON_GetObjectItem(root, "session_total");
            cJSON *dt = cJSON_GetObjectItem(root, "daily_total");
            cJSON *dl = cJSON_GetObjectItem(root, "daily_limit");
            upd.tokens.session_total = (st && cJSON_IsNumber(st)) ? st->valueint : 0;
            upd.tokens.daily_total   = (dt && cJSON_IsNumber(dt)) ? dt->valueint : 0;
            upd.tokens.daily_limit   = (dl && cJSON_IsNumber(dl)) ? dl->valueint : 0;
            xQueueSend(s_lcd_queue, &upd, 0);
        }
```

Also need to include `string.h` — already done (line 7). Add include for the new types comes from `ws_client.h` which is already included.

- [ ] **Step 3: Commit**

```bash
git add firmware/main/ws_client.h firmware/main/ws_client.c
git commit -m "feat: add window_info/token_usage handlers + lcd_queue to ws_client"
```

---

### Task 7: ESP32 - main.c + CMakeLists.txt + idf_component.yml

**Files:**
- Modify: `firmware/main/main.c`
- Modify: `firmware/main/CMakeLists.txt`
- Create: `firmware/main/idf_component.yml`
- Modify: `firmware/sdkconfig.defaults`

- [ ] **Step 1: Add lcd_queue, lcd_init, and lcd_task to main.c**

**Edit `firmware/main/main.c`**:

Add include (after existing includes, line 14):
```c
#include "lcd.h"
#include "lcd_ui.h"
```

Add `lcd_queue` declaration (after `led_queue`, line 32):
```c
static QueueHandle_t lcd_queue;  // lcd_update_t: ws_client_task → lcd_task
```

Add lcd_queue creation (after existing queue creation, line 125):
```c
lcd_queue = xQueueCreate(10, sizeof(lcd_update_t));
```

Add lcd_init + lcd_task (before ES8311 init, after WiFi connection block, around line 139):
```c
// 5.5. LCD + LVGL
lcd_init();
xTaskCreate(lcd_task, "lcd_task", 8192, NULL, 4, NULL);
```

Update `ws_client_init` call (line 151). **Find**:
```c
ws_client_init(ws_audio_read, cmd_queue, led_queue);
```

**Replace with**:
```c
ws_client_init(ws_audio_read, cmd_queue, led_queue, lcd_queue);
```

- [ ] **Step 2: Update CMakeLists.txt**

**Edit `firmware/main/CMakeLists.txt`**:

```cmake
idf_component_register(
    SRCS
        "main.c"
        "board_pins.h"
        "app_config.h"
        "ring_buffer.c"
        "wifi_mgr.c"
        "led.c"
        "button.c"
        "es8311_audio.c"
        "ws_client.c"
        "lcd.c"
        "lcd_ui.c"
    INCLUDE_DIRS "."
    REQUIRES nvs_flash esp_wifi esp_websocket_client driver json lvgl
)
```

Only changes: added `lcd.c` and `lcd_ui.c` to SRCS, added `lvgl` to REQUIRES.

- [ ] **Step 3: Create idf_component.yml for LVGL dependency**

```yaml
dependencies:
  lvgl/lvgl: ">=9.0,<10.0"
```

- [ ] **Step 4: Update sdkconfig.defaults (LVGL needs more stack for lcd_task)**

Append to `firmware/sdkconfig.defaults`:
```
# LVGL display
CONFIG_LV_COLOR_DEPTH_16=y
CONFIG_LV_USE_PERF_MONITOR=n
CONFIG_LV_MEM_CUSTOM=n
```

- [ ] **Step 5: Commit**

```bash
git add firmware/main/main.c firmware/main/CMakeLists.txt \
        firmware/main/idf_component.yml firmware/sdkconfig.defaults
git commit -m "feat: integrate LCD into main.c, add LVGL to build system"
```

---

### Task 8: Build and verify

**Files:** (none — verification only)

- [ ] **Step 1: Install LVGL component**

```bash
cd firmware
idf.py add-dependency lvgl/lvgl
```

Expected: LVGL component downloaded to `managed_components/lvgl__lvgl/`.

- [ ] **Step 2: Set target and build**

```bash
idf.py set-target esp32s3
idf.py build
```

Expected: compilation succeeds with no errors. Warnings about unused variables in LVGL headers are OK.

- [ ] **Step 3: Check firmware size**

```bash
idf.py size-components
```

Verify: firmware fits in 16MB Flash. LVGL adds ~200-300KB to the binary.

- [ ] **Step 4: Flash and monitor**

```bash
idf.py flash monitor
```

Expected:
- Serial output: "LCD + LVGL ready"
- Serial output: "UI widgets created"
- GC9A01 screen lights up with black background
- "---" at top, "0" in center, arc at bottom

- [ ] **Step 5: Test with server**

```bash
cd server
pip install pygetwindow PyYAML
python -m server.main
```

Then on ESP32 serial:
- After WebSocket connects, watch for "Dashboard collector started" in server logs
- Open a different window (e.g. Chrome) → ESP32 LCD should show "Chrome" at top
- Simulate token usage via ccsswitch → arc should update

- [ ] **Step 6: Commit (if any fixes applied)**

```bash
git add -A
git commit -m "chore: build verification fixes"
```

---

## Build Dependency Order

```
Task 1 (dashboard.py)  ──┐
                          ├── Task 2 (config.yaml + main.py integration)
Task 3 (lcd.h)         ──┐
                          ├── Task 4 (lcd.c) ──┐
Task 5 (lcd_ui.h/c)    ────────────────────────┤
Task 6 (ws_client mods) ────────────────────────┤
                                                 ├── Task 7 (main.c + CMake)
                                                 │
Task 8 (build) ←─────────────────────────────────┘
```

Tasks 1, 3, 6 can be executed in parallel. Tasks 4, 5, 7 are sequential. Task 2 depends on 1. Task 8 depends on all.
