# PressVox WebSocket 通信协议

适用于 ESP32-S3 ↔ PC 端服务 (PressVox Server) 之间的 WebSocket 通信。

版本：1.4 | 日期：2026-05-28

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
| Text | 控制命令 / 状态响应 / 仪表盘数据 | JSON |

---

## 一、ESP32 → 服务端（上行）

### 1.1 开始录音

```json
{"type": "start"}
```

**说明**：按下按键（短按），开始录音。服务端分配 session 并切换到 RECORDING 状态。

### 1.2 音频数据帧（Binary）

```
┌─────────────────┬──────────────────────────┐
│  session_id     │  PCM samples              │
│  uint32 LE      │  int16 LE × N             │
│  4 bytes        │  N × 2 bytes              │
└─────────────────┴──────────────────────────┘
```

- **session_id**: 由 ESP32 分配的 32 位无符号整数（little-endian），用于标识发送端。**注意**：此 ID 与服务端 `start` 响应中返回的 `session_id` 是两个独立字段——前者由 ESP32 管理（当前版本服务端不校验），后者由服务端分配（用于日志追踪）
- **PCM samples**: 16kHz, 16bit, Mono PCM 原始采样数据
- **每帧时长**: 20ms → 320 samples × 2 bytes = 640 bytes
- **帧总大小**: 4 + 640 = 644 bytes

**约束**：
- 仅 RECORDING 状态接收，非 RECORDING 状态的 binary 帧被丢弃
- 不超过 4 字节的帧被丢弃并记录警告（协议头 4 字节为最小帧长）

### 1.3 停止录音

```json
{"type": "stop"}
```

**说明**：短按按键（录音中）。停止录音 + 转写剩余 → typewrite → 文字保留在对话框等用户确认。

### 1.4 Agent 动作

```json
{"type": "agent", "press": "short"}
```

**说明**：双击按键。停止录音 + 转写剩余 → typewrite 输入到对话框 → 按 Enter 发送给 AI 助手。如果当前不在 RECORDING 状态，返回错误。

### 1.5 设备遥测（v1.4 新增）

```json
{"type": "telemetry", "uptime_s": 3600, "wifi_rssi": -42, "fw_version": "v1.0"}
```

| 字段 | 类型 | 说明 |
|------|------|------|
| `uptime_s` | int | 设备运行秒数 |
| `wifi_rssi` | int | Wi-Fi 信号强度 (dBm) |
| `fw_version` | string | 固件版本号 |

**说明**：每 5 秒自动发送一次，供上位机展示硬件状态。仅 WebSocket 已连接时发送。Server 端可选处理（当前仅记录日志），无强制响应要求。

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

### 2.3 增量转写结果（流式模式）

```json
{"type": "partial_result", "text": "部分转写文本"}
```

**说明**：流式模式下，检测到语句边界后实时返回。ESP32 可选处理（例如用作 RGB 状态灯提示）。文本为本次 chunk 的完整转写结果，非增量 diff。

### 2.4 仪表盘：窗口信息

```json
{"type": "window_info", "name": "Claude Code"}
```

| 字段 | 类型 | 说明 |
|------|------|------|
| `name` | string | 前台窗口短名，去掉后缀（` —  PressVox ` / ` - VSCode` 等），最长 48 字符。窗口切换时立即推送 |

**推送时机**：前台窗口切换时（1s 检测间隔），值变化才推送。

### 2.5 仪表盘：Token 用量

```json
{"type": "token_usage", "session_total": 125000, "daily_total": 450000, "daily_limit": 1000000}
```

| 字段 | 类型 | 说明 |
|------|------|------|
| `session_total` | int | 当前会话累计 tokens |
| `daily_total` | int | 当日所有会话累计 tokens |
| `daily_limit` | int | 用户配置的每日预算上限，0 表示无限制 |

**推送时机**：SQLite 数据变化时（2s 检测间隔），值变化才推送。

### 2.6 错误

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

## 四、流式模式交互示例

