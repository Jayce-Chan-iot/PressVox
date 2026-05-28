# PressVox — AI 语音小键盘

ESP32-S3 语音输入终端 + PC 端 WebSocket/Whisper/Agent 服务。通过 Wi-Fi 将麦克风音频推送到电脑端，服务端实时转写为文本并自动输入到 Claude Code 对话框。GC9A01 圆形 LCD 仪表盘实时显示当前目标窗口、Token 用量和每日配额进度。

## 架构概览

```
┌──────────────────────────────────────────────────────────────────┐
│                         PC 端 (Windows/macOS)                     │
│  ┌──────────┐   ┌──────────────────┐   ┌──────────────────┐     │
│  │ ccsswitch │   │   PressVox Server    │   │   Claude Code    │     │
│  │  token 记录 │◀──│ (FastAPI+uvicorn)│──▶│   对话框输入      │     │
│  └──────────┘   │  · Whisper 转写   │   └──────────────────┘     │
│                  │  · Dashboard 推送 │                            │
│                  │  ws://:8765/ws   │                            │
│                  └────────┬─────────┘                            │
└───────────────────────────┼──────────────────────────────────────┘
                            │ WiFi (2.4GHz)
                            ▼
┌──────────────────────────────────────────────────────────────────┐
│                      ESP32-S3 (Moji 小智衍生版)                    │
│  ┌──────────┐  ┌───────────┐  ┌──────────────────────────┐     │
│  │  ES8311   │  │  ws_client │  │  GC9A01 240×240 圆屏     │     │
│  │  音频采集  │  │  WebSocket │  │  · 窗口名 + Token + 配额  │     │
│  │  16k/16bit│  │  协议对接  │  │  · LVGL 驱动             │     │
│  └──────────┘  └───────────┘  └──────────────────────────┘     │
│  单按键 (短按/双击/长按)  ·  LED 状态指示 (GPIO21)              │
└──────────────────────────────────────────────────────────────────┘
```

## 快速开始

### PC 服务端

```bash
# 安装依赖
pip3 install -r server/requirements.txt

# macOS（M 系列芯片）
pip3 install 'mlx-whisper[mlx]'

# Windows（CUDA GPU）
pip3 install faster-whisper

# 启动服务
python3 -m server.main
```

服务启动后监听 `ws://0.0.0.0:8765/ws`，health check `GET /health`。

### Dashboard（可选）

配置 `server/config.yaml` 后，服务端自动推送窗口名和 Token 用量到 ESP32 仪表盘。

### PressVox Desktop（上位机管理端）

Tauri 2.x 桌面应用，提供图形化管理界面：

```bash
cd desktop
pnpm install
pnpm tauri dev    # 开发模式
pnpm tauri build  # 生产构建
```

功能：Server 生命周期管理、Token 用量可视化、ESP32 按键映射配置、Server 日志查看、系统托盘常驻。

### ESP32 固件

```bash
cd firmware
idf.py add-dependency "espressif/esp_codec_dev"
idf.py set-target esp32s3
idf.py build
idf.py -p COM3 flash monitor
```

## 项目结构

```
PressVox /
├── server/                      # PC 端服务
│   ├── server/
│   │   ├── main.py              # FastAPI + WebSocket endpoint + 流式协程
│   │   ├── session.py           # Session 状态机 (IDLE→RECORDING→TRANSCRIBING)
│   │   ├── silence_detector.py  # RMS 静音检测（语句边界切分）
│   │   ├── audio.py             # PCM 缓冲 → WAV 写入
│   │   ├── transcriber.py       # Whisper 引擎探测 + 转写
│   │   ├── output.py            # typewrite / paste / Agent 执行
│   │   ├── dashboard.py         # 仪表盘数据采集（窗口 + Token）
│   │   └── config.py            # 配置常量
│   ├── config.yaml              # 用户配置（ccswitch DB 路径等）
│   ├── requirements.txt
│   └── tests/                   # 52 tests (pytest)
├── desktop/                     # Tauri 2.x 桌面管理端
│   ├── src/                     # React + TypeScript 前端
│   │   ├── components/          # Sidebar, StatusBar, TokenCard
│   │   ├── pages/               # Dashboard, ButtonConfig, Logs, Settings
│   │   └── hooks/               # useServerStatus, useConfig
│   └── src-tauri/               # Rust 后端
│       ├── Cargo.toml
│       └── src/                 # server_manager, config, ccswitch, tray, lib, main
├── firmware/                    # ESP32-S3 固件
│   ├── main/
│   │   ├── main.c               # 入口：任务创建 + 模块串联
│   │   ├── board_pins.h         # GPIO 引脚定义
│   │   ├── app_config.h         # Wi-Fi/服务器/音频 硬编码配置
│   │   ├── ring_buffer.c/h      # 线程安全 Ring Buffer
│   │   ├── wifi_mgr.c/h         # Wi-Fi STA 连接管理
│   │   ├── led.c/h              # LED 状态指示（7 种模式）
│   │   ├── button.c/h           # 按键检测（短按/双击/长按）
│   │   ├── es8311_audio.c/h     # ES8311 I2S 音频采集
│   │   ├── ws_client.c/h        # WebSocket 客户端 + 协议处理
│   │   ├── lcd.c/h              # GC9A01 SPI + LVGL 驱动
│   │   └── lcd_ui.c/h           # LVGL 仪表盘 UI 控件
│   ├── CMakeLists.txt
│   └── sdkconfig.defaults
├── docs/
│   ├── architecture.md          # 架构总览
│   ├── application-guide.md     # 安装、配置、启动、联调
│   ├── protocol.md              # ESP32 ↔ 服务端 WebSocket 协议规范
│   └── superpowers/             # 设计规格 + 实现计划
│       ├── specs/               # 4 份设计文档
│       └── plans/               # 4 份实施计划
├── README.md
└── CLAUDE.md
```

## 协议

ESP32 固件请参照 [docs/protocol.md](docs/protocol.md)（v1.4）实现对接。

## 文档

- [架构总览](docs/architecture.md) — 系统架构、数据流、模块关系
- [应用指南](docs/application-guide.md) — 安装、配置、启动、联调
- [通信协议](docs/protocol.md) — ESP32 ↔ 服务端 WebSocket 协议 v1.3
- [PC 服务端设计](docs/superpowers/specs/2026-05-27-pc-server-design.md) — 初始技术方案
- [流式转写设计](docs/superpowers/specs/2026-05-27-server-streaming-design.md) — RMS 静音检测 + 增量转写
- [ESP32 固件设计](docs/superpowers/specs/2026-05-28-esp32-firmware-mvp.md) — 固件架构 + 实施计划
- [桌面端使用指南](docs/desktop-user-guide.md) — PressVox Desktop 上位机使用说明
- [LCD 仪表盘设计](docs/superpowers/specs/2026-05-28-lcd-dashboard-design.md) — GC9A01 + LVGL + Token 可视化

## 运行测试

```bash
python3 -m pytest server/tests/ -v
```
