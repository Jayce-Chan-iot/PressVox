# PressVox LCD Dashboard 设计文档

版本：1.0 | 日期：2026-05-28 | 平台：Moji 小智 AI 衍生版 (ESP32-S3 + ES8311 + GC9A01)

---

## 1. 项目目标

在 ESP32-S3 现有 MVP 固件基础上，新增 GC9A01 圆形 LCD 仪表盘功能，显示：
- 当前语音输入的目标窗口名（应用名）
- 当前会话消耗的 Token 数
- 每日 Token 配额使用进度条

## 2. 数据源

### 2.1 Token 数据：ccswitch SQLite

PressVox Server 直接读取 ccsswitch 本地 SQLite 数据库，不依赖 ccsswitch 的 IPC 或 HTTP API。

ccswitch 数据库路径（Windows）：
```
C:\Users\<用户名>\AppData\Roaming\com.ccswitch.app\cc-switch.db
```

> **注意**：实际表名和字段名需等 ccsswitch 安装后 `.schema` 确认。本节假设以下关键表：

| 表 | 字段 | 说明 |
|----|------|------|
| `usage_records` | `input_tokens, output_tokens, timestamp, session_id` | 每次 API 调用的 token 记录 |
| `sessions` | `id, title, created_at, last_active_at` | 会话列表 |

查询示例：
```sql
-- 当日累计
SELECT SUM(input_tokens + output_tokens) FROM usage_records
WHERE date(timestamp/1000, 'unixepoch') = date('now');

-- 当前活跃会话
SELECT SUM(input_tokens + output_tokens) FROM usage_records
WHERE session_id = (SELECT id FROM sessions ORDER BY last_active_at DESC LIMIT 1);
```

### 2.2 窗口名数据：OS API

PressVox Server 调用 `pygetwindow.getActiveWindow()` 获取前台窗口标题，每隔 1 秒检测一次。

```python
def get_active_window_title() -> str:
    try:
        win = gw.getActiveWindow()
        if not win:
            return ""
        title = win.title.strip()
        for suffix in [" —  PressVox ", " - VSCode", " - Claude Code"]:
            title = title.replace(suffix, "")
        return title[:48]
    except Exception:
        return ""
```

## 3. 整体架构

```
┌─────────────────────────────────────────────────────────────┐
│                        PC (Windows)                         │
│  ┌──────────┐   ┌──────────────┐   ┌──────────────────┐   │
│  │ ccsswitch │   │  PressVox Server │   │   Claude Code    │   │
│  │ (Tauri)   │   │  (Python)    │   │   (VS Code)      │   │
│  │            │   │              │   │                  │   │
│  │ SQLite DB │◀──│ sqlite3 只读  │   │ ← pyautogui     │   │
│  │ usage/     │   │              │   │   typewrite()    │   │
│  │ sessions/  │   │ pygetwindow  │──│ → 取前台窗口标题  │   │
│  │ proxy_logs │   │              │   │                  │   │
│  └──────────┘   │ WebSocket :8765/ws                    │   │
│                  └──────────────┬───────────────────────┘   │
└─────────────────────────────────┼───────────────────────────┘
                                  │ WiFi
                                  ▼
┌─────────────────────────────────────────────────────────────┐
│                    ESP32-S3 (Moji)                          │
│  ┌──────────┐  ┌───────────┐  ┌────────────────────────┐   │
│  │ ws_client │  │ lcd_task  │  │ GC9A01 240×240 圆屏    │   │
│  │          │  │ (LVGL)    │  │ SPI: CS=15 DC=7        │   │
│  │ 收 JSON │─▶│           │─▶│ SCLK=16 MOSI=17 RST=18 │   │
│  │ 解析    │  │ 刷新 UI   │  │ BL=3                   │   │
│  └──────────┘  └───────────┘  └────────────────────────┘   │
└─────────────────────────────────────────────────────────────┘
```

**核心原则**：
- PressVox Server 作为唯一数据聚合层，新增 `dashboard.py` 模块
- 数据推送通过现有 WebSocket 通道，不新增连接
- ESP32 端新增 `lcd.c/h` + `lcd_ui.c/h` 两个模块
- 窗口检测 1s 间隔，SQLite 查询 2s 间隔

