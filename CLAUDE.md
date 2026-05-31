# PressVox — AI 语音小键盘

ESP32-S3 语音输入终端 + PC 端 WebSocket/Whisper/Agent 服务。通过 Wi-Fi 将麦克风音频推送到电脑端转写，结果交给 AI Agent。GC9A01 圆屏仪表盘实时显示窗口名和 Token 用量，录音时全屏显示绿色扩散波纹动画。

## 分工与边界

- **ESP32 固件**：`firmware/` 目录下，ESP-IDF v5.5.4 C 项目，ES8311 I2S 采集、WebSocket 推流、按键扫描、LED 指示、GC9A01 仪表盘 + 录音波纹动画。固件已完整实现，编译通过生成 `PressVox-esp32s3.bin`（~1.39MB）
- **PC 端服务**：`server/` 目录下（待后续实现），Python/FastAPI + WebSocket + Whisper 引擎

## 技术栈与约定

- **Server**: Python 3.11+, FastAPI + uvicorn (ASGI), pyautogui, sqlite3
- **Firmware**: ESP-IDF v5.5.4, C (gnu17), esp_codec_dev, esp_websocket_client, cJSON, LVGL v9.x, FreeRTOS
- 跨平台 Server：macOS (Apple Silicon) + Windows (i5-13490, RTX 3060Ti)
- WebSocket 协议 v1.4：binary 帧传 PCM (4B session_id + int16 samples)，text JSON 传控制信号 + 仪表盘数据 + telemetry 遥测
- 音频格式：16kHz / 16bit / Mono PCM，20ms 一帧 = 640 bytes
- ESP32 单按键交互：短按切换录音、双击 Agent 发送、长按取消（本地丢弃 buffer）
- Telemetry：每 5s 上报 uptime_s / wifi_rssi / fw_version，供上位机监控

## Whisper 引擎规则

- macOS：`mlx-whisper`，模型 `mlx-community/distil-large-v3`
- Windows：`faster-whisper`，模型 `large-v3`（CTranslate2, float16, CUDA）
- 两个平台都 fallback 到 OpenAI Whisper API（需 `OPENAI_API_KEY` 环境变量）
- 启动时自动探测，失败则输出安装指引

## 项目结构

```
PressVox-esp32s3/
├── server/                      # PC 端服务
│   ├── server/
│   │   ├── main.py              # FastAPI + WebSocket endpoint + 流式协程
│   │   ├── session.py           # Session 状态机 (IDLE→RECORDING→TRANSCRIBING)
│   │   ├── silence_detector.py  # RMS 静音检测（语句边界切分）
│   │   ├── audio.py             # PCM 缓冲 → WAV 写入 + slice()
│   │   ├── transcriber.py       # Whisper 引擎探测 + 转写
│   │   ├── output.py            # typewrite_text() / paste_text() / execute_agent()
│   │   ├── dashboard.py         # DashboardCollector: 窗口轮询 + SQLite → WS 推送
│   │   └── config.py            # 常量：端口、模型名、采样率、静音阈值等
│   ├── config.yaml              # 用户配置（ccswitch DB 路径、daily_limit 等）
│   ├── requirements.txt
│   └── tests/                   # 52 tests (pytest)
├── firmware/                    # ESP32-S3 固件（ESP-IDF v5.5.4 C 项目）
│   ├── CMakeLists.txt           # 项目入口：project(PressVox-esp32s3)
│   ├── partitions.csv           # 16MB Flash 分区表（3MB factory）
│   ├── sdkconfig.defaults       # FreeRTOS/SPIRAM/LVGL/WiFi Kconfig 预设
│   └── main/
│       ├── CMakeLists.txt       # 组件注册（9 个 .c 源文件）
│       ├── idf_component.yml    # 托管依赖：lvgl, esp_websocket_client, esp_codec_dev
│       ├── main.c               # 入口：6 个 FreeRTOS 任务 + 3 个 Queue 模块串联
│       ├── board_pins.h         # GPIO 宏定义（I2C/I2S/Button/LED/Display）
│       ├── app_config.h         # Wi-Fi/服务器/音频 + FW_VERSION + TELEMETRY_MS
│       ├── ring_buffer.c/h      # 线程安全 Ring Buffer（200ms，portMUX 保护）
│       ├── wifi_mgr.c/h         # Wi-Fi STA 连接 + 自动重连 + v5.5 弱符号桩
│       ├── led.c/h              # LED 7 种状态模式（FreeRTOS task 渲染）
│       ├── button.c/h           # GPIO 中断 + 去抖 + 短按/双击/长按 → cmd_event_t 映射
│       ├── es8311_audio.c/h     # ES8311 codec + I2S DMA 采集（RX only）
│       ├── ws_client.c/h        # WebSocket 客户端 + 协议 + binary 帧 + telemetry
│       ├── lcd.c/h              # GC9A01 SPI + LVGL display driver + lcd_queue 消费
│       └── lcd_ui.c/h           # LVGL 控件（窗口名 + Token arc + 配额环 + 录音波纹动画）
├── docs/
│   ├── architecture.md          # 系统架构、数据流、模块关系总览
│   ├── application-guide.md     # 安装、配置、启动、联调指南
│   ├── protocol.md              # ESP32 ↔ Server WebSocket 协议规范 v1.4
│   └── superpowers/             # 设计规格 + 实施计划
└── CLAUDE.md
```

