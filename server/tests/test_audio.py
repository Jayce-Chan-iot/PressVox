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
