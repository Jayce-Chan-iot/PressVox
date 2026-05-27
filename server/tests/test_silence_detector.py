"""SilenceDetector unit tests."""
from __future__ import annotations

import struct

from server.silence_detector import SilenceDetector


SAMPLE_COUNT = 320  # 640 bytes / 2 bytes per int16
BYTES_PER_FRAME = 640


def _make_frame(amplitude: int) -> bytes:
    """Create a 640-byte PCM frame filled with int16 LE samples of the given amplitude."""
    sample = struct.pack("<h", amplitude)
    return sample * SAMPLE_COUNT


def _make_silence() -> bytes:
    """Create a silent PCM frame (all zeros)."""
    return _make_frame(0)


def _make_loud() -> bytes:
    """Create a loud PCM frame (amplitude 1000)."""
    return _make_frame(1000)


class TestIsSilent:
    def test_silent_frame_is_silent(self) -> None:
        """Zero-amplitude frame reports silent."""
        detector = SilenceDetector(threshold=300)
        frame = _make_silence()
        assert detector.is_silent(frame) is True

    def test_loud_frame_is_not_silent(self) -> None:
        """1000-amplitude frame reports not silent."""
        detector = SilenceDetector(threshold=300)
        frame = _make_loud()
        assert detector.is_silent(frame) is False


class TestFeed:
    def test_boundary_after_speech_then_silence(self) -> None:
        """10 loud frames then 25 silent frames -> boundary on 25th silent frame."""
        detector = SilenceDetector(threshold=300, min_silence_frames=25)
        loud = _make_loud()
        silence = _make_silence()

        # 10 loud frames (speaking)
        for _ in range(10):
            assert detector.feed(detector.is_silent(loud)) is False

        # 24 silent frames should NOT trigger boundary
        for _ in range(24):
            assert detector.feed(detector.is_silent(silence)) is False

        # 25th silent frame SHOULD trigger boundary
        assert detector.feed(detector.is_silent(silence)) is True

    def test_no_boundary_without_prior_speech(self) -> None:
        """All silence, no prior speech -> feed never returns True."""
        detector = SilenceDetector(threshold=300, min_silence_frames=25)
        silence = _make_silence()

        # Feed many silent frames, but with no prior speech, no boundary
        for _ in range(50):
            assert detector.feed(detector.is_silent(silence)) is False

    def test_reset_clears_state(self) -> None:
        """reset() should clear counters so feed behaves like new."""
        detector = SilenceDetector(threshold=300, min_silence_frames=25)
        loud = _make_loud()
        silence = _make_silence()

        # Feed some loud frames
        for _ in range(5):
            detector.feed(detector.is_silent(loud))

        # Feed 10 silent frames (not enough for boundary)
        for _ in range(10):
            detector.feed(detector.is_silent(silence))

        # Reset
        detector.reset()

        # After reset, all silence should NOT trigger boundary (no prior speech)
        for _ in range(30):
            assert detector.feed(detector.is_silent(silence)) is False

        # New speech then silence should trigger boundary fresh
        for _ in range(5):
            detector.feed(detector.is_silent(loud))
        for _ in range(24):
            assert detector.feed(detector.is_silent(silence)) is False
        assert detector.feed(detector.is_silent(silence)) is True

    def test_boundary_only_fires_once(self) -> None:
        """After one boundary, continued silence doesn't trigger more until speech resumes."""
        detector = SilenceDetector(threshold=300, min_silence_frames=25)
        loud = _make_loud()
        silence = _make_silence()

        # Speech then silence -> boundary fires once
        for _ in range(5):
            detector.feed(detector.is_silent(loud))
        for _ in range(24):
            detector.feed(detector.is_silent(silence))
        assert detector.feed(detector.is_silent(silence)) is True

        # Continued silence should NOT fire more boundaries
        for _ in range(30):
            assert detector.feed(detector.is_silent(silence)) is False

        # New speech followed by silence should trigger again
        for _ in range(5):
            detector.feed(detector.is_silent(loud))
        for _ in range(24):
            assert detector.feed(detector.is_silent(silence)) is False
        assert detector.feed(detector.is_silent(silence)) is True

    def test_short_silence_no_boundary(self) -> None:
        """Brief silence (10 frames) then speech resumes -> no boundary."""
        detector = SilenceDetector(threshold=300, min_silence_frames=25)
        loud = _make_loud()
        silence = _make_silence()

        # Speech
        for _ in range(5):
            detector.feed(detector.is_silent(loud))

        # Brief silence (10 frames) — should NOT trigger
        for _ in range(10):
            assert detector.feed(detector.is_silent(silence)) is False

        # Speech resumes (the silence counter resets)
        for _ in range(5):
            detector.feed(detector.is_silent(loud))

        # Now 25 silent frames should trigger boundary
        for _ in range(24):
            assert detector.feed(detector.is_silent(silence)) is False
        assert detector.feed(detector.is_silent(silence)) is True
