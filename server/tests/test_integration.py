"""WebSocket integration tests."""
import struct
import pytest
from unittest.mock import patch
from httpx import AsyncClient, ASGITransport
from server.main import app


@pytest.fixture
def anyio_backend():
    return "asyncio"


@pytest.fixture(autouse=True)
def mock_engine():
    """Mock detect_engine so the app's startup event does not fail."""
    with patch("server.main.detect_engine") as mock_detect:
        from server.transcriber import EngineType
        mock_detect.return_value = EngineType.API
        yield


@pytest.mark.asyncio
async def test_health_endpoint():
    transport = ASGITransport(app=app)
    async with AsyncClient(transport=transport, base_url="http://test") as client:
        resp = await client.get("/health")
        assert resp.status_code == 200
        data = resp.json()
        assert data["status"] == "ok"
        assert "engine" in data


def test_binary_frame_format():
    """Verify ESP32 <-> server binary frame format."""
    session_id = 42
    pcm = b"\x00\x00" * 320  # 640 bytes silent PCM (16bit)
    frame = struct.pack("<I", session_id) + pcm
    assert len(frame) == 644

    # Parse per protocol
    parsed_sid = struct.unpack("<I", frame[:4])[0]
    parsed_pcm = frame[4:]
    assert parsed_sid == session_id
    assert len(parsed_pcm) == 640


def test_binary_frame_empty_pcm():
    """Empty PCM does not crash."""
    frame = struct.pack("<I", 1) + b""
    assert len(frame) == 4
    assert frame[4:] == b""
