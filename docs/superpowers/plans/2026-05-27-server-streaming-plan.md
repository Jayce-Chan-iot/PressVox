# PressVox 服务端流式转写改造 实施计划

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** 将服务端从"整段录音 → 批量转写"改造为"边说 → 语句边界检测 → 增量转写 → typewrite 逐字输入"

**Architecture:** 新增 SilenceDetector（RMS 振幅静音检测）作为独立组件；AudioBuffer 新增 slice 方法；Session 新增流式追踪字段；output 新增 typewrite_text；main.py RECORDING 期间启动后台 asyncio Task 并发执行静音检测 + 增量转写，状态机三态不变

**Tech Stack:** Python 3.11+, asyncio, pytest, struct+math (无额外依赖)

---

## 文件结构

```
server/
├── silence_detector.py   ← 新建：RMS 静音检测器
├── audio.py              ← 修改：+ slice()
├── session.py            ← 修改：+ transcribed_offset, _transcribe_task
├── config.py             ← 修改：+ 静音/流式常量
├── output.py             ← 修改：+ typewrite_text()
├── main.py               ← 重写：流式协程 + handler 逻辑
└── tests/
    ├── test_silence_detector.py  ← 新建
    ├── test_audio.py             ← 修改：+ slice 测试
    ├── test_session.py           ← 修改：+ 流式字段测试
    ├── test_output.py            ← 修改：+ typewrite_text 测试
    └── test_integration.py       ← 修改：+ 流式集成测试
docs/
└── protocol.md            ← 修改：+ partial_result 消息
```

---

### Task 1: SilenceDetector — 新建 RMS 静音检测器

**Files:**
- Create: `server/silence_detector.py`
- Create: `server/tests/test_silence_detector.py`

- [ ] **Step 1: 编写失败测试**

```python
# server/tests/test_silence_detector.py
import struct
import math
import pytest
from server.silence_detector import SilenceDetector


def _make_frame(amplitude: int) -> bytes:
    """生成一个 20ms 16kHz 16bit mono 帧 (640 bytes = 320 samples)"""
    samples = [amplitude] * 320
    return struct.pack("<320h", *samples)


def _make_silence() -> bytes:
    return _make_frame(0)


def _make_loud() -> bytes:
    return _make_frame(1000)


class TestSilenceDetector:
    def test_silent_frame_is_silent(self):
        det = SilenceDetector(threshold=300)
        assert det.is_silent(_make_silence()) is True

    def test_loud_frame_is_not_silent(self):
        det = SilenceDetector(threshold=300)
        assert det.is_silent(_make_loud()) is False

    def test_boundary_after_speech_then_silence(self):
        det = SilenceDetector(threshold=300, min_silence_frames=25)
        # 先说 10 帧
        for _ in range(10):
            assert det.feed(False) is False  # not silent
        # 再静音 25 帧 → 触发边界
        for i in range(24):
            assert det.feed(True) is False  # not enough silence yet
        assert det.feed(True) is True  # 25th silent frame → boundary

    def test_no_boundary_without_prior_speech(self):
        det = SilenceDetector(threshold=300, min_silence_frames=25)
        # 全是静音，没有说过话 → 不触发边界
        for _ in range(30):
            assert det.feed(True) is False

    def test_reset_clears_state(self):
        det = SilenceDetector(threshold=300, min_silence_frames=25)
        for _ in range(10):
            det.feed(False)
        for _ in range(20):
            det.feed(True)
        det.reset()
        # 重置后应该像全新一样
        assert det.feed(True) is False
        assert det._silent_frames == 1
        assert det._speaking is False

    def test_boundary_only_fires_once(self):
        det = SilenceDetector(threshold=300, min_silence_frames=25)
        # Speak then silence → boundary
        for _ in range(5):
            det.feed(False)
        for _ in range(25):
            det.feed(True)  # 第 25 个触发
        # Continue silence → no more boundaries until speech resumes
        for _ in range(50):
            assert det.feed(True) is False

    def test_short_silence_no_boundary(self):
        det = SilenceDetector(threshold=300, min_silence_frames=25)
        for _ in range(5):
            det.feed(False)
        # 短暂静音 10 帧 → 回到说话 → 不触发
        for _ in range(10):
            det.feed(True)
        for _ in range(5):
            assert det.feed(False) is False
```

- [ ] **Step 2: 运行测试验证失败**

