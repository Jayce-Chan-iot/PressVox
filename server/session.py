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
    r"""管理单个语音输入 session 的状态转换。

    IDLE -> RECORDING (start) -> TRANSCRIBING (stop) -> IDLE (reset)
                      \-> IDLE (cancel)

    AudioBuffer 内嵌在 Session 中，跟随状态自动清空。
    """

    def __init__(self) -> None:
        self._state = SessionState.IDLE
        self.session_id: str | None = None
        self.audio_buf = AudioBuffer()
        self.transcribed_offset: int = 0
        self._transcribe_task: object = None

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
        self.transcribed_offset = 0
        self._transcribe_task = None
        self._state = SessionState.IDLE

    def can_receive_audio(self) -> bool:
        return self._state == SessionState.RECORDING