Server 启动：`python3 -m server.main`，监听 `ws://0.0.0.0:8765/ws`，health check `GET /health`。
Firmware 构建：`export IDF_PATH=~/.espressif/v5.5.4/esp-idf && source $IDF_PATH/export.sh && cd firmware && idf.py set-target esp32s3 && idf.py build`。**必须使用 `.espressif/v5.5.4` 管理的 ESP-IDF (clean submodules)，`~/esp/esp-idf` 的子模块可能处于 dirty 状态导致 WiFi 初始化失败。**

## 关键约束

- MVP 不支持多客户端并发（单 session）
- 流式转写：语句边界检测（RMS 静音检测）→ 增量转写 → typewrite 逐字输入
- 不做 GUI、不做历史持久化、不做 BLE HID
- 临时 WAV 文件写系统临时目录
- ESP32 固件需在烧录前修改 `app_config.h` 中的 Wi-Fi SSID/密码/服务器 IP
- Dashboard 功能可选：无 GC9A01 硬件时 LCD 初始化无影响；无 `config.yaml` 时 Server 端自动禁用数据推送
- WiFi 库弱符号桩函数：`esp_wifi_sta_get_rsnxe` / `esp_wifi_skip_supp_pmkcaching`（v5.4 WiFi blob 兼容 v5.5 wpa_supplicant）

## 深入文档

- 架构总览：[docs/architecture.md](docs/architecture.md)
- 应用指南：[docs/application-guide.md](docs/application-guide.md)
- ESP32 对接协议 v1.4：[docs/protocol.md](docs/protocol.md)
- ESP32 新功能说明：[docs/esp32-new-features.md](docs/esp32-new-features.md)
- ESP32 固件计划：[docs/superpowers/plans/2026-05-28-esp32-firmware-mvp.md](docs/superpowers/plans/2026-05-28-esp32-firmware-mvp.md)
- LCD 仪表盘计划：[docs/superpowers/plans/2026-05-28-lcd-dashboard-plan.md](docs/superpowers/plans/2026-05-28-lcd-dashboard-plan.md)
- LCD 录音波纹设计：[docs/superpowers/specs/2026-05-29-lcd-recording-ripple-design.md](docs/superpowers/specs/2026-05-29-lcd-recording-ripple-design.md)
- LCD 录音波纹计划：[docs/superpowers/plans/2026-05-29-lcd-recording-ripple-plan.md](docs/superpowers/plans/2026-05-29-lcd-recording-ripple-plan.md)

## VS Code 配置

- **推荐**使用多根工作区文件 `pressvox.code-workspace`：`File → Open Workspace from File`，ESP32 固件目录为第一个文件夹，ESP-IDF 扩展命令在此目录下正常工作
- IntelliSense 通过 `compile_commands.json` 自动解析 ESP-IDF 头文件（`C_Cpp.default.compileCommands` 配置）
- 若直接从文件夹打开（非 workspace），ESP-IDF 扩展在根目录找不到 `CMakeLists.txt` 会报错