```bash
pytest server/tests/test_silence_detector.py -v
```
Expected: 全部 FAIL（模块不存在）

- [ ] **Step 3: 实现 SilenceDetector**

```python
# server/silence_detector.py
"""RMS 振幅静音检测器，用于语句边界切分。"""
from __future__ import annotations

import math
import struct


class SilenceDetector:
    """检测 speech → silence 转换，作为语句边界信号。

    每 20ms 调用 feed()，传入该帧是否静音的布尔值。
    当从"说话中"变为"连续静音 >= min_silence_frames"时返回 True。
    """

    def __init__(self, threshold: int = 300, min_silence_frames: int = 25):
        self._threshold = threshold
        self._min_silence_frames = min_silence_frames
        self._silent_frames = 0
        self._speaking = False

    def is_silent(self, pcm_frame: bytes) -> bool:
        """计算 20ms PCM 帧的 RMS 振幅，低于阈值返回 True。"""
        count = len(pcm_frame) // 2
        samples = struct.unpack(f"<{count}h", pcm_frame)
        mean_square = sum(s * s for s in samples) / count
        rms = math.sqrt(mean_square)
        return rms < self._threshold

    def feed(self, silent: bool) -> bool:
        """输入一帧的静音判断结果。返回 True 表示检测到语句边界。"""
        if silent:
            self._silent_frames += 1
            if self._speaking and self._silent_frames >= self._min_silence_frames:
                self._speaking = False
                self._silent_frames = 0
                return True
        else:
            self._silent_frames = 0
            self._speaking = True
        return False

    def reset(self) -> None:
        self._silent_frames = 0
        self._speaking = False
```

- [ ] **Step 4: 运行测试验证通过**

```bash
pytest server/tests/test_silence_detector.py -v
```
Expected: 全部 7 tests PASS

- [ ] **Step 5: 提交**

```bash
git add server/silence_detector.py server/tests/test_silence_detector.py
git commit -m "feat: add SilenceDetector for RMS-based speech boundary detection"
```

---

### Task 2: AudioBuffer.slice() — 新增 PCM 切片方法

**Files:**
- Modify: `server/audio.py`
- Modify: `server/tests/test_audio.py`

- [ ] **Step 1: 编写失败测试**

```python
# 追加到 server/tests/test_audio.py 末尾

class TestSlice:
    def test_slice_middle(self):
        buf = AudioBuffer()
        buf.append(b"\x01\x02\x03\x04\x05\x06")
        result = buf.slice(2, 4)
        assert result == b"\x03\x04\x05\x06"

    def test_slice_from_zero(self):
        buf = AudioBuffer()
        buf.append(b"\x01\x02\x03\x04")
        result = buf.slice(0, 2)
        assert result == b"\x01\x02"

    def test_slice_does_not_affect_buffer(self):
        buf = AudioBuffer()
        buf.append(b"\x01\x02\x03\x04")
        buf.slice(0, 2)
        assert buf.byte_count == 4

    def test_slice_empty_buffer(self):
        buf = AudioBuffer()
        result = buf.slice(0, 4)
        assert result == b""
```

- [ ] **Step 2: 运行测试验证失败**

```bash
pytest server/tests/test_audio.py::TestSlice -v
```
Expected: FAIL（AudioBuffer 没有 slice 方法）

- [ ] **Step 3: 实现 slice 方法**

```python
# 在 AudioBuffer 类中追加方法（server/audio.py）

def slice(self, offset: int, length: int) -> bytes:
    """截取 [offset, offset+length) 的原始 PCM，不影响 buffer。"""
    all_data = self._buf.getvalue()
    return all_data[offset:offset + length]
```

- [ ] **Step 4: 运行测试验证通过**

```bash
pytest server/tests/test_audio.py::TestSlice -v
```
Expected: 4 tests PASS

- [ ] **Step 5: 提交**

```bash
git add server/audio.py server/tests/test_audio.py
git commit -m "feat: add AudioBuffer.slice() for chunk extraction"
```

---

### Task 3: config.py + output.py — 新增配置常量与 typewrite_text

**Files:**
- Modify: `server/config.py`
- Modify: `server/output.py`
- Modify: `server/tests/test_output.py`

- [ ] **Step 1: 编写 config 变更 + 失败测试**

