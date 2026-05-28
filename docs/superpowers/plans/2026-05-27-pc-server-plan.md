# PC 端服务实现计划：WebSocket + Whisper + AI Agent

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** 实现  PressVox PC 端 WebSocket 服务，接收 ESP32 音频推流，Whisper 转写，输出到光标或 Claude CLI。

**Architecture:** Python FastAPI 单体服务，WebSocket endpoint 接收 binary PCM + JSON 控制信号，内部 session 状态机管理录音生命周期，Whisper 引擎按平台自动选择（mlx-whisper / faster-whisper / API fallback），转写结果通过 pyautogui 粘贴或 subprocess 调 Claude CLI。

**Tech Stack:** Python 3.11+, FastAPI, uvicorn, mlx-whisper (macOS), faster-whisper (Windows), openai (API fallback), pyperclip, pyautogui

---

### Task 1: 项目初始化

**Files:**
- Create: ` PressVox /server/__init__.py`
- Create: ` PressVox /server/requirements.txt`
- Create: ` PressVox /server/config.py`
- Create: ` PressVox /server/tests/__init__.py`

- [ ] **Step 1: 创建 __init__.py 文件**

```bash
mkdir -p  PressVox /server/tests
touch  PressVox /server/__init__.py
touch  PressVox /server/tests/__init__.py
```

- [ ] **Step 2: 创建 requirements.txt**

```txt
fastapi>=0.115.0
uvicorn[standard]>=0.34.0
pyperclip>=1.9.0
pyautogui>=0.9.54
openai>=1.58.0

# 测试
pytest>=8.0.0
pytest-asyncio>=0.24.0
httpx>=0.28.0
websockets>=12.0
```

安装：
```bash
pip install -r  PressVox /server/requirements.txt
```

按平台手动安装 Whisper 引擎：
- macOS: `pip install mlx-whisper[mlx]`
- Windows: `pip install faster-whisper`

- [ ] **Step 3: 创建 config.py**

```python
""" PressVox 服务端配置常量。"""
import sys
import tempfile

# --- 服务器 ---
WS_HOST = "0.0.0.0"
WS_PORT = 8765

# --- 音频参数 ---
SAMPLE_RATE = 16000
BIT_DEPTH = 16
CHANNELS = 1
FRAME_DURATION_MS = 20
BYTES_PER_FRAME = SAMPLE_RATE * FRAME_DURATION_MS // 1000 * (BIT_DEPTH // 8)  # 640

# --- Whisper 模型 ---
MLX_MODEL = "mlx-community/distil-large-v3"
FASTER_WHISPER_MODEL = "large-v3"
API_MODEL = "whisper-1"

# --- 超时 (秒) ---
TRANSCRIBE_TIMEOUT = 60
AGENT_TIMEOUT = 120

# --- 临时文件目录 ---
TEMP_DIR = tempfile.gettempdir()

# --- 平台检测 ---
IS_MACOS = sys.platform == "darwin"
IS_WINDOWS = sys.platform == "win32"
```

- [ ] **Step 4: 验证 config 和依赖**

```bash
cd  PressVox && python -c "from server.config import *; print(f'OK: {BYTES_PER_FRAME} bytes/frame, platform={sys.platform}')"
python -c "import fastapi; import uvicorn; import pyperclip; import pyautogui; print('All deps OK')"
```

- [ ] **Step 5: Commit**

```bash
git add  PressVox /server/
git commit -m "feat: project init with config and dependencies"
```

---

### Task 2: Session 状态机

**Files:**
- Create: ` PressVox /server/session.py`
- Test: ` PressVox /server/tests/test_session.py`

- [ ] **Step 1: 写测试**

