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
