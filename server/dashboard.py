"""Dashboard data collector: polls ccsswitch SQLite and active window,
pushing updates to ESP32 via WebSocket.

Optional module — disabled when config.yaml is absent.
"""
from __future__ import annotations

import asyncio
import logging
import os
import sqlite3
import time
from pathlib import Path

logger = logging.getLogger(__name__)

try:
    import pygetwindow as gw
    HAS_PYGETWINDOW = True
except ImportError:
    HAS_PYGETWINDOW = False


def _load_config(config_path: str | None = None) -> dict | None:
    """Load dashboard config from YAML file. Returns None if unavailable."""
    if config_path is None:
        candidates = [
            Path(__file__).resolve().parent / "config.yaml",
            Path("config.yaml"),
        ]
    else:
        candidates = [Path(config_path)]

    for p in candidates:
        if p.exists():
            try:
                import yaml
                return yaml.safe_load(p.read_text(encoding="utf-8"))
            except Exception:
                logger.warning("Failed to parse %s, dashboard disabled", p)
                return None

    return None


class DashboardCollector:
    """Polls ccsswitch SQLite + active window, pushes deltas to ESP32 over WebSocket.

    Designed to run as an asyncio background task alongside the streaming
    coroutine.  All failures are caught silently — the dashboard is
    non-critical and must never break core voice input.
    """

    def __init__(
        self,
        ccswitch_db_path: str,
        daily_limit: int = 1_000_000,
        window_interval: float = 1.0,
        db_interval: float = 2.0,
    ) -> None:
        self._db_path = ccswitch_db_path
        self._daily_limit = daily_limit
        self._window_interval = window_interval
        self._db_interval = db_interval

        self._last_window = ""
        self._last_session = -1
        self._last_daily = -1
        self._last_db_poll = 0.0

    @staticmethod
    def from_config(config: dict | None = None) -> DashboardCollector | None:
        """Factory: create from config dict, or return None if dashboard should be disabled."""
        if config is None:
            config = _load_config()
        if config is None:
            return None

        db_path = config.get("ccswitch_db", "")
        if not db_path:
            logger.info("ccswitch_db not configured, dashboard disabled")
            return None

        dashboard_cfg = config.get("dashboard", {})
        return DashboardCollector(
            ccswitch_db_path=db_path,
            daily_limit=dashboard_cfg.get("daily_token_limit", 1_000_000),
            window_interval=dashboard_cfg.get("window_poll_sec", 1.0),
            db_interval=dashboard_cfg.get("db_poll_sec", 2.0),
        )

    def _get_active_window(self) -> str:
        """Return sanitised foreground window title, or empty string."""
        if not HAS_PYGETWINDOW:
            return ""
        try:
            win = gw.getActiveWindow()
            if not win or not win.title:
                return ""
            title = win.title.strip()
            for suffix in (" —  PressVox ", " - VSCode", " - Claude Code"):
                title = title.replace(suffix, "")
            return title[:48]
        except Exception:
            return ""

    def _read_ccswitch_usage(self) -> tuple[int, int]:
        """Read (session_total, daily_total) from ccsswitch SQLite database."""
        if not os.path.isfile(self._db_path):
            return 0, 0
        try:
            conn = sqlite3.connect(self._db_path, timeout=2)
            conn.row_factory = sqlite3.Row
            cur = conn.cursor()

            cur.execute(
                "SELECT SUM(input_tokens + output_tokens) AS total "
                "FROM usage_records "
                "WHERE session_id = ("
                "  SELECT id FROM sessions ORDER BY last_active_at DESC LIMIT 1"
                ")"
            )
            row = cur.fetchone()
            session_total = row["total"] if row and row["total"] is not None else 0

            cur.execute(
                "SELECT SUM(input_tokens + output_tokens) AS total "
                "FROM usage_records "
                "WHERE date(timestamp/1000, 'unixepoch') = date('now')"
            )
            row = cur.fetchone()
            daily_total = row["total"] if row and row["total"] is not None else 0

            conn.close()
            return session_total, daily_total
        except Exception:
            return 0, 0

    async def run(self, ws) -> None:
        """Background coroutine: poll and push on change.

        Exits silently when the WebSocket is closed or an unrecoverable
        send error occurs.
        """
        logger.info(
            "Dashboard collector started (window=%.1fs, db=%.1fs)",
            self._window_interval,
            self._db_interval,
        )
        try:
            while True:
                pushed = False

                # --- window check (every tick) ---
                win = self._get_active_window()
                if win and win != self._last_window:
                    self._last_window = win
                    await ws.send_json({"type": "window_info", "name": win})
                    pushed = True

                # --- token check (throttled by db_interval) ---
                now = time.monotonic()
                if now - self._last_db_poll >= self._db_interval:
                    self._last_db_poll = now
                    session, daily = self._read_ccswitch_usage()
                    if session != self._last_session or daily != self._last_daily:
                        self._last_session = session
                        self._last_daily = daily
                        await ws.send_json({
                            "type": "token_usage",
                            "session_total": session,
                            "daily_total": daily,
                            "daily_limit": self._daily_limit,
                        })
                        pushed = True

                # Shorter sleep when data is changing (debounce),
                # longer when idle (save CPU).
                await asyncio.sleep(0.3 if pushed else self._window_interval)

        except Exception:
            logger.debug("Dashboard collector exiting (connection closed)")