```python
"""Session 状态机单元测试。"""
import pytest
from server.session import Session, SessionState


def test_session_starts_in_idle():
    s = Session()
    assert s.state == SessionState.IDLE
    assert s.session_id is None


def test_start_transitions_to_recording():
    s = Session()
    sid = s.start()
    assert s.state == SessionState.RECORDING
    assert sid is not None
    assert s.session_id == sid
    assert len(s.audio_buf) == 0


def test_stop_transitions_to_transcribing():
    s = Session()
    s.start()
    s.stop()
    assert s.state == SessionState.TRANSCRIBING


def test_cancel_transitions_to_idle_and_clears_buffer():
    s = Session()
    s.start()
    s.audio_buf.append(b"\x00" * 640)
    s.cancel()
    assert s.state == SessionState.IDLE
    assert s.session_id is None
    assert len(s.audio_buf) == 0


def test_reset_clears_everything():
    s = Session()
    s.start()
    s.audio_buf.append(b"\x00" * 640)
    s.stop()
    s.reset()
    assert s.state == SessionState.IDLE
    assert len(s.audio_buf) == 0


def test_start_rejected_when_recording():
    s = Session()
    s.start()
    with pytest.raises(RuntimeError, match="already recording"):
        s.start()


def test_start_rejected_when_transcribing():
    s = Session()
    s.start()
    s.stop()
    with pytest.raises(RuntimeError, match="transcribing"):
        s.start()


def test_stop_rejected_when_idle():
    s = Session()
    with pytest.raises(RuntimeError, match="not recording"):
        s.stop()


def test_can_receive_audio_only_when_recording():
    s = Session()
    assert not s.can_receive_audio()

    s.start()
    assert s.can_receive_audio()

    s.stop()
    assert not s.can_receive_audio()


def test_full_lifecycle():
    s = Session()
    sid = s.start()
    assert s.state == SessionState.RECORDING
    assert s.can_receive_audio()

    s.audio_buf.append(b"\x00" * 640)
    assert len(s.audio_buf) == 640

    s.stop()
    assert s.state == SessionState.TRANSCRIBING
    assert len(s.audio_buf) == 640  # buffer preserved

    s.reset()
    assert s.state == SessionState.IDLE
    assert len(s.audio_buf) == 0
```

- [ ] **Step 2: 运行测试确认失败**

```bash
cd  PressVox && python -m pytest server/tests/test_session.py -v
```
Expected: 全部 FAIL (Session 类不存在)

- [ ] **Step 3: 实现 session.py**

```python
"""录音 Session 状态机。"""
from __future__ import annotations

import uuid
from enum import Enum, auto

from server.audio import AudioBuffer


class SessionState(Enum):
    IDLE = auto()
    RECORDING = auto()
    TRANSCRIBING = auto()


class Session:
    """管理单个语音输入 session 的状态转换。

    IDLE -> RECORDING (start) -> TRANSCRIBING (stop) -> IDLE (reset)
                      \-> IDLE (cancel)

    AudioBuffer 内嵌在 Session 中，跟随状态自动清空。
    """

    def __init__(self) -> None:
        self._state = SessionState.IDLE
        self.session_id: str | None = None
        self.audio_buf = AudioBuffer()

    @property
    def state(self) -> SessionState:
        return self._state

    def start(self) -> str:
        if self._state == SessionState.RECORDING:
            raise RuntimeError("Session already recording")
        if self._state == SessionState.TRANSCRIBING:
            raise RuntimeError("Session is transcribing, wait for completion")
        self.session_id = uuid.uuid4().hex[:8]
        self.audio_buf.clear()
        self._state = SessionState.RECORDING
        return self.session_id

    def stop(self) -> None:
        if self._state != SessionState.RECORDING:
            raise RuntimeError("Session not recording")
        self._state = SessionState.TRANSCRIBING

    def cancel(self) -> None:
        self.session_id = None
        self.audio_buf.clear()
        self._state = SessionState.IDLE

    def reset(self) -> None:
        self.session_id = None
        self.audio_buf.clear()
        self._state = SessionState.IDLE

    def can_receive_audio(self) -> bool:
        return self._state == SessionState.RECORDING
```

- [ ] **Step 4: 先实现 audio.py 的最小存根（Session 依赖它）**

` PressVox /server/audio.py` — 创建占位符让 session.py 能导入：