```
ESP32 → Server:  {"type": "start"}
Server → ESP32:  {"type": "status", "state": "recording", "session_id": "a1b2c3d4"}

ESP32 → Server:  [Binary: 4B header + 640B PCM]  × N 帧（持续发送）
...
Server → ESP32:  {"type": "partial_result", "text": "帮我"}          ← 第一个语句边界
Server → ESP32:  {"type": "partial_result", "text": "写一个"}        ← 第二个语句边界
Server → ESP32:  {"type": "partial_result", "text": "排序函数"}      ← 第三个语句边界

ESP32 → Server:  {"type": "agent", "press": "short"}
Server → ESP32:  {"type": "status", "state": "transcribing"}
Server → ESP32:  {"type": "result", "text": "函数"}                  ← 转写剩余

（服务端自动 typewrite 最后一个 chunk + 按 Enter 发送到 Claude Code）
```

---

## 五、仪表盘数据交互示例

```
Server → ESP32:  {"type": "window_info", "name": "Claude Code"}      ← 窗口切换
Server → ESP32:  {"type": "token_usage", "session_total": 50000,
                   "daily_total": 320000, "daily_limit": 1000000}   ← Token 更新
Server → ESP32:  {"type": "window_info", "name": "Chrome"}           ← 切换到浏览器
Server → ESP32:  {"type": "token_usage", "session_total": 125000,
                   "daily_total": 450000, "daily_limit": 1000000}   ← Token 增长
```

**说明**：仪表盘消息 (`window_info` / `token_usage`) 在所有 Session 状态下均可推送，与录音状态无关。ESP32 端如无 LCD 硬件，可忽略此类消息。

---

## 六、流式转写参数

服务端使用 RMS 振幅静音检测切分语句边界，参数如下：

| 参数 | 值 | 说明 |
|------|-----|------|
| SILENCE_THRESHOLD | 300 | RMS 振幅阈值，低于此值判为静音 |
| MIN_SILENCE_FRAMES | 25 帧 | 连续静音帧数 (25 × 20ms = 500ms) |
| 最小 chunk 长度 | 1 秒 | 短于 1 秒的语音段不触发转写（避免噪音误触发） |
| STREAMING_POLL_MS | 100ms | 服务端轮询音频缓冲区的间隔 |

**对 ESP32 端的影响**：
- 说话后停顿 ≥ 500ms 会触发一次 `partial_result`，文本自动输入到 PC 光标位置（末尾带空格）
- 单次 utterance 不足 1 秒不会产生 `partial_result`，但在 stop/agent 时仍会转写剩余部分
- `partial_result` 的文本为本次 chunk 的**完整转写结果**（非增量 diff），ESP32 可用于驱动 RGB 状态灯等 UI 反馈

---

## 七、ESP32 实现注意事项

1. **session_id 说明**：binary 帧头部的 session_id 由 ESP32 自行管理（如设备 ID），当前版本服务端不校验直接跳过 4 字节头。`start` 响应中返回的 `session_id` 是服务端分配的会话标识（8 位 hex），用于日志追踪，两者互不干扰
2. **帧发送频率**：20ms 一帧（50 fps），ESP32 需持续、均匀推送 binary 帧，不要积压后批量发送
3. **不要在 TRANSCRIBING 期间发送新 start**，服务端会拒绝并返回错误
4. **按键定义**：
   - 短按（< 500ms）：未录音时 start，录音中 stop
   - 双击（两次短按 < 500ms 间隔）：agent（转写 + Enter）
   - 长按（> 2s）：cancel（ESP32 本地处理，不发消息给 Server，丢弃 buffer、s_recording=false、LED→IDLE，可直接开始新录音）
5. **仪表盘消息**：`window_info` / `token_usage` 为可选功能，无 LCD 硬件的设备可直接忽略 `type` 未知的消息
6. **WebSocket 断线**：断线后 session 自动销毁，ESP32 需重新发起 `start` 建立新会话
7. **音频参数固定**：16kHz / 16bit / Mono，不要更改
8. **电池电压检测、RGB 状态灯** 由 ESP32 端独立管理，不通过 WebSocket 传输
