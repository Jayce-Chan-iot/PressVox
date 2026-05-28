# PressVox 系统架构

版本：1.0 | 日期：2026-05-28

---

## 1. 概述

PressVox 是一个 AI 语音输入终端系统，由 **ESP32-S3 硬件终端** + **PC 端 WebSocket/Whisper/Agent 服务** 两部分组成。用户通过按键控制录音，语音经 Wi-Fi 推送到 PC 端实时转写，文本自动输入到 Claude Code 对话框。GC9A01 圆形 LCD 仪表盘实时显示当前窗口名、Token 用量和每日配额。

## 2. 系统架构图

```
┌──────────────────────────────────────────────────────────────────────┐
│                          PC 端 (Windows/macOS)                        │
│                                                                      │
│  ┌──────────────┐    ┌─────────────────────────┐    ┌─────────────┐ │
│  │  ccsswitch   │    │      PressVox Server          │    │  Claude Code │ │
│  │  (Tauri 桌面) │    │      (Python/FastAPI)     │    │  (VS Code)  │ │
│  │              │    │                           │    │             │ │
│  │  SQLite DB ──┼────┤ sqlite3 (只读) ──────────────→ │             │ │
│  │  · usage     │    │  DashboardCollector        │    │             │ │
│  │  · sessions  │    │                           │    │             │ │
│  └──────────────┘    │  pygetwindow ─────────────────→ │ 前台窗口标题 │ │
│                      │                           │    │             │ │
│                      │  Whisper 引擎              │    │             │ │
│                      │  · mlx-whisper (macOS)     │    │             │ │
│                      │  · faster-whisper (Win)    │    │             │ │
│                      │  · OpenAI API (fallback)   │    │             │ │
│                      │                           │    │             │ │
│                      │  pyautogui ──────────────────→ │ typewrite   │ │
│                      │                           │    │ + Enter     │ │
│                      │  WebSocket Server          │    │             │ │
│                      │  ws://0.0.0.0:8765/ws ────┼────┼─────────────┼─┐
│                      └───────────────────────────┘    └─────────────┘ │
└──────────────────────────────────────────────────────────────────────┼─
                                                                       │
                                                              WiFi (2.4GHz)
                                                                       │
┌──────────────────────────────────────────────────────────────────────┼─┐
│                     ESP32-S3 (Moji 小智衍生版)                        │ │
│                                                                      │ │
│  ┌──────────────────────────────────────────────────────────────────┐ │ │
│  │                    FreeRTOS 多任务调度                            │ │ │
│  │                                                                  │ │ │
│  │  ┌─────────────────┐   ┌────────────────┐   ┌────────────────┐  │ │ │
│  │  │ audio_cap_task  │   │  button_task   │   │  ws_client_task│  │ │ │
│  │  │ (prio 10, 4KB)  │   │  (prio 5, 3KB) │   │  (prio 5, 8KB)│  │ │ │
│  │  │                 │   │                │   │                │  │ │ │
│  │  │ ES8311 I2S DMA  │   │ GPIO ISR       │   │ WebSocket 连接 │  │ │ │
│  │  │ → Ring Buffer   │   │ → 去抖         │   │ → 协议处理    │  │ │ │
│  │  │   (每 20ms)     │   │ → 事件识别     │   │ → 帧发送      │  │ │ │
│  │  └────────┬────────┘   └───────┬────────┘   └──────┬─────────┘  │ │ │
│  │           │                    │                    │            │ │ │
│  │           ▼                    ▼                    ▼            │ │ │
│  │  ┌────────────────┐   ┌────────────────┐   ┌────────────────┐   │ │ │
│  │  │  Ring Buffer   │   │   cmd_queue    │   │  led_queue     │   │ │ │
│  │  │  (200ms 缓冲)  │   │  (btn→ws)      │   │  (ws→led)      │   │ │ │
│  │  └────────────────┘   └────────────────┘   └──────┬─────────┘   │ │ │
│  │                                                    │             │ │ │
│  │  ┌────────────────┐   ┌────────────────┐          ▼             │ │ │
│  │  │   lcd_task     │   │  led_task      │   ┌────────────────┐   │ │ │
│  │  │  (prio 4, 8KB) │   │  (prio 5, 2KB) │   │  led_ctrl_task │   │ │ │
│  │  │                │   │                │   │  (prio 5, 2KB) │   │ │ │
│  │  │ LVGL 渲染      │   │ 7 种模式渲染   │   │ queue→mode     │   │ │ │
│  │  │ lcd_queue←ws   │   │ GPIO21 控制    │   │ 桥接           │   │ │ │
│  │  └───────┬────────┘   └────────────────┘   └────────────────┘   │ │ │
│  │          │                                                       │ │ │
│  └──────────┼───────────────────────────────────────────────────────┘ │ │
│             ▼                                                         │ │
│  ┌──────────────────────┐    ┌──────────┐    ┌──────────────────┐    │ │
│  │ GC9A01 240×240 圆屏  │    │  ES8311   │    │  单按键 (GPIO0)  │    │ │
│  │ SPI: CS=15 DC=7      │    │  I2C: 0x18│    │  外接上拉        │    │ │
│  │ SCLK=16 MOSI=17      │    │  I2S DMA  │    │  短按/双击/长按  │    │ │
│  │ RST=18 BL=3          │    │  16k/16bit│    │                  │    │ │
│  └──────────────────────┘    └──────────┘    └──────────────────┘    │ │
└──────────────────────────────────────────────────────────────────────┘ │
```

