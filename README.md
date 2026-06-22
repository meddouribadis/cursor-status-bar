# Cursor Status Bar

A tiny KDE/Linux system tray app that shows **Cursor agent's live status**: an animated spark while it's thinking or running a tool, and the elapsed time of the current turn. It sits in your system tray and stays out of the way.

> Built so you can tab away during a long "thinking" stretch and still see, at a glance, whether Cursor is working or done.

## What it shows

- **Thinking / working** — the spark glyph animates (✻ ✽ ✶ ✳ ✢), with a live `1m 1s` timer in the tooltip.
- **Running a tool** — a short label in the tooltip (`Editing`, `Reading`, `Running command`, `Using tool`, …).
- **Awaiting permission** — a paused yellow dot.
- **Idle / done** — rests on the orange Claude spark.

Right-click the tray icon for the menu: **Open Cursor**, **Show timer** toggle, **Quit**.

## Requirements

- Linux with KDE Plasma (or any desktop with a system tray)
- Python 3.8+
- PyQt5
- Node.js (used by the hook scripts)
- [Cursor](https://cursor.com) with agent hooks support

## Install

```bash
git clone https://github.com/m1ckc3s/claude-status-bar
cd claude-status-bar
./install.sh
```

The installer:
1. Installs PyQt5 (via your system package manager or pip as a fallback).
2. Copies scripts to `~/.cursor/statusbar/` and `~/.local/share/cursor-status-bar/`.
3. Merges hooks into `~/.cursor/hooks.json` without touching your existing hooks.
4. Creates an autostart entry so the app relaunches after login.
5. Optionally starts the tray app immediately.

> **Already have a Cursor session open?** Restart it (or start a new one) once so it picks up the new hooks.

If the installer ever doesn't run, install manually:

```bash
pip3 install --user PyQt5          # if not already present
node hooks/install.js              # wires the hooks
python3 ~/.local/share/cursor-status-bar/tray.py &
```

## How it works

Cursor fires hooks on its lifecycle events. Small Node.js scripts write the current status to `~/.cursor/statusbar/state.json`; the tray app polls that file every 400 ms and updates the icon + tooltip.

| Cursor hook | What it means | Tray state |
|---|---|---|
| `beforeSubmitPrompt` | You sent a message | Thinking… (animated) |
| `preToolUse` | Agent about to use a tool | Tool label (animated) |
| `postToolUse` | Tool done, back to thinking | Thinking… (animated) |
| `stop` | Agent finished | Idle (static spark) |
| `sessionStart` | Session opened | Tray app launched |
| `sessionEnd` | Session closed | Session file removed |

The hooks installer merges into `~/.cursor/hooks.json` without clobbering your existing hooks, and backs the file up first (`hooks.json.bak-statusbar`).

## Uninstall

```bash
node hooks/uninstall.js
```

This removes our hooks from `~/.cursor/hooks.json`, deletes the autostart entry, and stops the tray app. Then delete the cloned repo.

## macOS version

The original macOS menu bar app (Swift/Cocoa, targeting Claude Code) is in `Sources/`. See the [original README history](https://github.com/m1ckc3s/claude-status-bar) for macOS install instructions.

## Trademark / not affiliated

This is an unofficial, open-source side project. **It is not affiliated with, endorsed by, or sponsored by Anthropic or Cursor.** "Claude" and the Claude logo are trademarks of Anthropic. "Cursor" is a trademark of Anysphere, Inc.

## License

MIT