```python
# 追加到 server/tests/test_output.py 末尾
from unittest.mock import patch

class TestTypewriteText:
    def test_typewrite_calls_pyautogui(self):
        from server.output import typewrite_text
        with patch("pyautogui.typewrite") as mock_tw:
            typewrite_text("hello")
            mock_tw.assert_called_once_with("hello", interval=0.01)

    def test_typewrite_empty_string(self):
        from server.output import typewrite_text
        with patch("pyautogui.typewrite") as mock_tw:
            typewrite_text("")
            mock_tw.assert_not_called()
```

- [ ] **Step 2: 运行测试验证失败**

```bash
pytest server/tests/test_output.py::TestTypewriteText -v
```
Expected: FAIL（typewrite_text 不存在）

- [ ] **Step 3: 新增 config 常量 + 实现 typewrite_text**

```python
# server/config.py 末尾追加：

# --- 流式转写 ---
SILENCE_THRESHOLD: int = 300        # RMS 振幅阈值，低于此值视为静音
MIN_SILENCE_FRAMES: int = 25        # 连续静音帧数阈值 (25 × 20ms = 500ms)
STREAMING_POLL_MS: int = 100        # 流式协程轮询间隔 (毫秒)
TYPEWRITE_INTERVAL: float = 0.01    # pyautogui.typewrite 逐字间隔 (秒)
```

```python
# server/output.py 末尾追加：

def typewrite_text(text: str) -> None:
    """逐字输入文本到当前光标位置（不换行）。"""
    if not text:
        return
    pyautogui.typewrite(text, interval=0.01)
    logger.info("Typewrote %d chars", len(text))
```

- [ ] **Step 4: 运行测试验证通过**

```bash
pytest server/tests/test_output.py -v
```
Expected: 全部 7 tests PASS（原有 5 + 新增 2）

- [ ] **Step 5: 提交**

```bash
git add server/config.py server/output.py server/tests/test_output.py
git commit -m "feat: add typewrite_text() and streaming config constants"
```

---

### Task 4: Session 流式追踪字段

**Files:**
- Modify: `server/session.py`
- Modify: `server/tests/test_session.py`

- [ ] **Step 1: 编写失败测试**

```python
# 追加到 server/tests/test_session.py 末尾
import asyncio

class TestStreamingFields:
    def test_transcribed_offset_default(self):
        s = Session()
        assert s.transcribed_offset == 0

    def test_transcribed_offset_persists_across_recordings(self):
        s = Session()
        s.transcribed_offset = 4800
        assert s.transcribed_offset == 4800
        s.reset()
        assert s.transcribed_offset == 0

    def test_transcribe_task_default_none(self):
        s = Session()
        assert s._transcribe_task is None

    def test_cancel_clears_task(self):
        s = Session()
        s._transcribe_task = None  # simulate no task
        s.cancel()
        assert s.session_id is None
        assert s._state.value == 1  # IDLE
```

- [ ] **Step 2: 运行测试验证失败**

```bash
pytest server/tests/test_session.py::TestStreamingFields -v
```
Expected: FAIL（Session 没有 transcribed_offset 属性）

- [ ] **Step 3: 实现流式字段**

```python
# 修改 Session.__init__()（server/session.py）
# 在 self.audio_buf = AudioBuffer() 之后追加两行：

def __init__(self) -> None:
    self._state = SessionState.IDLE
    self.session_id: str | None = None
    self.audio_buf = AudioBuffer()
    self.transcribed_offset: int = 0   # 已转写的 PCM 字节偏移
    self._transcribe_task: object = None  # asyncio.Task | None（避免循环导入）
```

```python
# 修改 Session.reset()：在 self.audio_buf.clear() 后追加：

def reset(self) -> None:
    self.session_id = None
    self.audio_buf.clear()
    self.transcribed_offset = 0
    self._transcribe_task = None
    self._state = SessionState.IDLE
```

- [ ] **Step 4: 运行全部 session 测试**

```bash
pytest server/tests/test_session.py -v
```
Expected: 全部 PASS（原有 10 + 新增 4）

- [ ] **Step 5: 提交**

```bash
git add server/session.py server/tests/test_session.py
git commit -m "feat: add streaming tracking fields to Session"
```

---

### Task 5: main.py 流式协程 + Handler 重写

**Files:**
- Modify: `server/main.py`

这是核心改动。依赖 Task 1-4 的所有产物。

- [ ] **Step 1: 替换 _handle_start — 启动流式协程**