```python
"""PCM 音频缓冲与 WAV 文件写入。"""
from __future__ import annotations

import io
import os
import time
import wave

from server.config import SAMPLE_RATE, BIT_DEPTH, CHANNELS, TEMP_DIR


class AudioBuffer:
    """在内存中缓冲 PCM 样本，stop 时写入 WAV 文件。"""

    def __init__(self) -> None:
        self._buf = io.BytesIO()

    def append(self, pcm_data: bytes) -> None:
        self._buf.write(pcm_data)

    def clear(self) -> None:
        self._buf = io.BytesIO()

    def __len__(self) -> int:
        return self._buf.tell()

    @property
    def byte_count(self) -> int:
        return self._buf.tell()

    @property
    def sample_count(self) -> int:
        return self._buf.tell() // (BIT_DEPTH // 8)

    def write_wav(self, session_id: str = "") -> str:
        if self._buf.tell() == 0:
            raise ValueError("No audio data to write")

        filename = f"voxa_{session_id}_{int(time.time())}.wav"
        path = os.path.join(TEMP_DIR, filename)

        pcm = self._buf.getvalue()
        with wave.open(path, "wb") as wf:
            wf.setnchannels(CHANNELS)
            wf.setsampwidth(BIT_DEPTH // 8)
            wf.setframerate(SAMPLE_RATE)
            wf.writeframes(pcm)

        return path
```

- [ ] **Step 5: 运行 session 测试通过**

```bash
cd  PressVox && python -m pytest server/tests/test_session.py -v
```
Expected: 全部 PASS

- [ ] **Step 6: Commit**

```bash
git add  PressVox /server/audio.py  PressVox /server/session.py  PressVox /server/tests/test_session.py
git commit -m "feat: add session state machine with audio buffer"
```

---

### Task 3: Audio Pipeline 完善测试

**Files:**
- Test: ` PressVox /server/tests/test_audio.py`

audio.py 已在 Task 2 中实现。本 Task 补充独立单元测试。

- [ ] **Step 1: 写测试**

```python
"""Audio Pipeline 单元测试。"""
import os
import wave
import pytest
from server.audio import AudioBuffer
from server.config import SAMPLE_RATE, CHANNELS, BIT_DEPTH


def test_buffer_starts_empty():
    buf = AudioBuffer()
    assert len(buf) == 0
    assert buf.byte_count == 0
    assert buf.sample_count == 0


def test_append_pcm_increases_length():
    buf = AudioBuffer()
    buf.append(b"\x00\x01" * 320)  # 640 bytes = 320 samples
    assert len(buf) == 640
    assert buf.byte_count == 640
    assert buf.sample_count == 320


def test_multiple_appends_accumulate():
    buf = AudioBuffer()
    buf.append(b"\x00" * 320)
    buf.append(b"\x00" * 320)
    assert len(buf) == 640
    assert buf.sample_count == 320


def test_clear_empties_buffer():
    buf = AudioBuffer()
    buf.append(b"\x00" * 640)
    assert len(buf) == 640
    buf.clear()
    assert len(buf) == 0
    assert buf.byte_count == 0


def test_write_wav_produces_valid_file():
    buf = AudioBuffer()
    # 1 秒静音: 16000 samples * 2 bytes = 32000 bytes
    buf.append(b"\x00\x00" * 16000)
    path = buf.write_wav("test123")

    assert os.path.exists(path)
    assert "test123" in path
    assert path.endswith(".wav")

    with wave.open(path, "rb") as wf:
        assert wf.getnchannels() == CHANNELS
        assert wf.getsampwidth() == BIT_DEPTH // 8
        assert wf.getframerate() == SAMPLE_RATE
        assert wf.getnframes() == 16000

    os.remove(path)


def test_write_wav_raises_when_empty():
    buf = AudioBuffer()
    with pytest.raises(ValueError, match="No audio data"):
        buf.write_wav("test")


def test_clear_after_write_allows_reuse():
    buf = AudioBuffer()
    buf.append(b"\x00" * 640)
    path1 = buf.write_wav("first")
    os.remove(path1)

    buf.clear()
    buf.append(b"\x00" * 1280)
    path2 = buf.write_wav("second")
    assert os.path.exists(path2)
    os.remove(path2)
```

- [ ] **Step 2: 运行测试确认通过**

```bash
cd  PressVox && python -m pytest server/tests/test_audio.py -v
```
Expected: 全部 PASS (audio.py 已在 Task 2 实现)

- [ ] **Step 3: Commit**

```bash
git add  PressVox /server/tests/test_audio.py
git commit -m "test: add audio pipeline unit tests"
```

---

### Task 4: Transcriber (Whisper 引擎选择 + 转写)

**Files:**
- Create: ` PressVox /server/transcriber.py`
- Test: ` PressVox /server/tests/test_transcriber.py`

- [ ] **Step 1: 写测试**

