# PressVox — AI 语音小键盘

ESP32-S3 语音输入终端 + PC 端 WebSocket/Whisper/Agent 服务。通过 Wi-Fi 将麦克风音频推送到电脑端转写，结果交给 AI Agent。GC9A01 圆屏仪表盘实时显示窗口名和 Token 用量。

## 分工与边界

- **ESP32 固件**（朋友负责实现）：`firmware/` 目录下，ESP-IDF v5.x C 项目，ES8311 I2S 采集、WebSocket 推流、按键扫描、LED 指示、GC9A01 仪表盘
- **PC 端服务**（我负责）：`server/` 目录下，已实现并测试（52 tests 通过），流式转写已实现，macOS 端 mlx-whisper 已安装可用

## 技术栈与约定

- **Server**: Python 3.9+, FastAPI + uvicorn (ASGI), pyautogui, sqlite3
- **Desktop**: Tauri 2.x, React 18 + TypeScript, Tailwind CSS v4, shadcn/ui, Recharts
- **Firmware**: ESP-IDF v5.x, C, esp_codec_dev, esp_websocket_client, cJSON, LVGL v9.x, FreeRTOS
- 跨平台 Server：macOS (Apple Silicon) + Windows (i5-13490, RTX 3060Ti)
- WebSocket 协议：binary 帧传 PCM (4B session_id + int16 samples)，text JSON 传控制信号 + 仪表盘数据
- 音频格式：16kHz / 16bit / Mono PCM，20ms 一帧 = 640 bytes
- ESP32 单按键交互：短按切换录音、双击 Agent 发送、长按取消

## Whisper 引擎规则

- macOS：`mlx-whisper`，模型 `mlx-community/distil-large-v3`
- Windows：`faster-whisper`，模型 `large-v3`（CTranslate2, float16, CUDA）
- 两个平台都 fallback 到 OpenAI Whisper API（需 `OPENAI_API_KEY` 环境变量）
- 启动时自动探测，失败则输出安装指引

## 项目结构

```
PressVox /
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
├── desktop/                     # Tauri 2.x 桌面管理端
│   ├── src/                     # React + TypeScript 前端
│   │   ├── components/          # Sidebar, StatusBar, TokenCard
│   │   ├── pages/               # Dashboard, ButtonConfig, Logs, Settings
│   │   └── hooks/               # useServerStatus, useConfig
│   └── src-tauri/               # Rust 后端
│       └── src/
│           ├── lib.rs            # Tauri commands + app setup
│           ├── main.rs           # 入口
│           ├── server_manager.rs # Python Server 子进程管理
│           ├── config.rs         # config.yaml 读写
│           ├── ccswitch.rs       # SQLite Token 用量查询
│           └── tray.rs           # 系统托盘菜单
├── firmware/                    # ESP32-S3 固件（ESP-IDF v5.x C 项目）
│   └── main/
│       ├── main.c               # 入口：4 个 FreeRTOS 任务 + 模块串联
│       ├── board_pins.h         # GPIO 宏定义（I2C/I2S/Button/LED/Display）
│       ├── app_config.h         # Wi-Fi/服务器/音频 硬编码配置
│       ├── ring_buffer.c/h      # 线程安全 Ring Buffer（200ms 缓冲）
│       ├── wifi_mgr.c/h         # Wi-Fi STA 连接 + 自动重连
│       ├── led.c/h              # LED 7 种状态模式渲染
│       ├── button.c/h           # GPIO 中断 + 去抖 + 短按/双击/长按识别
│       ├── es8311_audio.c/h     # ES8311 codec + I2S DMA 采集
│       ├── ws_client.c/h        # WebSocket 客户端 + 协议 + 二进制帧组装
│       ├── lcd.c/h              # GC9A01 SPI 初始化 + LVGL display driver
│       └── lcd_ui.c/h           # LVGL 控件（窗口名 + Token + 弧形进度条）
├── docs/
│   ├── architecture.md          # 系统架构、数据流、模块关系总览
│   ├── application-guide.md     # 安装、配置、启动、联调指南
│   ├── protocol.md              # ESP32 ↔ Server WebSocket 协议规范 v1.3
│   └── superpowers/             # 设计规格 + 实施计划
└── CLAUDE.md
```

Server 启动：`python3 -m server.main`，监听 `ws://0.0.0.0:8765/ws`，health check `GET /health`。
Firmware 构建：`cd firmware && idf.py set-target esp32s3 && idf.py build`。

## 关键约束

- MVP 不支持多客户端并发（单 session）
- 已实现流式转写：语句边界检测（RMS 静音检测）→ 增量转写 → typewrite 逐字输入
- 不做 GUI、不做历史持久化、不做 BLE HID
- 临时 WAV 文件写系统临时目录
- ESP32 固件代码在 `firmware/` 目录下，但由朋友负责烧录和硬件调试
- Dashboard 功能可选：无 `config.yaml` 时自动禁用，不影响核心语音输入

## 深入文档

- 架构总览：[docs/architecture.md](docs/architecture.md)
- PC 服务端设计：[docs/superpowers/specs/2026-05-27-pc-server-design.md](docs/superpowers/specs/2026-05-27-pc-server-design.md)
- PC 服务端计划：[docs/superpowers/plans/2026-05-27-pc-server-plan.md](docs/superpowers/plans/2026-05-27-pc-server-plan.md)
- 流式改造设计：[docs/superpowers/specs/2026-05-27-server-streaming-design.md](docs/superpowers/specs/2026-05-27-server-streaming-design.md)
- 流式改造计划：[docs/superpowers/plans/2026-05-27-server-streaming-plan.md](docs/superpowers/plans/2026-05-27-server-streaming-plan.md)
- 应用指南：[docs/application-guide.md](docs/application-guide.md)
- ESP32 对接协议：[docs/protocol.md](docs/protocol.md)
- ESP32 固件计划：[docs/superpowers/plans/2026-05-28-esp32-firmware-mvp.md](docs/superpowers/plans/2026-05-28-esp32-firmware-mvp.md)
- LCD 仪表盘设计：[docs/superpowers/specs/2026-05-28-lcd-dashboard-design.md](docs/superpowers/specs/2026-05-28-lcd-dashboard-design.md)
- LCD 仪表盘计划：[docs/superpowers/plans/2026-05-28-lcd-dashboard-plan.md](docs/superpowers/plans/2026-05-28-lcd-dashboard-plan.md)
- PressVox Desktop 设计：[docs/superpowers/specs/2026-05-28-pressvox-desktop-design.md](docs/superpowers/specs/2026-05-28-pressvox-desktop-design.md)
- PressVox Desktop 计划：[docs/superpowers/plans/2026-05-28-pressvox-desktop-plan.md](docs/superpowers/plans/2026-05-28-pressvox-desktop-plan.md)
