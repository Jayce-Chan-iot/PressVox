"""Voxa 服务端配置常量。"""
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