## 4. WebSocket 协议扩展

在现有 `docs/protocol.md` v1.2 基础上新增两种 Server → ESP32 下行消息。

### 4.1 窗口信息

```json
{
  "type": "window_info",
  "name": "Claude Code"
}
```

| 字段 | 类型 | 说明 |
|------|------|------|
| `name` | string | 前台窗口短名，去掉后缀，最长 48 字符 |

**推送时机**：前台窗口切换时立即推送（1s 检测间隔）。

### 4.2 Token 用量

```json
{
  "type": "token_usage",
  "session_total": 125000,
  "daily_total": 450000,
  "daily_limit": 1000000
}
```

| 字段 | 类型 | 说明 |
|------|------|------|
| `session_total` | int | 当前会话累计 tokens |
| `daily_total` | int | 当日所有会话累计 tokens |
| `daily_limit` | int | 用户配置的每日预算上限，0 表示无限制 |

**推送时机**：SQLite 数据变化时推送（2s 检测间隔）。

## 5. LCD UI 布局

GC9A01 圆形屏 240×240，LVGL 控件布局：

```
         ┌──────────────────────┐
        ╱     "Claude Code"      ╲       ← lv_label, 14px
       ╱      (y: 20~50)          ╲
      ╱                            ╲
     │       ┌──────────────┐       │
     │       │              │       │
     │       │    125K      │       │    ← lv_label, 32px 加粗
     │       │   tokens     │       │      自动缩单位 (K/M)
     │       │  (y: 80~140) │       │
     │       │              │       │
     │       └──────────────┘       │
     │                              │
     │       ◜───────────◝          │    ← lv_arc, 外径 200, 内径 170
     │      ◯   45%      ◯         │      240° 弧, 底部留空
     │       ◞───────────◟          │
     ╲                              ╱
      ╲   450K / 1,000,000         ╱       ← lv_label, 12px
       ╲                           ╱        当日 / 上限
        └─────────────────────────┘
```

### 控件规格

| 控件 | LVGL 类型 | 位置 | 规格 |
|------|----------|------|------|
| 窗口名 | `lv_label` | 顶部居中, y≈30 | 14px，单行，超长截断 |
| Token 数 | `lv_label` | 中部居中, y≈100 | 32px 加粗，格式化为 `125K` / `1.2M` |
| 进度弧 | `lv_arc` | 下部居中, y≈170 | 240° 弧形，底部留白放文字 |
| 百分比 | `lv_label` | 弧内居中 | 18px，`"45%"` |
| 日配额 | `lv_label` | 弧下方 | 12px，`"450K/1M"` |

### 颜色映射