```python
"""Transcriber 单元测试 — 仅测引擎探测逻辑，不测实际转写。"""
import os
from unittest.mock import patch
from server.transcriber import detect_engine, EngineType


def test_detect_api_fallback_with_env_key():
    with patch("server.transcriber.IS_MACOS", False), \
         patch("server.transcriber.IS_WINDOWS", False), \
         patch.dict(os.environ, {"OPENAI_API_KEY": "sk-test"}):
        engine = detect_engine()
        assert engine == EngineType.API


def test_detect_returns_none_when_nothing_available():
    with patch("server.transcriber.IS_MACOS", False), \
         patch("server.transcriber.IS_WINDOWS", False), \
         patch.dict(os.environ, {}, clear=True):
        engine = detect_engine()
        assert engine is None


def test_transcribe_raises_when_engine_is_none():
    from server.transcriber import transcribe
    import pytest
    with pytest.raises(RuntimeError, match="No Whisper engine"):
        transcribe("/tmp/test.wav", None)
```

- [ ] **Step 2: 运行测试确认失败**

```bash
cd  PressVox && python -m pytest server/tests/test_transcriber.py -v
```
Expected: FAIL (transcriber 模块不存在)

- [ ] **Step 3: 实现 transcriber.py**

```python
"""Whisper 引擎探测与转写调度。"""
from __future__ import annotations

import logging
import os
from enum import Enum, auto

from server.config import IS_MACOS, IS_WINDOWS, MLX_MODEL, FASTER_WHISPER_MODEL, API_MODEL

logger = logging.getLogger(__name__)


class EngineType(Enum):
    MLX = auto()
    FASTER_WHISPER = auto()
    API = auto()


def detect_engine() -> EngineType | None:
    """按优先级探测可用引擎：本地 > API fallback。"""
    if IS_MACOS:
        try:
            import mlx_whisper  # noqa: F401
            logger.info("Engine: mlx-whisper (Apple Silicon)")
            return EngineType.MLX
        except ImportError:
            logger.info("mlx-whisper not available, trying API fallback")

    if IS_WINDOWS:
        try:
            from faster_whisper import WhisperModel  # noqa: F401
            logger.info("Engine: faster-whisper (CUDA)")
            return EngineType.FASTER_WHISPER
        except ImportError:
            logger.info("faster-whisper not available, trying API fallback")

    if os.environ.get("OPENAI_API_KEY"):
        logger.info("Engine: OpenAI API (fallback)")
        return EngineType.API

    return None


def transcribe(wav_path: str, engine: EngineType | None) -> str:
    """转写 WAV 文件，返回文本。"""
    if engine is None:
        raise RuntimeError("No Whisper engine available")
    if engine == EngineType.MLX:
        return _transcribe_mlx(wav_path)
    elif engine == EngineType.FASTER_WHISPER:
        return _transcribe_faster_whisper(wav_path)
    elif engine == EngineType.API:
        return _transcribe_api(wav_path)
    raise RuntimeError(f"Unknown engine: {engine}")


def _transcribe_mlx(path: str) -> str:
    import mlx_whisper
    result = mlx_whisper.transcribe(path, path_or_hf_repo=MLX_MODEL)
    return result["text"].strip()


def _transcribe_faster_whisper(path: str) -> str:
    from faster_whisper import WhisperModel
    model = WhisperModel(FASTER_WHISPER_MODEL, device="cuda", compute_type="float16")
    segments, _ = model.transcribe(path)
    return " ".join(seg.text for seg in segments).strip()


def _transcribe_api(path: str) -> str:
    from openai import OpenAI
    client = OpenAI()
    with open(path, "rb") as f:
        result = client.audio.transcriptions.create(
            model=API_MODEL, file=f, response_format="text"
        )
    return result.strip()
```

- [ ] **Step 4: 运行测试**

```bash
cd  PressVox && python -m pytest server/tests/test_transcriber.py -v
```
Expected: PASS (依赖 mock，不触发实际 import)

- [ ] **Step 5: Commit**

```bash
git add  PressVox /server/transcriber.py  PressVox /server/tests/test_transcriber.py
git commit -m "feat: add Whisper engine detection and transcription"
```

---

### Task 5: Output Dispatcher (粘贴 + Agent CLI)

