# PC 端服务端技术方案：WebSocket + Whisper + AI Agent

日期：2026-05-27 | 项目： PressVox AI 语音小键盘 | 阶段：MVP

---

## 1. 项目背景与分工

PressVox 是一个 ESP32-S3 AI 语音输入终端——一个带麦克风和三个按键的小键盘设备，通过 Wi-Fi WebSocket 将音频流推送到电脑端进行语音转写，最后交给 AI Agent 执行。

分工：
- **朋友**：ESP32-S3 固件（I2S 麦克风采集、WebSocket 推流、按键扫描）
- **我（chenyanyan）**：PC/Mac 端服务（WebSocket Server、Whisper 转写、AI Agent 接入）

## 2. 约束条件与需求

- **跨平台**：macOS (M5 芯片) + Windows (i5-13490, NVIDIA RTX 3060Ti 8GB)
- **上位机形态**：MVP 阶段终端命令 + 后台服务，核心逻辑与 UI 分离，后续可加 GUI 托盘壳
- **Whisper**：本地模型优先，API 兜底（混合方案）
- **Agent 接入**：短按 BTN_AGENT → 粘贴文本到光标；长按 → 调用 Claude Code CLI 执行后粘贴结果

## 3. 整体架构

```
ESP32-S3 (WebSocket Client)
         │
    Wi-Fi WebSocket
         │
┌ ─ ─ ─ ┴ ─ ─ ─ ─ ─ ─ ─ ─ ─ ─ ─ ─ ─ ─ ─ ┐
│   FastAPI Server (uvicorn, ASGI)          │
│   ├─ Session Manager (录音状态机)          │
│   ├─ Audio Pipeline (PCM 缓冲 → WAV 落盘)  │
│   ├─ Whisper Engine Selector              │
│   │    ├─ mlx-whisper (macOS M5)          │
│   │    ├─ faster-whisper (Windows CUDA)   │
│   │    └─ OpenAI API (fallback)           │
│   └─ Output Dispatcher                    │
│        ├─ pyautogui 粘贴到光标              │
│        └─ subprocess 调用 Claude CLI       │
└ ─ ─ ─ ─ ─ ─ ─ ─ ─ ─ ─ ─ ─ ─ ─ ─ ─ ─ ─ ┘
```

## 4. WebSocket 通信协议

ESP32 与服务端之间使用单一 WebSocket 连接，通过帧类型区分数据和命令。

### 4.1 音频数据帧（Binary）

| 字段 | 字节 | 说明 |
|------|------|------|
| session_id | 4 bytes | uint32，ESP32 分配 |
| pcm_samples | N×2 bytes | 16bit signed little-endian，mono |

每 20ms 发送一帧：16kHz × 0.02s × 2bytes = 640 bytes/frame。

### 4.2 控制信号帧（Text JSON）

按键事件：

```json
{"type": "start", "ts": 1700000000}
{"type": "stop",  "ts": 1700000000}
{"type": "agent", "press": "short"}
{"type": "agent", "press": "long"}
```

### 4.3 服务端响应（Text JSON）

```json
{"type": "status", "state": "recording"}
{"type": "status", "state": "transcribing"}
{"type": "result", "text": "转写文本内容"}
{"type": "error", "message": "错误描述"}
```

## 5. Session 状态机

```
                 start              stop / timeout
IDLE ──────────────────▶ RECORDING ──────────────────▶ TRANSCRIBING
  ▲                          │                              │
  │                          │ agent (同时触发 stop)          │
  │                          ▼                              │
  │                      TRANSCRIBING ──────────────────────▶ OUTPUT ──▶ IDLE
  │                          │
  └──── cancel (长按STOP) ────┘
```

- session_id 在 start 时生成，后续所有操作关联此 id
- 非 RECORDING 状态下收到的 binary 帧直接丢弃
- TRANSCRIBING 期间新 start 排队等待或直接拒绝（MVP 拒绝）

## 6. Audio Pipeline

1. 收到 binary 帧 → 校验 session_id → 追加 samples 到 `io.BytesIO` 内存缓冲
2. 收到 stop → 停止接收 → 生成 WAV header (44 bytes) + PCM data → 写入临时文件
3. 临时文件路径：`/tmp/voxa_{session_id}_{timestamp}.wav` (Unix) / `%TEMP%` (Windows)

WAV 格式：16kHz, 16bit, Mono, PCM。

## 7. Whisper Engine Selector

启动时自动检测可用引擎，优先级：本地 > API。

### 7.1 引擎选择逻辑

| 平台 | 引擎 | 模型 | 预期延迟 |
|------|------|------|----------|
| macOS | `mlx-whisper` | mlx-community/distil-large-v3 | 1-2s |
| Windows | `faster-whisper` | large-v3 (CTranslate2, float16, CUDA) | 1-2s |
| 任一平台 fallback | OpenAI Whisper API | whisper-1 | 3-5s + 网络 |

### 7.2 策略

1. 服务启动时尝试 `import mlx_whisper`（macOS）或 `from faster_whisper import WhisperModel`（Windows）
2. 成功 → 设为 active engine，缓存模型实例
3. 失败 → 检查 `OPENAI_API_KEY` 环境变量 → 可用则设为 API mode
4. 都不可用 → 启动失败，输出安装指引

## 8. Output Dispatcher

### 8.1 粘贴模式（BTN_AGENT 短按）

1. 将转写文本写入系统剪贴板 (`pyperclip`)
2. 模拟粘贴操作：
   - macOS: `pyautogui.hotkey('command', 'v')`
   - Windows: `pyautogui.hotkey('ctrl', 'v')`

### 8.2 Agent 执行模式（BTN_AGENT 长按）

1. 检查 `claude` CLI 是否可用 (`shutil.which("claude")`)
2. 调用 `subprocess.run(["claude", "-p", text], timeout=120)`
3. stdout 结果写剪贴板 → 粘贴到光标
4. stderr → 粘贴原始文本 + 错误信息

## 9. 错误处理

| 场景 | 处理 |
|------|------|
| WebSocket 断连 | 保留已缓冲 PCM，ESP32 重连后继续当前 session |
| 转写失败 (本地) | 回退到 API，API 也失败则返回错误文本，保留 WAV 可手动重试 |
| Agent 执行超时 (120s) | 粘贴原始转写文本 + 超时提示 |
| 非法状态转换 | 返回 `{"type": "error"}` JSON，记录日志 |

## 10. 项目文件结构

```
PressVox /server/
├── main.py           # FastAPI app + WebSocket endpoint + uvicorn 启动
├── session.py        # Session 类 + 状态机逻辑
├── audio.py          # PCM buffer → WAV 写入
├── transcriber.py    # Whisper 引擎探测 + 转写调用
├── output.py         # 粘贴 / Claude CLI 执行
└── config.py         # 常量：端口、模型名、采样率、超时等
```

## 11. 依赖

```
fastapi
uvicorn[standard]
pyperclip
pyautogui
# macOS only:
mlx-whisper[mlx]
# Windows only:
faster-whisper
# API fallback:
openai
```

## 12. 不做的事情（MVP 范围外）

- GUI 托盘程序
- 历史记录持久化
- BLE HID 支持
- 多客户端并发
- 流式转写（先跑通整句转写）
- 唤醒词 / VAD
