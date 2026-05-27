# Voxa WebSocket 通信协议

适用于 ESP32-S3 ↔ PC 端服务 (Voxa Server) 之间的 WebSocket 通信。

版本：1.0 | 日期：2026-05-27

---

## 连接信息

| 参数 | 值 |
|------|-----|
| 协议 | WebSocket (RFC 6455) |
| 地址 | `ws://<server_ip>:8765/ws` |
| 传输层 | TCP (Wi-Fi) |
| 编码 | 二进制帧: raw bytes / 控制帧: UTF-8 JSON |

---

## 消息格式

WebSocket 连接同时承载两种帧类型：

| 帧类型 | 用途 | 格式 |
|--------|------|------|
| Binary | 音频 PCM 数据 | `[4B header][N×2B PCM samples]` |
| Text | 控制命令 / 状态响应 | JSON |

---

## 一、ESP32 → 服务端（上行）

### 1.1 开始录音

```json
{"type": "start"}
```

**说明**：按下 BTN_START，开始录音。服务端分配 session 并切换到 RECORDING 状态。

### 1.2 音频数据帧（Binary）

```
┌─────────────────┬──────────────────────────┐
│  session_id     │  PCM samples              │
│  uint32 LE      │  int16 LE × N             │
│  4 bytes        │  N × 2 bytes              │
└─────────────────┴──────────────────────────┘
```

- **session_id**: 由 ESP32 分配的 32 位无符号整数（little-endian）
- **PCM samples**: 16kHz, 16bit, Mono PCM 原始采样数据
- **每帧时长**: 20ms → 320 samples × 2 bytes = 640 bytes
- **帧总大小**: 4 + 640 = 644 bytes

**约束**：
- 仅 RECORDING 状态接收，非 RECORDING 状态的 binary 帧被丢弃
- 短于 4 字节的帧被丢弃并记录警告

### 1.3 停止录音

```json
{"type": "stop"}
```

**说明**：按下 BTN_STOP。触发转写并通过 WebSocket 返回文本，但**不粘贴到光标**。

### 1.4 Agent 动作（BTN_AGENT）

```json
{"type": "agent", "press": "short"}
{"type": "agent", "press": "long"}
```

| press 值 | 含义 | 行为 |
|----------|------|------|
| `"short"` | 短按 BTN_AGENT | 转写 → 文本粘贴到光标（Cmd+V / Ctrl+V） |
| `"long"` | 长按 BTN_AGENT | 转写 → 调 Claude CLI 执行 → 结果粘贴到光标 |

**说明**：BTN_AGENT 同时触发停止录音 + 输出。如果当前不在 RECORDING 状态，返回错误。

---

## 二、服务端 → ESP32（下行）

### 2.1 状态通知

```json
{"type": "status", "state": "recording", "session_id": "a1b2c3d4"}
{"type": "status", "state": "transcribing"}
```

| state 值 | 含义 |
|----------|------|
| `"recording"` | 录音中，binary 帧可发送 |
| `"transcribing"` | 转写中，暂不可发送新录音 |

### 2.2 转写结果

```json
{"type": "result", "text": "转写后的文本内容"}
```

**说明**：转写成功后返回。文本自动去掉首尾空白。

### 2.3 错误

```json
{"type": "error", "message": "错误描述"}
```

常见错误场景：

| message | 原因 |
|---------|------|
| `"Invalid JSON"` | 不是合法 JSON |
| `"Session already recording"` | 正在录音，重复 start |
| `"Session is transcribing, wait for completion"` | 转写中，不能 start |
| `"No active recording to stop"` | 不在 RECORDING 状态时按 stop |
| `"No active recording for agent action"` | 不在 RECORDING 状态时按 agent |
| `"No audio recorded"` | stop 前未收到任何音频数据 |
| `"Transcription failed: ..."` | Whisper 转写出错 |
| `"Unknown message type: xxx"` | 无效的 type 字段 |

---

## 三、Session 状态机

```
                    start
    IDLE ─────────────────────▶ RECORDING
      ▲                            │
      │                   stop / agent
      │                            │
      │                            ▼
      │                      TRANSCRIBING
      │                            │
      └──────── reset ────────────┘
```

- **IDLE**: 初始状态，等待 start
- **RECORDING**: 接收 binary 音频帧
- **TRANSCRIBING**: 调用 Whisper，阻塞新的 start 请求

---

## 四、完整交互示例

```
ESP32 → Server:  {"type": "start"}
Server → ESP32:  {"type": "status", "state": "recording", "session_id": "a1b2c3d4"}

ESP32 → Server:  [Binary: 4B header + 640B PCM]  × N 帧
ESP32 → Server:  [Binary: 4B header + 640B PCM]
...

ESP32 → Server:  {"type": "agent", "press": "short"}
Server → ESP32:  {"type": "status", "state": "transcribing"}
Server → ESP32:  {"type": "result", "text": "帮我写一个排序函数"}

（服务端自动粘贴文本到光标位置）
```

---

## 五、ESP32 实现注意事项

1. **session_id** 由 ESP32 端生成并嵌入每个 binary 帧头部，MV​​P 阶段服务端不校验（单 session），但保留字段便于后续扩展
2. **不要在 TRANSCRIBING 期间发送新 start**，服务端会拒绝并返回错误
3. **BTN_STOP 长按取消** 由 ESP32 端处理（不发送任何消息，直接丢弃 buffer 重置状态）
4. **音频参数固定**：16kHz / 16bit / Mono，不要更改
5. **电池电压检测、RGB 状态灯** 由 ESP32 端独立管理，不通过 WebSocket 传输