```python
async def _handle_start(ws: WebSocket, session: Session) -> None:
    try:
        sid = session.start()
        logger.info("Session %s started (streaming mode)", sid)
        await ws.send_json({
            "type": "status", "state": "recording", "session_id": sid
        })
        # 启动后台流式转写协程
        loop = asyncio.get_running_loop()
        session._transcribe_task = loop.create_task(
            _streaming_transcribe(ws, session)
        )
    except RuntimeError as e:
        await ws.send_json({"type": "error", "message": str(e)})
```

- [ ] **Step 2: 替换 _handle_stop — 取消协程 + 转写剩余 + typewrite**

```python
async def _handle_stop(ws: WebSocket, session: Session) -> None:
    if session.state != SessionState.RECORDING:
        await ws.send_json({
            "type": "error", "message": "No active recording to stop"
        })
        return
    await _finish_streaming(ws, session, press_enter=False)
```

- [ ] **Step 3: 替换 _handle_agent — 取消协程 + 转写剩余 + typewrite + Enter**

```python
async def _handle_agent(ws: WebSocket, session: Session, press: str) -> None:
    if session.state != SessionState.RECORDING:
        await ws.send_json({
            "type": "error", "message": "No active recording for agent action"
        })
        return
    await _finish_streaming(ws, session, press_enter=True)
```

- [ ] **Step 4: 新增 _finish_streaming — 统一的停止/Agent 收尾逻辑**

```python
async def _finish_streaming(
    ws: WebSocket, session: Session, *, press_enter: bool
) -> None:
    # 取消后台流式协程
    task = session._transcribe_task
    if task is not None:
        task.cancel()
        try:
            await task
        except asyncio.CancelledError:
            pass
        session._transcribe_task = None

    session.stop()
    await ws.send_json({"type": "status", "state": "transcribing"})
    logger.info("Finishing: transcribing remaining %d bytes...",
                session.audio_buf.byte_count - session.transcribed_offset)

    remaining_text = ""
    try:
        remaining_text = await _transcribe_remaining(session)
    except Exception as exc:
        logger.exception("Final transcription failed")
        await ws.send_json({"type": "error", "message": f"Transcription failed: {exc}"})
    finally:
        session.reset()

    if remaining_text:
        typewrite_text(remaining_text)
        await ws.send_json({"type": "result", "text": remaining_text})

    if press_enter:
        pyautogui.press("enter")
        logger.info("Pressed Enter after agent action")
```

- [ ] **Step 5: 新增 _streaming_transcribe — 后台流式协程**

```python
from concurrent.futures import ThreadPoolExecutor
from server.silence_detector import SilenceDetector
from server.output import typewrite_text
from server.config import (
    SILENCE_THRESHOLD, MIN_SILENCE_FRAMES,
    STREAMING_POLL_MS, SAMPLE_RATE, BIT_DEPTH, BYTES_PER_FRAME,
)


async def _streaming_transcribe(ws: WebSocket, session: Session) -> None:
    """后台协程：轮询新 PCM 数据，检测语句边界，增量转写并 typewrite。"""
    detector = SilenceDetector(
        threshold=SILENCE_THRESHOLD,
        min_silence_frames=MIN_SILENCE_FRAMES,
    )
    executor = ThreadPoolExecutor(max_workers=1)
    last_checked_offset = 0

    try:
        while session.state == SessionState.RECORDING:
            await asyncio.sleep(STREAMING_POLL_MS / 1000)

            new_bytes = session.audio_buf.byte_count - last_checked_offset
            if new_bytes < BYTES_PER_FRAME:
                continue

            # 逐帧喂给静音检测器
            pcm = session.audio_buf.slice(last_checked_offset, new_bytes)
            for i in range(0, len(pcm), BYTES_PER_FRAME):
                frame = pcm[i:i + BYTES_PER_FRAME]
                if len(frame) < BYTES_PER_FRAME:
                    break
                is_silent = detector.is_silent(frame)
                boundary = detector.feed(is_silent)

                if boundary:
                    # 计算边界位置：当前帧结束处
                    boundary_offset = (
                        last_checked_offset + i + BYTES_PER_FRAME
                    )
                    chunk_length = boundary_offset - session.transcribed_offset
                    if chunk_length < SAMPLE_RATE * (BIT_DEPTH // 8):  # < 1 秒音频
                        continue

                    chunk_pcm = session.audio_buf.slice(
                        session.transcribed_offset, chunk_length
                    )
                    chunk_text = await _transcribe_chunk(chunk_pcm, executor)
                    session.transcribed_offset = boundary_offset

                    if chunk_text:
                        typewrite_text(chunk_text + " ")
                        await ws.send_json({
                            "type": "partial_result", "text": chunk_text
                        })

            last_checked_offset = (
                session.audio_buf.byte_count
                - (session.audio_buf.byte_count % BYTES_PER_FRAME)
            )
    except asyncio.CancelledError:
        pass
    finally:
        executor.shutdown(wait=False)
```

