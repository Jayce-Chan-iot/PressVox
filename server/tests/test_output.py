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
    execute_agent("test prompt")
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
    assert "timed out" in args.lower()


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


class TestTypewriteText:
    def test_typewrite_calls_pyautogui(self):
        from server.output import typewrite_text
        with patch("pyautogui.typewrite") as mock_tw:
            typewrite_text("hello")
            from server.config import TYPEWRITE_INTERVAL
            mock_tw.assert_called_once_with("hello", interval=TYPEWRITE_INTERVAL)

    def test_typewrite_empty_string(self):
        from server.output import typewrite_text
        with patch("pyautogui.typewrite") as mock_tw:
            typewrite_text("")
            mock_tw.assert_not_called()
