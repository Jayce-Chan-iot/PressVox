"""WebSocket integration tests."""
import struct
import pytest
from unittest.mock import patch
from httpx import AsyncClient
from httpx_ws.transport import ASGIWebSocketTransport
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
    transport = ASGIWebSocketTransport(app=app)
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


@pytest.mark.asyncio
async def test_start_returns_recording_status():
    """Start sends status:recording with session_id."""
    from httpx_ws import aconnect_ws
    transport = ASGIWebSocketTransport(app=app)
    async with AsyncClient(transport=transport, base_url="http://test") as client:
        async with aconnect_ws("/ws", client) as ws:
            await ws.send_text('{"type": "start"}')
            resp = await ws.receive_json()
            assert resp["type"] == "status"
            assert resp["state"] == "recording"
            assert "session_id" in resp


@pytest.mark.asyncio
async def test_stop_without_recording_sends_error():
    """Stop without start returns error."""
    from httpx_ws import aconnect_ws
    transport = ASGIWebSocketTransport(app=app)
    async with AsyncClient(transport=transport, base_url="http://test") as client:
        async with aconnect_ws("/ws", client) as ws:
            await ws.send_text('{"type": "stop"}')
            resp = await ws.receive_json()
            assert resp["type"] == "error"
            assert "recording" in resp["message"].lower()


@pytest.mark.asyncio
async def test_agent_without_recording_sends_error():
    """Agent without start returns error."""
    from httpx_ws import aconnect_ws
    transport = ASGIWebSocketTransport(app=app)
    async with AsyncClient(transport=transport, base_url="http://test") as client:
        async with aconnect_ws("/ws", client) as ws:
            await ws.send_text('{"type": "agent", "press": "short"}')
            resp = await ws.receive_json()
            assert resp["type"] == "error"
            assert "recording" in resp["message"].lower()


@pytest.mark.asyncio
async def test_short_binary_frame_ignored():
    """Binary frame <= 4 bytes is silently ignored, connection stays alive."""
    from httpx_ws import aconnect_ws
    transport = ASGIWebSocketTransport(app=app)
    async with AsyncClient(transport=transport, base_url="http://test") as client:
        async with aconnect_ws("/ws", client) as ws:
            await ws.send_text('{"type": "start"}')
            await ws.receive_json()  # status
            await ws.send_bytes(b"\x00\x00")  # too short
            # Connection should still be alive
            await ws.send_text('{"type": "stop"}')
            resp = await ws.receive_json()
            # After stop in RECORDING without audio, should get error (no audio)
            assert resp["type"] in ("status", "error")


@pytest.mark.asyncio
async def test_binary_frame_in_recording_state():
    """Full binary frame (644 bytes) accepted in RECORDING state."""
    from httpx_ws import aconnect_ws
    transport = ASGIWebSocketTransport(app=app)
    async with AsyncClient(transport=transport, base_url="http://test") as client:
        async with aconnect_ws("/ws", client) as ws:
            await ws.send_text('{"type": "start"}')
            await ws.receive_json()  # status
            frame = struct.pack("<I", 1) + b"\x00" * 640
            await ws.send_bytes(frame)
            # Connection stays alive
            await ws.send_text('{"type": "stop"}')
            resp = await ws.receive_json()
            assert resp["type"] in ("status", "error")


@pytest.mark.asyncio
async def test_unknown_message_type_sends_error():
    """Unknown message type returns error."""
    from httpx_ws import aconnect_ws
    transport = ASGIWebSocketTransport(app=app)
    async with AsyncClient(transport=transport, base_url="http://test") as client:
        async with aconnect_ws("/ws", client) as ws:
            await ws.send_text('{"type": "bogus"}')
            resp = await ws.receive_json()
            assert resp["type"] == "error"
            assert "unknown" in resp["message"].lower()


@pytest.mark.asyncio
async def test_invalid_json_sends_error():
    """Invalid JSON sends error response."""
    from httpx_ws import aconnect_ws
    transport = ASGIWebSocketTransport(app=app)
    async with AsyncClient(transport=transport, base_url="http://test") as client:
        async with aconnect_ws("/ws", client) as ws:
            await ws.send_text("not json at all")
            resp = await ws.receive_json()
            assert resp["type"] == "error"
            assert "json" in resp["message"].lower()