**Files:**
- Create: ` PressVox /server/output.py`
- Test: ` PressVox /server/tests/test_output.py`

- [ ] **Step 1: 写测试**

```python
"""Output Dispatcher 单元测试。"""
import subprocess
from unittest.mock import patch, MagicMock
from server.output import paste_text, execute_agent


@patch("server.output.pyperclip.copy")
@patch("server.output.pyautogui.hotkey")
def test_paste_text_copies_and_pastes(mock_hotkey, mock_copy):
    paste_text("hello world")
    mock_copy.assert_called_once_with("hello world")
    mock_hotkey.assert_called_once()


@patch("server.output.shutil.which", return_value="/usr/bin/claude")
@patch("server.output.subprocess.run")
@patch("server.output.paste_text")
def test_execute_agent_calls_claude_and_pastes(mock_paste, mock_run, mock_which):
    mock_run.return_value = MagicMock(stdout="agent result", stderr="", returncode=0)
    execute_agent("帮我写个排序函数")
    mock_run.assert_called_once()
    mock_paste.assert_called_once_with("agent result")


@patch("server.output.shutil.which", return_value=None)
def test_execute_agent_when_claude_not_found(mock_which):
    with patch("server.output.paste_text") as mock_paste:
        execute_agent("test")
        mock_paste.assert_called_once()
        args = mock_paste.call_args[0][0]
        assert "not found" in args.lower()


@patch("server.output.shutil.which", return_value="/usr/bin/claude")
@patch("server.output.subprocess.run")
@patch("server.output.paste_text")
def test_execute_agent_timeout_pastes_original(mock_paste, mock_run, mock_which):
    mock_run.side_effect = subprocess.TimeoutExpired(cmd=["claude"], timeout=120)
    execute_agent("test prompt")
    args = mock_paste.call_args[0][0]
    assert "test prompt" in args
    assert "timeout" in args.lower()


@patch("server.output.shutil.which", return_value="/usr/bin/claude")
@patch("server.output.subprocess.run")
@patch("server.output.paste_text")
def test_execute_agent_nonzero_exit(mock_paste, mock_run, mock_which):
    mock_run.return_value = MagicMock(
        stdout="", stderr="something broke", returncode=1
    )
    execute_agent("test")
    args = mock_paste.call_args[0][0]
    assert "test" in args
    assert "error" in args.lower()
```

- [ ] **Step 2: 运行测试确认失败**

```bash
cd  PressVox && python -m pytest server/tests/test_output.py -v
```
Expected: FAIL (output 模块不存在)

- [ ] **Step 3: 实现 output.py**

```python
"""输出分发：粘贴文本 / 调用 Claude CLI 执行。"""
from __future__ import annotations

import logging
import shutil
import subprocess

import pyautogui
import pyperclip

from server.config import IS_MACOS, AGENT_TIMEOUT

logger = logging.getLogger(__name__)

_PASTE_KEY = ("command", "v") if IS_MACOS else ("ctrl", "v")


def paste_text(text: str) -> None:
    """将文本写入剪贴板并模拟粘贴到光标位置。"""
    pyperclip.copy(text)
    pyautogui.hotkey(*_PASTE_KEY)
    logger.info("Pasted %d chars to cursor", len(text))


def execute_agent(prompt: str) -> None:
    """通过 Claude CLI 执行 prompt，结果粘贴到光标。

    如果 claude CLI 不可用或超时，粘贴原始文本 + 错误信息。
    """
    if not shutil.which("claude"):
        msg = f"claude CLI not found. Original text:\n\n{prompt}"
        paste_text(msg)
        return

    try:
        result = subprocess.run(
            ["claude", "-p", prompt],
            capture_output=True,
            text=True,
            timeout=AGENT_TIMEOUT,
        )
        if result.returncode == 0 and result.stdout.strip():
            paste_text(result.stdout.strip())
        else:
            paste_text(f"{prompt}\n\n[Agent error: {result.stderr.strip()}]")
    except subprocess.TimeoutExpired:
        paste_text(f"{prompt}\n\n[Agent timed out after {AGENT_TIMEOUT}s]")
    except Exception as exc:
        paste_text(f"{prompt}\n\n[Agent error: {exc}]")
```

- [ ] **Step 4: 运行测试**

