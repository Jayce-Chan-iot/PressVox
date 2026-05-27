"""Voxa WebSocket 服务端入口。

启动方式:
    python -m server.main
    uvicorn server.main:app --host 0.0.0.0 --port 8765
"""
from __future__ import annotations

import json
import logging

from fastapi import FastAPI, WebSocket, WebSocketDisconnect
import uvicorn

from server.session import Session, SessionState
from server.output import paste_text, execute_agent
from server.transcriber import detect_engine, transcribe, EngineType

logging.basicConfig(
    level=logging.INFO,
    format="%(asctime)s [%(levelname)s] %(name)s: %(message)s",
)
logger = logging.getLogger("voxa")

app = FastAPI(title="Voxa Server")

engine: EngineType | None = None


@app.on_event("startup")
async def startup() -> None:
    global engine
    engine = detect_engine()
    if engine is None:
        logger.error(
            "No Whisper engine available. "
            "Install mlx-whisper (macOS) or faster-whisper (Windows), "
            "or set OPENAI_API_KEY env var."
        )
        raise SystemExit(1)
    logger.info("Voxa server ready, engine=%s", engine.name)


@app.get("/health")
async def health():
    return {"status": "ok", "engine": engine.name if engine else "none"}


@app.websocket("/ws")
async def ws_endpoint(ws: WebSocket) -> None:
    await ws.accept()
    session = Session()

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


async def _handle_text(ws: WebSocket, raw: str, session: Session) -> None:
    try:
        msg = json.loads(raw)
    except json.JSONDecodeError:
        await ws.send_json({"type": "error", "message": "Invalid JSON"})
        return

    msg_type = msg.get("type")

    if msg_type == "start":
        try:
            sid = session.start()
            logger.info("Session %s started", sid)
            await ws.send_json({
                "type": "status", "state": "recording", "session_id": sid
            })
        except RuntimeError as e:
            await ws.send_json({"type": "error", "message": str(e)})

    elif msg_type == "stop":
        if session.state != SessionState.RECORDING:
            await ws.send_json({
                "type": "error", "message": "No active recording to stop"
            })
            return
        await _transcribe_and_output(ws, session, agent_action=None)

    elif msg_type == "agent":
        press = msg.get("press", "short")
        action = "execute" if press == "long" else "paste"
        if session.state != SessionState.RECORDING:
            await ws.send_json({
                "type": "error", "message": "No active recording for agent action"
            })
            return
        await _transcribe_and_output(ws, session, agent_action=action)

    else:
        await ws.send_json({
            "type": "error", "message": f"Unknown message type: {msg_type}"
        })


async def _transcribe_and_output(
    ws: WebSocket,
    session: Session,
    agent_action: str | None,
) -> None:
    session.stop()
    await ws.send_json({"type": "status", "state": "transcribing"})
    logger.info("Transcribing %d bytes...", session.audio_buf.byte_count)

    try:
        wav_path = session.audio_buf.write_wav(session.session_id or "unknown")
        text = transcribe(wav_path, engine)
        await ws.send_json({"type": "result", "text": text})
        logger.info("Transcription: %s", text[:100])

        if agent_action == "execute":
            execute_agent(text)
        elif agent_action == "paste":
            paste_text(text)
        # agent_action is None → pure stop, no output

    except ValueError:
        await ws.send_json({"type": "error", "message": "No audio recorded"})
    except Exception as exc:
        logger.exception("Transcription failed")
        await ws.send_json({"type": "error", "message": f"Transcription failed: {exc}"})
    finally:
        session.reset()


if __name__ == "__main__":
    uvicorn.run(app, host="0.0.0.0", port=8765, log_level="info")
