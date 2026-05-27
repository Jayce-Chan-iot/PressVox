"""输出分发：粘贴文本 / 调用 Claude CLI 执行。"""
from __future__ import annotations

import logging
import shutil
import subprocess

import pyautogui
import pyperclip

from server.config import IS_MACOS, AGENT_TIMEOUT, TYPEWRITE_INTERVAL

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


def typewrite_text(text: str) -> None:
    """逐字输入文本到当前光标位置（不换行）。"""
    if not text:
        return
    pyautogui.typewrite(text, interval=TYPEWRITE_INTERVAL)
    logger.info("Typewrote %d chars", len(text))