```bash
cd  PressVox && python -m pytest server/tests/test_output.py -v
```
Expected: 全部 PASS

- [ ] **Step 5: Commit**

```bash
git add  PressVox /server/output.py  PressVox /server/tests/test_output.py
git commit -m "feat: add output dispatcher (paste + Claude CLI)"
```

---

### Task 6: WebSocket Server 主入口

**Files:**
- Create: ` PressVox /server/main.py`

- [ ] **Step 1: 实现 main.py**

```python
""" PressVox WebSocket 服务端入口。

启动方式:
    python -m server.main
    uvicorn server.main:app --host 0.0.0.0 --port 8765
"""
from __future__ import annotations

import json
import logging

from fastapi import FastAPI, WebSocket, WebSocketDisconnect
import uvicorn

from server.session import Session, SessionState
from server.output import paste_text, execute_agent
from server.transcriber import detect_engine, transcribe, EngineType

logging.basicConfig(
    level=logging.INFO,
    format="%(asctime)s [%(levelname)s] %(name)s: %(message)s",
)
logger = logging.getLogger("voxa")

app = FastAPI(title="PressVox Server")

engine: EngineType | None = None


@app.on_event("startup")
async def startup() -> None:
    global engine
    engine = detect_engine()
    if engine is None:
        logger.error(
            "No Whisper engine available. "
            "Install mlx-whisper (macOS) or faster-whisper (Windows), "
            "or set OPENAI_API_KEY env var."
        )
        raise SystemExit(1)
    logger.info(" PressVox server ready, engine=%s", engine.name)


@app.get("/health")
async def health():
    return {"status": "ok", "engine": engine.name if engine else "none"}


@app.websocket("/ws")
async def ws_endpoint(ws: WebSocket) -> None:
    await ws.accept()
    session = Session()

    try:
        while True:
            data = await ws.receive()

            if "text" in data:
                await _handle_text(ws, data["text"], session)

            elif "bytes" in data and session.can_receive_audio():
                pcm = data["bytes"][4:]  # skip 4B session_id header
                if pcm:
                    session.audio_buf.append(pcm)

    except WebSocketDisconnect:
        logger.info("WebSocket disconnected, session=%s", session.session_id)
    except Exception as exc:
        logger.exception("WebSocket error: %s", exc)
        try:
            await ws.send_json({"type": "error", "message": str(exc)})
        except Exception:
            pass


async def _handle_text(ws: WebSocket, raw: str, session: Session) -> None:
    try:
        msg = json.loads(raw)
    except json.JSONDecodeError:
        await ws.send_json({"type": "error", "message": "Invalid JSON"})
        return

    msg_type = msg.get("type")

    if msg_type == "start":
        try:
            sid = session.start()
            logger.info("Session %s started", sid)
            await ws.send_json({
                "type": "status", "state": "recording", "session_id": sid
            })
        except RuntimeError as e:
            await ws.send_json({"type": "error", "message": str(e)})

    elif msg_type == "stop":
        await _transcribe_and_output(ws, session, agent_action=None)

    elif msg_type == "agent":
        press = msg.get("press", "short")
        action = "execute" if press == "long" else "paste"
        if session.state == SessionState.RECORDING:
            await _transcribe_and_output(ws, session, agent_action=action)


async def _transcribe_and_output(
    ws: WebSocket,
    session: Session,
    agent_action: str | None,
) -> None:
    if session.state != SessionState.RECORDING:
        return

    try:
        session.stop()
    except RuntimeError:
        return

    await ws.send_json({"type": "status", "state": "transcribing"})
    logger.info("Transcribing %d bytes...", session.audio_buf.byte_count)

    try:
        wav_path = session.audio_buf.write_wav(session.session_id or "unknown")
        text = transcribe(wav_path, engine)
        await ws.send_json({"type": "result", "text": text})
        logger.info("Transcription: %s", text[:100])

        if agent_action == "execute":
            execute_agent(text)
        elif agent_action == "paste":
            paste_text(text)
        # agent_action is None → 纯 stop，不输出

    except ValueError:
        await ws.send_json({"type": "error", "message": "No audio recorded"})
    except Exception as exc:
        logger.exception("Transcription failed")
        await ws.send_json({"type": "error", "message": f"Transcription failed: {exc}"})
    finally:
        session.reset()


if __name__ == "__main__":
    uvicorn.run(app, host="0.0.0.0", port=8765, log_level="info")
```

