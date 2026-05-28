""" PressVox WebSocket 服务端入口。

启动方式:
    python -m server.main
    uvicorn server.main:app --host 0.0.0.0 --port 8765
"""
from __future__ import annotations

import asyncio
import json
import logging
import os
import time
import wave
from concurrent.futures import ThreadPoolExecutor

from fastapi import FastAPI, WebSocket, WebSocketDisconnect
import pyautogui
import uvicorn

from server.session import Session, SessionState
from server.silence_detector import SilenceDetector
from server.output import typewrite_text
from server.transcriber import detect_engine, transcribe, EngineType
from server.dashboard import DashboardCollector
from server.config import (
    SILENCE_THRESHOLD, MIN_SILENCE_FRAMES,
    STREAMING_POLL_MS, TEMP_DIR, SAMPLE_RATE, BIT_DEPTH, CHANNELS,
    BYTES_PER_FRAME,
)

logging.basicConfig(
    level=logging.INFO,
    format="%(asctime)s [%(levelname)s] %(name)s: %(message)s",
)
logger = logging.getLogger("pressvox")

app = FastAPI(title="PressVox Server")

engine: EngineType | None = None
_start_time: float = 0.0


@app.on_event("startup")
async def startup() -> None:
    global engine, _start_time
    _start_time = time.time()
    engine = detect_engine()
    if engine is None:
        logger.error(
            "No Whisper engine available. "
            "Install mlx-whisper (macOS) or faster-whisper (Windows), "
            "or set OPENAI_API_KEY env var."
        )
        raise SystemExit(1)
    logger.info(" PressVox server ready, engine=%s", engine.name)


@app.get("/health")
async def health():
    uptime = int(time.time() - _start_time) if _start_time > 0 else 0
    return {
        "status": "ok",
        "engine": engine.name if engine else "none",
        "uptime_seconds": uptime,
    }


@app.websocket("/ws")
async def ws_endpoint(ws: WebSocket) -> None:
    await ws.accept()
    session = Session()

    collector = DashboardCollector.from_config()
    dashboard_task = None
    if collector is not None:
        dashboard_task = asyncio.create_task(collector.run(ws))

    try:
        while True:
            data = await ws.receive()

            if "text" in data:
                await _handle_text(ws, data["text"], session)

            elif "bytes" in data:
                raw = data["bytes"]
                if len(raw) <= 4:
                    logger.warning("Binary frame too short: %d bytes", len(raw))
                    continue
                if session.can_receive_audio():
                    session.audio_buf.append(raw[4:])

    except WebSocketDisconnect:
        logger.info("WebSocket disconnected, session=%s", session.session_id)
    except Exception as exc:
        logger.exception("WebSocket error: %s", exc)
        try:
            await ws.send_json({"type": "error", "message": str(exc)})
        except Exception:
            pass
    finally:
        if dashboard_task is not None:
            dashboard_task.cancel()
            try:
                await dashboard_task
            except asyncio.CancelledError:
                pass


async def _handle_text(ws: WebSocket, raw: str, session: Session) -> None:
    try:
        msg = json.loads(raw)
    except json.JSONDecodeError:
        await ws.send_json({"type": "error", "message": "Invalid JSON"})
        return

    msg_type = msg.get("type")

    if msg_type == "start":
        await _handle_start(ws, session)
    elif msg_type == "stop":
        await _handle_stop(ws, session)
    elif msg_type == "agent":
        await _handle_agent(ws, session, msg.get("press", "short"))
    elif msg_type == "cancel":
        await _handle_cancel(ws, session)
    elif msg_type == "telemetry":
        logger.debug("Telemetry: %s", msg)
    else:
        await ws.send_json({
            "type": "error", "message": f"Unknown message type: {msg_type}"
        })


async def _handle_start(ws: WebSocket, session: Session) -> None:
    try:
        sid = session.start()
        logger.info("Session %s started (streaming mode)", sid)
        await ws.send_json({
            "type": "status", "state": "recording", "session_id": sid
        })
        loop = asyncio.get_running_loop()
        session._transcribe_task = loop.create_task(
            _streaming_transcribe(ws, session)
        )
    except RuntimeError as e:
        await ws.send_json({"type": "error", "message": str(e)})


async def _handle_stop(ws: WebSocket, session: Session) -> None:
    if session.state != SessionState.RECORDING:
        await ws.send_json({
            "type": "error", "message": "No active recording to stop"
        })
        return
    await _finish_streaming(ws, session, press_enter=False)


async def _handle_agent(ws: WebSocket, session: Session, press: str) -> None:
    if session.state != SessionState.RECORDING:
        await ws.send_json({
            "type": "error", "message": "No active recording for agent action"
        })
        return
    await _finish_streaming(ws, session, press_enter=True)


async def _handle_cancel(ws: WebSocket, session: Session) -> None:
    """Cancel current recording — discard everything, no transcription."""
    if session.state != SessionState.RECORDING:
        await ws.send_json({
            "type": "error", "message": "No active recording to cancel"
        })
        return
    task = session._transcribe_task
    if task is not None:
        task.cancel()
        try:
            await task
        except asyncio.CancelledError:
            pass
        session._transcribe_task = None
    session.cancel()
    logger.info("Session %s cancelled by client", session.session_id)


