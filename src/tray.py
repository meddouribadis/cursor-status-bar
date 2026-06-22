#!/usr/bin/env python3
"""Cursor Status Bar — KDE/Linux system tray indicator for Cursor agent activity.

Polls ~/.cursor/statusbar/state.json (written by Cursor hooks) and shows:
  - Animated spark glyph while the agent is thinking or using a tool
  - Yellow dot when awaiting permission
  - Static spark when idle / done
  - Live elapsed timer in the tooltip
"""

import sys
import json
import time
import math
import subprocess
from pathlib import Path

from PyQt5.QtWidgets import QApplication, QSystemTrayIcon, QMenu, QAction
from PyQt5.QtGui import (
    QIcon, QPixmap, QColor, QPainter, QBrush, QFont, QPen, QPainterPath
)
from PyQt5.QtCore import QTimer, Qt, QRectF, QPointF

HOME = Path.home()
STATE_PATH = HOME / ".cursor" / "statusbar" / "state.json"

BRAND = QColor(0xD9, 0x77, 0x57)   # #d97757  Anthropic Orange
AMBER = QColor(0xF2, 0xBA, 0x2D)   # permission yellow

ICON_SIZE = 22                       # system tray icon pixels (22 is standard on KDE)

# Claude Code terminal spinner glyphs — same set as the original macOS app
GLYPHS = ["✻", "✽", "✶", "✳", "✢"]
ANIM_FPS = 5                         # glyph changes per second

# If the state.json hasn't been updated in this many seconds, treat as idle.
# "thinking" (AI reasoning) rarely exceeds 2 min; "tool" (command running) may take longer.
STALE_THINKING_S = 120   # 2 minutes
STALE_TOOL_S     = 600   # 10 minutes


