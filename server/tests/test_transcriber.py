"""Transcriber 单元测试 — 仅测引擎探测逻辑，不测实际转写。"""
import os
import pytest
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
    with pytest.raises(RuntimeError, match="No Whisper engine"):
        transcribe("/tmp/test.wav", None)
