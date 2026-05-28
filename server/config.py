""" PressVox 服务端配置常量。"""
from __future__ import annotations

import sys
import tempfile
from pathlib import Path


def _load_yaml_server_config() -> dict:
    """Read server.* overrides from config.yaml (optional)."""
    for p in (
        Path(__file__).resolve().parent / "config.yaml",
        Path("config.yaml"),
    ):
        if p.exists():
            try:
                import yaml
                cfg = yaml.safe_load(p.read_text(encoding="utf-8"))
                if isinstance(cfg, dict) and "server" in cfg:
                    return cfg["server"]
            except Exception:
                pass
    return {}


_server_cfg = _load_yaml_server_config()

# --- 服务器 ---
WS_HOST: str = "0.0.0.0"
WS_PORT: int = int(_server_cfg.get("port", 8765))

# --- 音频参数 ---
SAMPLE_RATE: int = 16000
BIT_DEPTH: int = 16
CHANNELS: int = 1
FRAME_DURATION_MS: int = 20
BYTES_PER_FRAME: int = SAMPLE_RATE * FRAME_DURATION_MS // 1000 * (BIT_DEPTH // 8)  # 640

# --- Whisper 模型 ---
MLX_MODEL: str = "mlx-community/distil-large-v3"
FASTER_WHISPER_MODEL: str = "large-v3"
API_MODEL: str = "whisper-1"

# --- 超时 (秒) ---
TRANSCRIBE_TIMEOUT: int = 60
AGENT_TIMEOUT: int = 120

# --- 临时文件目录 ---
TEMP_DIR: str = tempfile.gettempdir()

# --- 平台检测 ---
IS_MACOS: bool = sys.platform == "darwin"
IS_WINDOWS: bool = sys.platform == "win32"

# --- 流式转写 ---
SILENCE_THRESHOLD: int = int(_server_cfg.get("silence_threshold", 300))
MIN_SILENCE_FRAMES: int = 25        # 连续静音帧数阈值 (25 × 20ms = 500ms)
STREAMING_POLL_MS: int = 100        # 流式协程轮询间隔 (毫秒)
TYPEWRITE_INTERVAL: float = 0.01    # pyautogui.typewrite 逐字间隔 (秒)