## 3. 数据流

### 3.1 语音输入流（核心路径）

```
ES8311 麦克风
    │ 模拟音频
    ▼
ES8311 ADC → I2S DMA (16kHz/16bit/Mono)
    │ 每 20ms 产生 640 bytes PCM
    ▼
audio_cap_task: esp_codec_dev_read() → Ring Buffer (200ms 缓冲)
    │
    ▼
ws_client_task: rb_read_exact() → 组装 binary 帧 [4B session_id][640B PCM]
    │ WebSocket send_bin()
    ▼
PressVox Server: ws.receive() → session.audio_buf.append(raw[4:])
    │
    ▼
_streaming_transcribe(): SilenceDetector 轮询
    │ 检测到 500ms 静音边界
    ▼
_transcribe_chunk(): PCM → WAV → Whisper 转写 → 文本
    │
    ▼
typewrite_text(text + " ")  →  Claude Code 输入框
ws.send_json({"type": "partial_result", ...})  →  ESP32
```

### 3.2 仪表盘数据流

```
ccswitch SQLite                     OS 窗口系统
    │ sqlite3 只读                      │ pygetwindow
    ▼                                   ▼
DashboardCollector._read_ccswitch()   DashboardCollector._get_active_window()
    │ session_total + daily_total        │ 窗口标题
    ▼                                   ▼
值变化检测 (2s 间隔)                 值变化检测 (1s 间隔)
    │                                   │
    ▼                                   ▼
ws.send_json({type:"token_usage"})   ws.send_json({type:"window_info"})
    │                                   │
    └────────────┬──────────────────────┘
                 │ WebSocket text frame
                 ▼
ESP32 ws_client: handle_text() → cJSON 解析
    │
    ▼
lcd_queue: lcd_update_t {type, window_name / tokens}
    │
    ▼
lcd_task: lcd_ui_update_window() / lcd_ui_update_tokens()
    │
    ▼
LVGL 控件更新: lv_label_set_text() + lv_arc_set_value()
    │
    ▼
GC9A01 SPI 刷新 (lv_timer_handler → flush_cb)
```

### 3.3 按键交互流

```
GPIO0 电平变化 (active low)
    │ GPIO ISR (IRAM_ATTR)
    ▼
s_last_press_us / s_last_release_us 记录时间戳
    │
    ▼
button_task: 10ms 轮询，计算 press duration
    │
    ├─ < 50ms           → 忽略（去抖）
    ├─ 50ms ~ 500ms     → BTN_EVT_SHORT → cmd_queue
    ├─ 双击 (< 500ms)   → BTN_EVT_DOUBLE → cmd_queue
    └─ > 2000ms         → BTN_EVT_LONG → cmd_queue
                                │
                                ▼
ws_client_task: xQueueReceive(cmd_queue)
    │
    ├─ CMD_START  → send_json({"type":"start"})
    ├─ CMD_STOP   → send_json({"type":"stop"})
    ├─ CMD_AGENT  → send_json({"type":"agent","press":"short"})
    └─ CMD_CANCEL → 本地重置状态（不发消息）
```

## 4. 模块职责

### 4.1 PC Server

| 模块 | 文件 | 职责 |
|------|------|------|
| **main** | `server/server/main.py` | FastAPI app + WebSocket endpoint + 流式协程 + Dashboard 集成 |
| **session** | `server/server/session.py` | 状态机 (IDLE→RECORDING→TRANSCRIBING)，AudioBuffer 管理 |
| **silence_detector** | `server/server/silence_detector.py` | RMS 振幅静音检测，语句边界切分 |
| **audio** | `server/server/audio.py` | PCM 缓冲追加 + 按偏移量 slice |
| **transcriber** | `server/server/transcriber.py` | 引擎探测 (mlx/faster-whisper/API) + 转写调用 |
| **output** | `server/server/output.py` | typewrite_text() / paste_text() / execute_agent() |
| **dashboard** | `server/server/dashboard.py` | DashboardCollector: 窗口轮询 + SQLite 查询 → WS 推送 |
| **config** | `server/server/config.py` | 常量：端口、模型、采样率、静音阈值 |

### 4.2 ESP32 Firmware