| 进度区间 | 颜色 | 含义 |
|---------|------|------|
| 0-70% | 绿色 (#00FF00) | 正常 |
| 70-90% | 橙色 (#FF8800) | 警告 |
| 90-100% | 红色 (#FF0000) | 即将用尽 |

### 刷新策略

- `window_info` → 直接 `lv_label_set_text()`
- `token_usage` → `lv_label_set_text()` + `lv_arc_set_value()` + `lv_anim` 平滑过渡 (200ms)
- 无消息时 LVGL 维持当前显示，不做自刷新

## 6. LVGL + GC9A01 驱动适配

### 6.1 硬件引脚

| 信号 | GPIO | 说明 |
|------|------|------|
| SCLK | 16 | SPI 时钟 |
| MOSI | 17 | SPI 数据 (MOSI only, 不读) |
| CS | 15 | 片选 |
| DC | 7 | 数据/命令选择 |
| RST | 18 | 硬件复位 |
| BL | 3 | 背光 PWM |

SPI Host：**SPI2_HOST (FSPI)**，在 ESP32-S3 上性能最佳。

### 6.2 软件模块

| 模块 | 文件 | 职责 |
|------|------|------|
| **lcd** | `firmware/main/lcd.c/h` | GC9A01 SPI 初始化 + 背光 PWM + LVGL display driver |
| **lcd_ui** | `firmware/main/lcd_ui.c/h` | LVGL 控件创建 + `lcd_ui_update_*()` 接口 |
| **ws_client** | `firmware/main/ws_client.c/h` | 新增 `window_info` / `token_usage` 解析 + lcd_queue |
| **main.c** | `firmware/main/main.c` | 初始化 lcd + 新增 lcd_task |

### 6.3 LVGL 配置

| 参数 | 值 | 说明 |
|------|-----|------|
| 缓冲区 | `240 * 20 * 2` (RGB565) | 单 buffer 分段刷新，节省 PSRAM |
| Tick | `lv_tick_inc(5)` | FreeRTOS 5ms 定时器 |
| 颜色 | `LV_COLOR_FORMAT_RGB565` | SPI 屏标配 |
| lcd_task 栈 | 8KB | 含 LVGL 内部栈 |

### 6.4 ws_client 改动

在现有 `led_queue` 旁新增 `lcd_queue`：

```c
// ws_client.h 新增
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
```

`ws_client_init()` 签名更新：
```c
void ws_client_init(ws_audio_read_cb_t audio_read_cb,
                    QueueHandle_t cmd_queue,
                    QueueHandle_t led_queue,
                    QueueHandle_t lcd_queue);  // 新增
```

消息处理逻辑新增：
```c
if (strcmp(type_str, "window_info") == 0) {
    cJSON *name = cJSON_GetObjectItem(root, "name");
    lcd_update_t upd = { .type = LCD_UPDATE_WINDOW };
    strlcpy(upd.window_name, cJSON_IsString(name) ? name->valuestring : "",
            sizeof(upd.window_name));
    xQueueSend(s_lcd_queue, &upd, 0);
}
else if (strcmp(type_str, "token_usage") == 0) {
    lcd_update_t upd = { .type = LCD_UPDATE_TOKENS };
    upd.tokens.session_total = cJSON_GetObjectItem(root, "session_total")->valueint;
    upd.tokens.daily_total   = cJSON_GetObjectItem(root, "daily_total")->valueint;
    upd.tokens.daily_limit   = cJSON_GetObjectItem(root, "daily_limit")->valueint;
    xQueueSend(s_lcd_queue, &upd, 0);
}
```

## 7. Server 端新增模块

### 7.1 新增文件

| 文件 | 职责 |
|------|------|
| `server/server/dashboard.py` | DashboardCollector: 轮询窗口 + 读 SQLite → WebSocket 推送 |
| `server/config.yaml` | 用户配置: ccsswitch_db 路径, daily_limit, 轮询间隔 |

### 7.2 `dashboard.py` 模块

```python
"""Dashboard data collector: polls ccsswitch SQLite + active window
   and pushes updates to ESP32 via WebSocket."""

import asyncio
import sqlite3
import pygetwindow as gw
from fastapi import WebSocket


class DashboardCollector:
    def __init__(self, ccswitch_db_path: str, daily_limit: int = 1_000_000,
                 window_interval: float = 1.0, db_interval: float = 2.0):
        self._db_path = ccswitch_db_path
        self._daily_limit = daily_limit
        self._window_interval = window_interval
        self._db_interval = db_interval
        self._last_window = ""
        self._last_session = -1
        self._last_daily = -1

    def _get_active_window(self) -> str:
        try:
            win = gw.getActiveWindow()
            if not win:
                return ""
            title = win.title.strip()
            for suffix in [" —  PressVox ", " - VSCode", " - Claude Code"]:
                title = title.replace(suffix, "")
            return title[:48]
        except Exception:
            return ""

    def _read_ccswitch_usage(self) -> tuple[int, int]:
        """Returns (session_total, daily_total)."""
        try:
            conn = sqlite3.connect(self._db_path)
            cur = conn.cursor()

            # Current session
            cur.execute("""
                SELECT SUM(input_tokens + output_tokens)
                FROM usage_records
                WHERE session_id = (
                    SELECT id FROM sessions ORDER BY last_active_at DESC LIMIT 1
                )
            """)
            session_total = cur.fetchone()[0] or 0

            # Today total
            cur.execute("""
                SELECT SUM(input_tokens + output_tokens)
                FROM usage_records
                WHERE date(timestamp/1000, 'unixepoch') = date('now')
            """)
            daily_total = cur.fetchone()[0] or 0

            conn.close()
            return session_total, daily_total
        except Exception:
            return 0, 0

    async def run(self, ws: WebSocket):
        """Background coroutine: polls and pushes on change."""
        while True:
            # Window check
            win = self._get_active_window()
            if win != self._last_window:
                self._last_window = win
                try:
                    await ws.send_json({"type": "window_info", "name": win})
                except Exception:
                    return

            # Token check
            session, daily = self._read_ccswitch_usage()
            if session != self._last_session or daily != self._last_daily:
                self._last_session = session
                self._last_daily = daily
                try:
                    await ws.send_json({
                        "type": "token_usage",
                        "session_total": session,
                        "daily_total": daily,
                        "daily_limit": self._daily_limit,
                    })
                except Exception:
                    return

            await asyncio.sleep(self._window_interval)
```

### 7.3 `config.yaml`

```yaml
# PressVox Server 配置
ccswitch_db: "C:\\Users\\Administrator\\AppData\\Roaming\\com.ccswitch.app\\cc-switch.db"

dashboard:
  daily_token_limit: 1000000
  window_poll_sec: 1
  db_poll_sec: 2

transcription:
  model: "base"
  language: "zh"
```

### 7.4 main.py 集成改动

```python
# 改动约 5 行
import yaml
from dashboard import DashboardCollector

async def websocket_handler(websocket: WebSocket):
    await websocket.accept()
    config = yaml.safe_load(open("config.yaml"))
    collector = DashboardCollector(
        ccswitch_db_path=config["ccswitch_db"],
        daily_limit=config["dashboard"]["daily_token_limit"],
    )
    dashboard_task = asyncio.create_task(collector.run(websocket))
    # ... 原有 handler 逻辑 ...
```

## 8. ESP32 端启动流程变更

```
main()
  1. NVS 初始化
  2. LED + Ring Buffer 初始化
  3. 3 个 Queue 创建 (btn_queue, cmd_queue, led_queue)
  4. + lcd_queue = xQueueCreate(8, sizeof(lcd_update_t))        ← 新增
  5. LED tasks
  6. WiFi 连接
  7. + lcd_init()                                                ← 新增
  8. + xTaskCreate(lcd_task, "lcd_task", 8192, ...)             ← 新增
  9. ES8311 初始化
  10. button_init(btn_queue)
  11. button_bridge_task
  12. ws_client_init(..., lcd_queue)                             ← 签名更新
  13. audio_capture_task, button_task, ws_client_task
```

## 9. 文件变更清单

| 操作 | 文件 | 说明 |
|------|------|------|
| 新增 | `firmware/main/lcd.c` | GC9A01 SPI 初始化 + LVGL 对接 |
| 新增 | `firmware/main/lcd.h` | LCD 模块 API |
| 新增 | `firmware/main/lcd_ui.c` | LVGL 控件创建 + 更新接口 |
| 新增 | `firmware/main/lcd_ui.h` | UI 模块 API |
| 修改 | `firmware/main/ws_client.h` | 新增 `lcd_update_t` + `lcd_queue` 参数 |
| 修改 | `firmware/main/ws_client.c` | 新增 `window_info` / `token_usage` 处理 |
| 修改 | `firmware/main/main.c` | 新增 lcd_queue + lcd 初始化 + lcd_task |
| 修改 | `firmware/main/CMakeLists.txt` | 新增 lcd.c, lcd_ui.c 到编译，新增 lvgl 依赖 |
| 新增 | `server/server/dashboard.py` | 数据采集 + WebSocket 推送 |
| 新增 | `server/config.yaml` | 用户配置 |
| 修改 | `server/server/main.py` | 集成 DashboardCollector |

## 10. 风险

| 风险 | 严重度 | 缓解 |
|------|--------|------|
| ccsswitch SQLite schema 与假设不一致 | 中 | 实现前先 `.schema` 确认；用 try/except 兜底 |
| LVGL + GC9A01 初始化失败 | 中 | 参考 xiaozhi-esp32 已验证的驱动代码 |
| PSRAM 不足 (LVGL 开销) | 低 | 8MB PSRAM，LVGL 只用 ~50KB 缓冲 |
| `pygetwindow` 在 Windows 上行为异常 | 低 | try/except 返回空字符串，不影响其他功能 |
| SQLite 被 ccsswitch 锁定 | 低 | PressVox Server 只读访问，SQLite 支持并发读 |