class StatusTray(QSystemTrayIcon):
    def __init__(self) -> None:
        super().__init__()

        self._state: dict = {}
        self._last_mtime: float = 0.0
        self._frame: int = 0
        self._animating: bool = False
        self._show_timer: bool = True
        self._active_label: str = ""
        self._started_at: float = 0.0

        self._build_menu()
        self.setIcon(self._spark(BRAND))
        self.setToolTip("Cursor Status Bar")
        self.setVisible(True)

        self._poll = QTimer(self)
        self._poll.timeout.connect(self._tick)
        self._poll.start(400)

        self._anim = QTimer(self)
        self._anim.timeout.connect(self._step)

        self._tick()

    # ── menu ───────────────────────────────────────────────────────────

    def _build_menu(self) -> None:
        menu = QMenu()

        open_act = QAction("Open Cursor", menu)
        open_act.triggered.connect(self._open_cursor)
        menu.addAction(open_act)
        menu.addSeparator()

        self._timer_act = QAction("Show timer", menu)
        self._timer_act.setCheckable(True)
        self._timer_act.setChecked(self._show_timer)
        self._timer_act.triggered.connect(self._toggle_timer)
        menu.addAction(self._timer_act)
        menu.addSeparator()

        quit_act = QAction("Quit Cursor Status Bar", menu)
        quit_act.triggered.connect(QApplication.instance().quit)
        menu.addAction(quit_act)

        self.setContextMenu(menu)

    @staticmethod
    def _open_cursor() -> None:
        try:
            subprocess.Popen(
                ["cursor"], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL
            )
        except FileNotFoundError:
            pass

    def _toggle_timer(self) -> None:
        self._show_timer = not self._show_timer
        self._timer_act.setChecked(self._show_timer)
        self._refresh_tooltip()

    # ── polling ────────────────────────────────────────────────────────

    def _tick(self) -> None:
        try:
            mtime = STATE_PATH.stat().st_mtime
            if mtime != self._last_mtime:
                self._last_mtime = mtime
                self._state = json.loads(STATE_PATH.read_text())
        except Exception:
            pass
        self._evaluate()

    def _evaluate(self) -> None:
        state = self._state.get("state", "idle")
        label = self._state.get("label", "")
        started = float(self._state.get("startedAt", 0))
        ts = float(self._state.get("ts", 0))
        age = time.time() - ts if ts else 9999.0

        # If no hook has fired in a while, assume the agent finished without
        # sending a stop event. Reasoning stales faster than long tool calls.
        stale_limit = STALE_THINKING_S if state == "thinking" else STALE_TOOL_S
        if state in ("thinking", "tool") and age > stale_limit:
            state, label = "idle", ""

        if state == "thinking":
            self._start_anim(label or "Thinking…", started)
        elif state == "tool":
            self._start_anim(label or "Working…", started)
        elif state == "permission":
            self._stop_anim()
            self.setIcon(self._dot(AMBER))
            self.setToolTip("Awaiting permission")
        elif state == "waiting":
            self._stop_anim()
            self.setIcon(self._spark(BRAND))
            self.setToolTip(label or "Waiting")
        else:
            self._stop_anim()
            self.setIcon(self._spark(BRAND))
            self.setToolTip("Cursor Status Bar")

    # ── animation ──────────────────────────────────────────────────────

    def _start_anim(self, label: str, started_at: float) -> None:
        self._active_label = label
        self._started_at = started_at
        if not self._animating:
            self._anim.start(1000 // ANIM_FPS)
            self._animating = True
        self._refresh_tooltip()

    def _stop_anim(self) -> None:
        if self._animating:
            self._anim.stop()
            self._animating = False
        self._active_label = ""
        self._started_at = 0.0
        self._frame = 0

    def _step(self) -> None:
        self._frame = (self._frame + 1) % len(GLYPHS)
        self._render_active()

    def _elapsed_str(self) -> str:
        if not (self._show_timer and self._started_at > 0):
            return ""
        secs = max(0, int(time.time() - self._started_at))
        m, s = divmod(secs, 60)
        return f"{m}m {s}s" if m else f"{s}s"

    def _render_active(self) -> None:
        """Update icon and tooltip for the current animation frame."""
        elapsed = self._elapsed_str()
        glyph = GLYPHS[self._frame]
        if elapsed:
            self.setIcon(self._glyph_with_time(glyph, BRAND, elapsed))
        else:
            self.setIcon(self._glyph(glyph, BRAND))
        tip = self._active_label
        if elapsed:
            tip += "  " + elapsed
        self.setToolTip(tip)

    def _refresh_tooltip(self) -> None:
        """Called when timer toggle changes while animating."""
        self._render_active()

    # ── icon factories ──────────────────────────────────────────────────

    def _glyph(self, glyph: str, color: QColor) -> QIcon:
        """Render a single Unicode glyph centered on a transparent icon."""
        px = QPixmap(ICON_SIZE, ICON_SIZE)
        px.fill(Qt.transparent)
        p = QPainter(px)
        p.setRenderHint(QPainter.Antialiasing)
        p.setRenderHint(QPainter.TextAntialiasing)
        font = QFont()
        font.setPixelSize(ICON_SIZE - 2)
        font.setBold(True)
        p.setFont(font)
        p.setPen(color)
        p.drawText(QRectF(0, 0, ICON_SIZE, ICON_SIZE), Qt.AlignCenter, glyph)
        p.end()
        return QIcon(px)

    def _glyph_with_time(self, glyph: str, color: QColor, elapsed: str) -> QIcon:
        """Render glyph + elapsed time side-by-side in a wide icon."""
        time_font = QFont("monospace")
        time_font.setPixelSize(ICON_SIZE - 6)
        fm = __import__("PyQt5.QtGui", fromlist=["QFontMetrics"]).QFontMetrics(time_font)
        text_w = fm.horizontalAdvance(elapsed) + 4
        total_w = ICON_SIZE + text_w

        px = QPixmap(total_w, ICON_SIZE)
        px.fill(Qt.transparent)
        p = QPainter(px)
        p.setRenderHint(QPainter.Antialiasing)
        p.setRenderHint(QPainter.TextAntialiasing)

        # Glyph on the left
        glyph_font = QFont()
        glyph_font.setPixelSize(ICON_SIZE - 2)
        glyph_font.setBold(True)
        p.setFont(glyph_font)
        p.setPen(color)
        p.drawText(QRectF(0, 0, ICON_SIZE, ICON_SIZE), Qt.AlignCenter, glyph)

        # Elapsed time on the right
        p.setFont(time_font)
        p.drawText(QRectF(ICON_SIZE, 0, text_w, ICON_SIZE), Qt.AlignVCenter | Qt.AlignLeft, elapsed)
        p.end()
        return QIcon(px)

    def _spark(self, color: QColor) -> QIcon:
        """4-pointed star / spark — mirrors the Claude logo silhouette."""
        px = QPixmap(ICON_SIZE, ICON_SIZE)
        px.fill(Qt.transparent)
        p = QPainter(px)
        p.setRenderHint(QPainter.Antialiasing)

        cx = cy = ICON_SIZE / 2.0
        outer = ICON_SIZE * 0.44
        inner = ICON_SIZE * 0.12

        pts = [
            QPointF(
                cx + (outer if i % 2 == 0 else inner) * math.cos(math.pi / 4 * i - math.pi / 4),
                cy + (outer if i % 2 == 0 else inner) * math.sin(math.pi / 4 * i - math.pi / 4),
            )
            for i in range(8)
        ]
        path = QPainterPath()
        path.moveTo(pts[0])
        for pt in pts[1:]:
            path.lineTo(pt)
        path.closeSubpath()

        p.setBrush(QBrush(color))
        p.setPen(Qt.NoPen)
        p.drawPath(path)
        p.end()
        return QIcon(px)

    def _dot(self, color: QColor) -> QIcon:
        """Filled circle — used for the 'awaiting permission' state."""
        px = QPixmap(ICON_SIZE, ICON_SIZE)
        px.fill(Qt.transparent)
        p = QPainter(px)
        p.setRenderHint(QPainter.Antialiasing)
        d = ICON_SIZE * 0.5
        x = (ICON_SIZE - d) / 2.0
        p.setBrush(QBrush(color))
        p.setPen(Qt.NoPen)
        p.drawEllipse(QRectF(x, x, d, d))
        p.end()
        return QIcon(px)


def main() -> None:
    app = QApplication(sys.argv)
    app.setApplicationName("Cursor Status Bar")
    app.setQuitOnLastWindowClosed(False)

    if not QSystemTrayIcon.isSystemTrayAvailable():
        print("System tray not available.", file=sys.stderr)
        sys.exit(1)

    tray = StatusTray()
    sys.exit(app.exec_())


if __name__ == "__main__":
    main()
