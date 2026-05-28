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

    def slice(self, offset: int, length: int) -> bytes:
        """截取 [offset, offset+length) 的原始 PCM，不影响 buffer。"""
        all_data = self._buf.getvalue()
        return all_data[offset:offset + length]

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

        filename = f"pressvox_{session_id}_{int(time.time())}.wav"
        path = os.path.join(TEMP_DIR, filename)

        pcm = self._buf.getvalue()
        with wave.open(path, "wb") as wf:
            wf.setnchannels(CHANNELS)
            wf.setsampwidth(BIT_DEPTH // 8)
            wf.setframerate(SAMPLE_RATE)
            wf.writeframes(pcm)

        return path
