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