- [ ] **Step 6: 新增辅助函数**

```python
import os
import wave


def _write_chunk_wav(pcm_data: bytes) -> str:
    """将 PCM 数据写入临时 WAV 文件，返回路径。"""
    filename = f"pressvox_chunk_{os.getpid()}_{id(pcm_data)}.wav"
    path = os.path.join(TEMP_DIR, filename)
    with wave.open(path, "wb") as wf:
        wf.setnchannels(CHANNELS)
        wf.setsampwidth(BIT_DEPTH // 8)
        wf.setframerate(SAMPLE_RATE)
        wf.writeframes(pcm_data)
    return path


async def _transcribe_chunk(
    pcm_data: bytes, executor: ThreadPoolExecutor
) -> str:
    """在线程池中异步转写一个 PCM chunk。"""
    wav_path = _write_chunk_wav(pcm_data)
    try:
        loop = asyncio.get_running_loop()
        return await loop.run_in_executor(executor, transcribe, wav_path, engine)
    except Exception:
        return ""
    finally:
        try:
            os.unlink(wav_path)
        except OSError:
            pass


async def _transcribe_remaining(session: Session) -> str:
    """转写 session 中剩余未转写的音频。"""
    remaining = session.audio_buf.byte_count - session.transcribed_offset
    if remaining < SAMPLE_RATE * (BIT_DEPTH // 8):  # < 1 秒
        return ""
    pcm = session.audio_buf.slice(session.transcribed_offset, remaining)
    wav_path = _write_chunk_wav(pcm)
    try:
        loop = asyncio.get_running_loop()
        executor = ThreadPoolExecutor(max_workers=1)
        try:
            return await loop.run_in_executor(executor, transcribe, wav_path, engine)
        finally:
            executor.shutdown(wait=False)
    except Exception:
        return ""
    finally:
        try:
            os.unlink(wav_path)
        except OSError:
            pass
```

- [ ] **Step 7: 更新 _handle_text 路由逻辑**

```python
# 原 _handle_text 中 msg_type == "start" 分支改为调用新的 _handle_start：
if msg_type == "start":
    await _handle_start(ws, session)

# 原 msg_type == "stop" 分支改为：
elif msg_type == "stop":
    await _handle_stop(ws, session)

# 原 msg_type == "agent" 分支改为：
elif msg_type == "agent":
    await _handle_agent(ws, session, msg.get("press", "short"))
```

- [ ] **Step 8: 添加新 imports**

```python
# main.py 头部追加：
import asyncio
import os
import wave
from concurrent.futures import ThreadPoolExecutor

from server.config import (
    # ...existing...,
    SILENCE_THRESHOLD, MIN_SILENCE_FRAMES,
    STREAMING_POLL_MS, TEMP_DIR, SAMPLE_RATE, BIT_DEPTH, CHANNELS,
    BYTES_PER_FRAME,
)
from server.output import paste_text, execute_agent, typewrite_text
from server.silence_detector import SilenceDetector
```

- [ ] **Step 9: 运行全部现有测试确保无回归**

```bash
pytest server/tests/ -v
```
Expected: 全部已有测试 PASS，确认没有破坏现有功能

- [ ] **Step 10: 提交**

```bash
git add server/main.py
git commit -m "feat: rewrite handlers for streaming transcription with silence boundary detection"
```

---

### Task 6: 集成测试 + 协议文档更新

**Files:**
- Modify: `server/tests/test_integration.py`
- Modify: `docs/protocol.md`

- [ ] **Step 1: 新增流式集成测试**

