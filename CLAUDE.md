# Voxa — AI 语音小键盘

ESP32-S3 语音输入终端 + PC 端 WebSocket/Whisper/Agent 服务。通过 Wi-Fi 将麦克风音频推送到电脑端转写，结果交给 AI Agent。

## 分工与边界

- **ESP32 固件**（朋友负责）：I2S 采集、WebSocket 推流、按键扫描
- **PC 端服务**（我负责）：`server/` 目录下，已实现并测试（52 tests 通过），流式转写已实现，macOS 端 mlx-whisper 已安装可用

## 技术栈与约定

- Python 3.11+, FastAPI + uvicorn (ASGI)
- 跨平台：macOS (M5) + Windows (i5-13490, RTX 3060Ti)
- MVP 阶段终端运行，核心逻辑与 UI 分离，后续可加 GUI 托盘壳
- WebSocket 协议：binary 帧传 PCM (4B session_id + int16 samples)，text JSON 传控制信号
- 音频格式：16kHz / 16bit / Mono PCM，20ms 一帧 = 640 bytes

## Whisper 引擎规则

- macOS：`mlx-whisper`，模型 `mlx-community/distil-large-v3`
- Windows：`faster-whisper`，模型 `large-v3`（CTranslate2, float16, CUDA）
- 两个平台都 fallback 到 OpenAI Whisper API（需 `OPENAI_API_KEY` 环境变量）
- 启动时自动探测，失败则输出安装指引

## 项目结构

```
Voxa/server/
├── main.py              # FastAPI app + WebSocket endpoint + 流式协程
├── session.py           # Session 状态机 (IDLE→RECORDING→TRANSCRIBING)
├── silence_detector.py  # RMS 振幅静音检测器（语句边界切分）
├── audio.py             # PCM 缓冲 → WAV 写入 + slice()
├── transcriber.py       # Whisper 引擎探测 + 转写
├── output.py            # typewrite_text() / paste_text() / execute_agent()
├── config.py            # 常量：端口、模型名、采样率、静音阈值等
└── tests/               # 52 tests (pytest)
```

启动：`python3 -m server.main`，监听 `ws://0.0.0.0:8765/ws`，health check `GET /health`。

## 关键约束

- MVP 不支持多客户端并发（单 session）
- 已实现流式转写：语句边界检测（RMS 静音检测）→ 增量转写 → typewrite 逐字输入
- 不做 GUI、不做历史持久化、不做 BLE HID
- 临时 WAV 文件写系统临时目录

## 深入文档

- 详细技术方案：[docs/superpowers/specs/2026-05-27-pc-server-design.md](docs/superpowers/specs/2026-05-27-pc-server-design.md)
- 实现计划：[docs/superpowers/plans/2026-05-27-pc-server-plan.md](docs/superpowers/plans/2026-05-27-pc-server-plan.md)
- 流式改造设计：[docs/superpowers/specs/2026-05-27-server-streaming-design.md](docs/superpowers/specs/2026-05-27-server-streaming-design.md)
- 流式改造计划：[docs/superpowers/plans/2026-05-27-server-streaming-plan.md](docs/superpowers/plans/2026-05-27-server-streaming-plan.md)
- ESP32 对接协议：[docs/protocol.md](docs/protocol.md)
