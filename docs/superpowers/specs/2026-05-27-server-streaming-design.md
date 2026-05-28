# PressVox 服务端流式转写改造设计

版本：1.0 | 日期：2026-05-27 | 状态：已确认

---

## 1. 目标

将现有批量模式（说完 → 整段转写 → 一次性粘贴）改造为流式模式（边说 → 边检测语句边界 → 边转写 → 逐字输入到对话框）。

## 2. 现有 vs 目标

```
现有批量模式:
  按START → 录音累积 → 按STOP/AGENT → Whisper转写(整段) → 粘贴全文
  用户体验：没有实时反馈，不知道转写质量

目标流式模式:
  按START → 光标在对话框 → 边说边检测语句边界 → 转写 → typewrite 逐字输入
          → 按STOP → 停止，转写剩余，文字保留在对话框等确认
          → 按AGENT → 转写剩余 → 按Enter发送给Claude Code
  用户体验：实时看到转写结果
```

## 3. 架构决策

### 3.1 窗口定位
**跳过自动定位**。MVP 阶段假设用户按 START 前已手动聚焦 Claude Code 输入框。不新增窗口操作依赖。

### 3.2 音频分块策略
**语句边界检测**（基于 RMS 振幅的静音检测），而非固定时间 chunk。
- 连续静音 >= 500ms 视为语句边界
- RMS 阈值 300（可配置，基于 16-bit PCM 范围 ±32768）
- 不需要额外依赖（webrtcvad / silero-vad），纯 Python 实现
- 语句边界天然避免半句话切断，不需要 chunk 间文本去重

### 3.3 Agent 长短按
**统一行为**：short 和 long 服务端处理一致，都是 "typewrite 输入 + Enter 发送"。区分逻辑留给 ESP32 端。

### 3.4 Session 状态机
**保持三态不变**（IDLE → RECORDING → TRANSCRIBING → IDLE）。
RECORDING 期间启动后台 asyncio Task 做静音检测 + 增量转写。"转写中"不再是一个独立状态，而是 RECORDING 期间的并发行为。

```
                start + launch streaming task
IDLE ──────────────────────────────────▶ RECORDING
  ▲                                         │  │
  │                              stop/agent │  │ 后台协程:
  │                              取消协程    │  │ 检测静音边界
  │                                         │  │ → 切 chunk
  │                                         ▼  │ → 转写 → typewrite
  │                                   TRANSCRIBING
  │                                         │
  └─────────── reset ──────────────────────┘
```

## 4. 新增组件

### 4.1 SilenceDetector (`server/silence_detector.py`)

- `feed(pcm_data: bytes) -> bool` — 输入 640B PCM 帧，计算 RMS 振幅
- 连续静音帧数 >= 25（500ms / 20ms）时返回 True
- `reset()` — 重置计数器

### 4.2 AudioBuffer.slice (`server/audio.py` 新增方法)

```python
def slice(self, offset: int, length: int) -> bytes:
    """截取 [offset, offset+length) 的 PCM 数据，不修改原始 buffer"""
```

## 5. 消息行为变更

| 消息 | 现有 | 改为 |
|------|------|------|
| `start` | 开始录音 | 开始录音 + 启动静音检测 + 后台转写协程 |
| `stop` | 整段转写，发 result，不输出 | 取消后台协程 → 转写剩余 → typewrite 追加 → 文字留对话框 |
| `agent` | short=粘贴, long=claude -p | 取消后台协程 → 转写剩余 → typewrite 追加 → 按 Enter 发送 |

纯 stop（不按 agent）的语义：**停止录音，文字保留在对话框等用户确认**。

## 6. 协议新增

```json
// 服务端 → ESP32：增量转写结果（可选处理，用作状态灯提示）
{"type": "partial_result", "text": "帮我写一个"}

// 服务端 → ESP32：最终结果
{"type": "result", "text": "帮我写一个排序函数"}
```

## 7. 改动文件清单

| 文件 | 改动类型 | 说明 |
|------|---------|------|
| `server/silence_detector.py` | **新建** | 基于 RMS 的静音检测器 |
| `server/audio.py` | 修改 | 新增 `AudioBuffer.slice()` |
| `server/session.py` | 修改 | 新增 `_transcribed_offset` 等追踪字段 |
| `server/config.py` | 修改 | 新增静音检测 / 流式相关常量 |
| `server/output.py` | 修改 | 新增 `typewrite_text()` 代替部分 `paste_text()` |
| `server/main.py` | 重写核心逻辑 | `_handle_start/stop/agent` 全部改造，新增流式协程 |
| `docs/protocol.md` | 修改 | 新增 `partial_result` 消息，更新交互示例 |

## 8. 约束与风险

- `transcribe()` 在 ThreadPoolExecutor 中运行，确保每次只跑一个转写任务（executor 只有 1 worker）
- stop/agent 时 `task.cancel()` 取消后台协程，正在转写的 chunk 丢弃
- 静音阈值 300 在嘈杂环境可能需要调整
- ES32 端 I2S 采集质量会影响 RMS 检测准确性
- `pyautogui.typewrite()` 逐字符输入比粘贴慢，但对短 chunk 文本足够
- 不支持多客户端并发（MVP 单 session）
