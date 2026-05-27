"""Session 状态机单元测试。"""
import pytest
from server.session import Session, SessionState


def test_session_starts_in_idle():
    s = Session()
    assert s.state == SessionState.IDLE
    assert s.session_id is None


def test_start_transitions_to_recording():
    s = Session()
    sid = s.start()
    assert s.state == SessionState.RECORDING
    assert sid is not None
    assert s.session_id == sid
    assert len(s.audio_buf) == 0


def test_stop_transitions_to_transcribing():
    s = Session()
    s.start()
    s.stop()
    assert s.state == SessionState.TRANSCRIBING


def test_cancel_transitions_to_idle_and_clears_buffer():
    s = Session()
    s.start()
    s.audio_buf.append(b"\x00" * 640)
    s.cancel()
    assert s.state == SessionState.IDLE
    assert s.session_id is None
    assert len(s.audio_buf) == 0


def test_reset_clears_everything():
    s = Session()
    s.start()
    s.audio_buf.append(b"\x00" * 640)
    s.stop()
    s.reset()
    assert s.state == SessionState.IDLE
    assert len(s.audio_buf) == 0


def test_start_rejected_when_recording():
    s = Session()
    s.start()
    with pytest.raises(RuntimeError, match="already recording"):
        s.start()


def test_start_rejected_when_transcribing():
    s = Session()
    s.start()
    s.stop()
    with pytest.raises(RuntimeError, match="transcribing"):
        s.start()


def test_stop_rejected_when_idle():
    s = Session()
    with pytest.raises(RuntimeError, match="not recording"):
        s.stop()


def test_can_receive_audio_only_when_recording():
    s = Session()
    assert not s.can_receive_audio()

    s.start()
    assert s.can_receive_audio()

    s.stop()
    assert not s.can_receive_audio()


def test_full_lifecycle():
    s = Session()
    sid = s.start()
    assert s.state == SessionState.RECORDING
    assert s.can_receive_audio()

    s.audio_buf.append(b"\x00" * 640)
    assert len(s.audio_buf) == 640

    s.stop()
    assert s.state == SessionState.TRANSCRIBING
    assert len(s.audio_buf) == 640  # buffer preserved after stop

    s.reset()
    assert s.state == SessionState.IDLE
    assert len(s.audio_buf) == 0


class TestStreamingFields:
    def test_transcribed_offset_default(self):
        s = Session()
        assert s.transcribed_offset == 0

    def test_transcribed_offset_persists_across_recordings(self):
        s = Session()
        s.transcribed_offset = 4800
        assert s.transcribed_offset == 4800
        s.reset()
        assert s.transcribed_offset == 0

    def test_transcribe_task_default_none(self):
        s = Session()
        assert s._transcribe_task is None

    def test_reset_clears_transcribe_task(self):
        s = Session()
        s._transcribe_task = "fake_task_object"
        s.reset()
        assert s._transcribe_task is None
