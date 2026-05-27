# Voxa — AI 语音小键盘

ESP32-S3 语音输入终端 + PC 端 WebSocket/Whisper/Agent 服务。通过 Wi-Fi 将麦克风音频推送到电脑端，服务端实时转写为文本并自动输入到 Claude Code 对话框。

## 快速开始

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

## 项目结构

```
Voxa/
├── server/                   # PC 端服务（WebSocket + Whisper + Agent）
│   ├── main.py               # FastAPI app + WebSocket endpoint + 流式协程
│   ├── session.py            # Session 状态机
│   ├── silence_detector.py   # RMS 静音检测器（语句边界切分）
│   ├── audio.py              # PCM 缓冲 → WAV 写入
│   ├── transcriber.py        # Whisper 引擎探测 + 转写
│   ├── output.py             # typewrite / paste / Agent 执行
│   ├── config.py             # 配置常量
│   └── tests/                # 52 tests (pytest)
├── docs/
│   ├── protocol.md           # ESP32 ↔ 服务端 WebSocket 协议规范
│   └── superpowers/          # 设计规格 + 实现计划
└── CLAUDE.md                 # AI 协作规则
```

## 协议

ESP32 固件请参照 [docs/protocol.md](docs/protocol.md)（v1.1）实现对接。

## 运行测试

```bash
python3 -m pytest server/tests/ -v
```