```python
# 追加到 server/tests/test_integration.py 末尾

class TestStreamingIntegration:
    """流式转写的集成测试（不依赖真实 Whisper 引擎）。"""

    @pytest.mark.asyncio
    async def test_start_returns_recording_status(self, client):
        async with client.websocket_connect("/ws") as ws:
            await ws.send_json({"type": "start"})
            resp = await ws.receive_json()
            assert resp["type"] == "status"
            assert resp["state"] == "recording"
            assert "session_id" in resp

    @pytest.mark.asyncio
    async def test_stop_without_recording_sends_error(self, client):
        async with client.websocket_connect("/ws") as ws:
            await ws.send_json({"type": "stop"})
            resp = await ws.receive_json()
            assert resp["type"] == "error"

    @pytest.mark.asyncio
    async def test_agent_without_recording_sends_error(self, client):
        async with client.websocket_connect("/ws") as ws:
            await ws.send_json({"type": "agent", "press": "short"})
            resp = await ws.receive_json()
            assert resp["type"] == "error"

    @pytest.mark.asyncio
    async def test_binary_frame_accepted_in_recording_state(self, client):
        async with client.websocket_connect("/ws") as ws:
            await ws.send_json({"type": "start"})
            await ws.receive_json()  # status
            # 发送完整 binary 帧（4B header + 640B PCM）
            frame = struct.pack("<I", 1) + b"\x00" * 640
            await ws.send_bytes(frame)
            # 不应报错，不应断开
            await ws.send_json({"type": "stop"})
            resp = await ws.receive_json()
            assert resp["type"] in ("status", "error")  # status=transcribing or error if no engine

    @pytest.mark.asyncio
    async def test_short_binary_frame_ignored(self, client):
        async with client.websocket_connect("/ws") as ws:
            await ws.send_json({"type": "start"})
            await ws.receive_json()
            await ws.send_bytes(b"\x00\x00")  # 太短
            # 连接不应断开
            await ws.send_json({"type": "stop"})
            resp = await ws.receive_json()
            assert resp["type"] in ("status", "error")
```

- [ ] **Step 2: 运行集成测试**

```bash
pytest server/tests/test_integration.py -v
```
Expected: 全部 PASS

- [ ] **Step 3: 更新 protocol.md**

在 `docs/protocol.md` 的 "二、服务端 → ESP32（下行）" 部分新增 `partial_result`：

```markdown
### 2.4 增量转写结果（流式模式）

\```json
{"type": "partial_result", "text": "部分转写文本"}
\```

**说明**：流式模式下，检测到语句边界后实时返回。ESP32 可选处理（用作状态灯提示）。
```

更新 "四、完整交互示例" 为流式版本：

```markdown
ESP32 → Server:  {"type": "start"}
Server → ESP32:  {"type": "status", "state": "recording", "session_id": "a1b2c3d4"}

ESP32 → Server:  [Binary: 4B header + 640B PCM]  × N 帧（持续发送）
...
Server → ESP32:  {"type": "partial_result", "text": "帮我"}          ← 第一个语句边界
Server → ESP32:  {"type": "partial_result", "text": "写一个"}        ← 第二个语句边界
Server → ESP32:  {"type": "partial_result", "text": "排序函数"}      ← 第三个语句边界

ESP32 → Server:  {"type": "agent", "press": "short"}
Server → ESP32:  {"type": "status", "state": "transcribing"}
Server → ESP32:  {"type": "result", "text": "排序函数"}               ← 转写剩余
（服务端按 Enter 发送到 Claude Code）
```

- [ ] **Step 4: 运行全部测试**

```bash
pytest server/tests/ -v
```
Expected: 全部 PASS（28+ 原有 + 新增）

- [ ] **Step 5: 提交**

```bash
git add server/tests/test_integration.py docs/protocol.md
git commit -m "test: add streaming integration tests and update protocol docs"
```

---

## 自审清单

1. **Spec 覆盖**：
   - SilenceDetector → Task 1 ✓
   - AudioBuffer.slice() → Task 2 ✓
   - 流式常量、typewrite_text → Task 3 ✓
   - Session 流式字段 → Task 4 ✓
   - start/stop/agent 行为变更、流式协程 → Task 5 ✓
   - 集成测试、protocol 更新 → Task 6 ✓

2. **占位符扫描**：无 TBD/TODO/空段落 ✓

3. **类型一致性**：
   - `SilenceDetector.feed(is_silent: bool)` — 所有测试与实现匹配 ✓
   - `AudioBuffer.slice(offset, length)` — signature 统一 ✓
   - `Session.transcribed_offset: int` — Task 4 定义，Task 5 使用 ✓
   - `typewrite_text(text: str)` — Task 3 定义，Task 5 使用 ✓