async def _finish_streaming(
    ws: WebSocket, session: Session, *, press_enter: bool
) -> None:
    # Cancel background streaming coroutine
    task = session._transcribe_task
    if task is not None:
        task.cancel()
        try:
            await task
        except asyncio.CancelledError:
            pass
        session._transcribe_task = None

    session.stop()
    await ws.send_json({"type": "status", "state": "transcribing"})
    logger.info("Finishing: transcribing remaining %d bytes...",
                session.audio_buf.byte_count - session.transcribed_offset)

    remaining_text = ""
    try:
        remaining_text = await _transcribe_remaining(session)
    except Exception as exc:
        logger.exception("Final transcription failed")
        await ws.send_json({"type": "error", "message": f"Transcription failed: {exc}"})
    finally:
        session.reset()

    if remaining_text:
        typewrite_text(remaining_text)
        await ws.send_json({"type": "result", "text": remaining_text})

    if press_enter:
        pyautogui.press("enter")
        logger.info("Pressed Enter after agent action")


async def _streaming_transcribe(ws: WebSocket, session: Session) -> None:
    """Background coroutine: poll new PCM, detect silence boundaries, incremental transcribe."""
    detector = SilenceDetector(
        threshold=SILENCE_THRESHOLD,
        min_silence_frames=MIN_SILENCE_FRAMES,
    )
    executor = ThreadPoolExecutor(max_workers=1)
    last_checked_offset = 0

    try:
        while session.state == SessionState.RECORDING:
            await asyncio.sleep(STREAMING_POLL_MS / 1000)

            new_bytes = session.audio_buf.byte_count - last_checked_offset
            if new_bytes < BYTES_PER_FRAME:
                continue

            # Feed PCM frames to silence detector one by one
            pcm = session.audio_buf.slice(last_checked_offset, new_bytes)
            for i in range(0, len(pcm), BYTES_PER_FRAME):
                frame = pcm[i:i + BYTES_PER_FRAME]
                if len(frame) < BYTES_PER_FRAME:
                    break
                is_silent = detector.is_silent(frame)
                boundary = detector.feed(is_silent)

                if boundary:
                    boundary_offset = (
                        last_checked_offset + i + BYTES_PER_FRAME
                    )
                    chunk_length = boundary_offset - session.transcribed_offset
                    if chunk_length < SAMPLE_RATE * (BIT_DEPTH // 8):  # < 1 second
                        continue

                    chunk_pcm = session.audio_buf.slice(
                        session.transcribed_offset, chunk_length
                    )
                    chunk_text = await _transcribe_chunk(chunk_pcm, executor)
                    session.transcribed_offset = boundary_offset

                    if chunk_text:
                        typewrite_text(chunk_text + " ")
                        await ws.send_json({
                            "type": "partial_result", "text": chunk_text
                        })

            # Update checked offset (align to frame boundary)
            last_checked_offset = (
                session.audio_buf.byte_count
                - (session.audio_buf.byte_count % BYTES_PER_FRAME)
            )
    except asyncio.CancelledError:
        pass
    finally:
        executor.shutdown(wait=False)


def _write_chunk_wav(pcm_data: bytes) -> str:
    """Write PCM data to a temporary WAV file, return path."""
    filename = f"pressvox_chunk_{os.getpid()}_{id(pcm_data)}.wav"
    path = os.path.join(TEMP_DIR, filename)
    with wave.open(path, "wb") as wf:
        wf.setnchannels(CHANNELS)
        wf.setsampwidth(BIT_DEPTH // 8)
        wf.setframerate(SAMPLE_RATE)
        wf.writeframes(pcm_data)
    return path


async def _transcribe_chunk(
    pcm_data: bytes, executor: ThreadPoolExecutor
) -> str:
    """Transcribe a PCM chunk asynchronously in thread pool."""
    wav_path = _write_chunk_wav(pcm_data)
    try:
        loop = asyncio.get_running_loop()
        return await loop.run_in_executor(executor, transcribe, wav_path, engine)
    except Exception:
        return ""
    finally:
        try:
            os.unlink(wav_path)
        except OSError:
            pass


async def _transcribe_remaining(session: Session) -> str:
    """Transcribe remaining unprocessed audio in the session."""
    remaining = session.audio_buf.byte_count - session.transcribed_offset
    if remaining < SAMPLE_RATE * (BIT_DEPTH // 8):  # < 1 second
        return ""
    pcm = session.audio_buf.slice(session.transcribed_offset, remaining)
    wav_path = _write_chunk_wav(pcm)
    try:
        loop = asyncio.get_running_loop()
        executor = ThreadPoolExecutor(max_workers=1)
        try:
            return await loop.run_in_executor(executor, transcribe, wav_path, engine)
        finally:
            executor.shutdown(wait=False)
    except Exception:
        return ""
    finally:
        try:
            os.unlink(wav_path)
        except OSError:
            pass


if __name__ == "__main__":
    from server.config import WS_PORT
    uvicorn.run(app, host="0.0.0.0", port=WS_PORT, log_level="info")