| 模块 | 文件 | 职责 |
|------|------|------|
| **main** | `firmware/main/main.c` | 入口：NVS/WiFi/硬件初始化 → 创建 4 个 FreeRTOS 任务 |
| **ring_buffer** | `firmware/main/ring_buffer.c/h` | 线程安全环形缓冲（portMUX 自旋锁保护） |
| **wifi_mgr** | `firmware/main/wifi_mgr.c/h` | STA 模式 Wi-Fi 连接 + 断线自动重连 + EventGroup 同步 |
| **led** | `firmware/main/led.c/h` | 7 种 LED 模式渲染（FreeRTOS task） |
| **button** | `firmware/main/button.c/h` | GPIO 中断 + 去抖 + 短按/双击/长按识别 + cmd_queue 通知 |
| **es8311_audio** | `firmware/main/es8311_audio.c/h` | ES8311 codec 初始化 (I2C 0x18) + I2S DMA 采集 + Ring Buffer 写入 |
| **ws_client** | `firmware/main/ws_client.c/h` | WebSocket 连接/重连 + 协议处理 + binary 帧组装 + LED/LCD queue 通知 |
| **lcd** | `firmware/main/lcd.c/h` | GC9A01 SPI 初始化 + 背光 PWM + LVGL display driver (flush_cb) |
| **lcd_ui** | `firmware/main/lcd_ui.c/h` | LVGL 控件创建 (label + arc) + `lcd_ui_update_*()` 接口 |

## 5. 关键设计决策

### 5.1 流式转写：RMS 静音检测 vs 固定间隔

选择 **RMS 静音检测**（当前方案）而非固定时间间隔切分。原因：
- 语句边界自然（用户说完一句话停顿 → 立即转写），不打断语义
- 参数可调：`SILENCE_THRESHOLD=300`、`MIN_SILENCE_FRAMES=25` (500ms)
- 最小 chunk 1 秒过滤噪音误触发

### 5.2 服务端作为唯一数据聚合层

LCD 仪表盘的数据（ccswitch SQLite + 窗口标题）由 PressVox Server 统一采集推送，而非 ESP32 直接访问。原因：
- ESP32 不需要额外的 HTTP/SQL 客户端代码
- 数据整合在现有 WebSocket 通道，不新增连接
- 用户配置 (`config.yaml`) 集中在 PC 端管理

### 5.3 按键交互：单按键多态

使用 **一个 GPIO0 按键** 实现全部操作（而非多按键），通过按法区分：
- 短按：切换录音（最常用操作）
- 双击：Agent 发送（转写 + Enter）
- 长按：取消（ESP32 本地处理）

### 5.4 Ring Buffer 覆盖式写入

当 Ring Buffer 满时丢弃最旧数据（覆盖写入），确保延迟不累积。buffer 大小 200ms（10 帧），平衡内存和容错。

## 6. FreeRTOS 任务间通信

```
                    ┌───────── cmd_queue ─────────┐
                    ▼                             ▼
button_task ──── ws_client_task ──── led_queue ──── led_ctrl_task
    │                │                                  │
    │                │── lcd_queue ──── lcd_task        │
    │                │                       │           ▼
    │                │                       ▼       led_task
    │                │               lv_timer_handler  (GPIO21)
    │                │                    │
    ▼                ▼                    ▼
audio_cap_task  Ring Buffer          GC9A01 SPI
    │                ▲
    └────────────────┘
   (rb_write / rb_read_exact)
```

| Queue | 方向 | 数据类型 | 容量 |
|-------|------|---------|------|
| `cmd_queue` | button → ws_client | `cmd_event_t` | 10 |
| `led_queue` | ws_client → led_ctrl | `led_event_t` | 10 |
| `lcd_queue` | ws_client → lcd | `lcd_update_t` | 8 |

## 7. 技术栈汇总

| 层 | 技术 | 用途 |
|----|------|------|
| PC Server | Python 3.9+, FastAPI, uvicorn | WebSocket 服务 |
| PC ASR | mlx-whisper / faster-whisper / OpenAI API | 语音转写 |
| PC 输入 | pyautogui | 模拟键盘输入 |
| PC 窗口 | pygetwindow | 前台窗口检测 |
| PC 数据 | sqlite3 | 读取 ccsswitch 数据库 |
| ESP32 OS | FreeRTOS | 多任务调度 |
| ESP32 框架 | ESP-IDF v5.x | 构建系统 + 驱动 |
| ESP32 音频 | esp_codec_dev + ES8311 codec | I2S 采集 |
| ESP32 网络 | esp_websocket_client | WebSocket 通信 |
| ESP32 JSON | cJSON | 协议解析 |
| ESP32 显示 | LVGL v9.x + GC9A01 | 仪表盘 UI |
| 协议 | WebSocket (RFC 6455) | 数据传输 |
| 音频 | 16kHz / 16bit / Mono PCM | 音频格式 |