- [ ] **Step 2: 验证服务启动**

```bash
cd  PressVox && python -m server.main
# 应输出:  PressVox server ready, engine=mlx / faster_whisper / API
# Ctrl+C 停止
```

另一终端验证 health：
```bash
curl http://localhost:8765/health
# 应返回: {"status":"ok","engine":"mlx"}
```

- [ ] **Step 3: Commit**

```bash
git add  PressVox /server/main.py
git commit -m "feat: add WebSocket server entry point"
```

---

### Task 7: 集成冒烟测试

**Files:**
- Create: ` PressVox /server/tests/test_integration.py`
- 无新源码

- [ ] **Step 1: 写端到端帧格式测试**

```python
"""WebSocket 集成测试。"""
import struct
import pytest
from httpx import AsyncClient, ASGITransport
from server.main import app


@pytest.fixture
def anyio_backend():
    return "asyncio"


@pytest.mark.asyncio
async def test_health_endpoint():
    transport = ASGITransport(app=app)
    async with AsyncClient(transport=transport, base_url="http://test") as client:
        resp = await client.get("/health")
        assert resp.status_code == 200
        data = resp.json()
        assert data["status"] == "ok"
        assert "engine" in data


def test_binary_frame_format():
    """验证 ESP32↔服务端 binary 帧格式。"""
    session_id = 42
    pcm = b"\x00\x00" * 320  # 640 bytes silent PCM (16bit)
    frame = struct.pack("<I", session_id) + pcm
    assert len(frame) == 644

    # 按协议解析
    parsed_sid = struct.unpack("<I", frame[:4])[0]
    parsed_pcm = frame[4:]
    assert parsed_sid == session_id
    assert len(parsed_pcm) == 640


def test_binary_frame_empty_pcm():
    """空 PCM 不崩溃。"""
    frame = struct.pack("<I", 1) + b""
    assert len(frame) == 4
    assert frame[4:] == b""
```

- [ ] **Step 2: 运行测试**

```bash
cd  PressVox && python -m pytest server/tests/ -v
```
Expected: 全部 PASS

- [ ] **Step 3: 手动冒烟测试**

启动服务：
```bash
cd  PressVox && python -m server.main
```

另开终端，用 Python 脚本模拟 ESP32：
```python
import asyncio
import json
import struct
import websockets

async def mock_esp32():
    async with websockets.connect("ws://localhost:8765/ws") as ws:
        # 1. 发送 start
        await ws.send(json.dumps({"type": "start"}))
        resp = json.loads(await ws.recv())
        assert resp["type"] == "status" and resp["state"] == "recording"
        print("[OK] Start:", resp)

        # 2. 发 1 秒静音 PCM (50 帧 × 20ms)
        for i in range(50):
            frame = struct.pack("<I", 1) + b"\x00\x00" * 320
            await ws.send(frame)
        print("[OK] Sent 50 PCM frames")

        # 3. 发送 agent (paste)
        await ws.send(json.dumps({"type": "agent", "press": "short"}))
        resp = json.loads(await ws.recv())
        assert resp["type"] == "status" and resp["state"] == "transcribing"
        print("[OK] Transcribing:", resp)

        # 4. 等待转写结果
        resp = json.loads(await ws.recv())
        print("[OK] Result:", resp.get("text", "")[:100])

asyncio.run(mock_esp32())
```

- [ ] **Step 4: 验证冒烟清单**

- [ ] `/health` 返回 200
- [ ] WebSocket 连接成功
- [ ] start → recording 状态
- [ ] binary 帧正常接收
- [ ] agent/stop → transcribing → result
- [ ] 转写文本被粘贴到光标位置（手动确认）

- [ ] **Step 5: Commit**

```bash
git add  PressVox /server/tests/test_integration.py
git commit -m "test: add integration and smoke tests"
```

---

### 实现顺序

```
Task 1 (init) → Task 2 (session+audio) → Task 3 (audio tests)
                                         ↘ Task 4 (transcriber)
                                         ↘ Task 5 (output)
                                               ↘
Task 6 (main.py) ← Task 2+4+5 全部完成
       ↘
Task 7 (集成测试)
```

Task 2/4/5 互不依赖，可以并行。
