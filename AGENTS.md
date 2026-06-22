# Cursor Status Bar — Agent Guidelines

Unofficial Linux/KDE system tray app that shows Cursor agent activity (thinking, tool use, permissions, idle). Cursor hooks write status to a JSON file; a native C++/Qt6 tray binary polls it and updates the icon.

## Tech Stack

| Layer | Technology |
|---|---|
| Tray UI | C++17, Qt6 (Widgets) — built with CMake |
| Hooks | Node.js (stdlib only — no npm deps) |
| Installer | Bash (`install.sh`) + `hooks/install.js` |
| Legacy macOS | Swift/Cocoa in `Sources/` (Claude Code menu bar app) |

## Architecture

```
Cursor lifecycle hooks (Node)
        │
        ▼
~/.cursor/statusbar/state.json   ← atomic writes from update.js
        │
        ▼  (poll every 400 ms)
~/.local/share/cursor-status-bar/cursor-status-bar   ← Qt6 system tray binary
```

**Hook → state mapping** (see `hooks/update.js`):

| Hook event | Tray state |
|---|---|
| `beforeSubmitPrompt` | `thinking` |
| `preToolUse` | `tool` (+ friendly label) |
| `postToolUse` | `thinking` |
| `notify` | `permission` (or `waiting`) |
| `stop` | `done` / idle |
| `sessionStart` | launch tray if not running |
| `sessionEnd` | remove session file |

**Installed paths** (created by `hooks/install.js`):

- `~/.cursor/statusbar/` — `update.js`, `lifecycle.js`, `state.json`, `sessions.d/`
- `~/.local/share/cursor-status-bar/cursor-status-bar` — compiled tray binary
- `~/.cursor/hooks.json` — merged hooks (backup: `hooks.json.bak-statusbar`)
- `~/.config/autostart/cursor-status-bar.desktop` — login autostart

## Project Layout

```
src/tray.cpp         # Linux tray app (source of truth)
CMakeLists.txt       # Qt6 build → cursor-status-bar binary
hooks/
  install.js         # install / merge hooks, copy files, autostart
  uninstall.js       # remove hooks and installed files
  update.js          # hook handler → state.json
  lifecycle.js       # session start/end → launch tray
  hooks.json         # Claude Code plugin hook manifest (macOS path)
install.sh           # one-shot Linux installer (Qt6 build + hooks)
Sources/             # legacy macOS Swift app (do not mix with Linux changes)
```

## Development Principles

1. **Keep the IPC contract stable.** `state.json` fields (`state`, `label`, `startedAt`, `ts`, `tool`, `project`, `cwd`, `sessionId`) are read by the tray. Add fields additively; do not rename without updating both sides.
2. **Hooks must be fast and silent.** Hook scripts run on every agent action. Avoid heavy work, network calls, or logging unless `CLAUDE_STATUSBAR_DEBUG=1`.
3. **Never clobber user hooks.** `install.js` merges into `~/.cursor/hooks.json` by stripping only commands that reference `~/.cursor/statusbar`, then re-adding ours. Always preserve unrelated hooks.
4. **Atomic state writes.** `update.js` writes to a temp file and renames — keep this pattern to avoid partial reads.
5. **Minimize dependencies.** Node hooks use only stdlib. The tray links Qt6 Widgets/Gui/Core only (no KDE Frameworks). Do not add npm packages or extra Qt modules without explicit request.
6. **Platform separation.** Linux work lives in `src/` and `hooks/`. macOS Swift code in `Sources/` is legacy; do not refactor it when fixing Linux issues.

## Code Conventions

### C++ / Qt6 (`src/tray.cpp`)

- Single-file `StatusTray : QSystemTrayIcon`; no Q_OBJECT (lambdas/functor connects, no custom signals).
- Qt timers: 400 ms poll (`m_poll`), 5 fps animation (`m_anim`).
- Brand color `#d97757`, permission dot `#f2ba2d`.
- Stale-state safety net: `thinking` older than 2 min / `tool` older than 10 min → idle.
- Icon rendering is inline (`glyphIcon`, `sparkIcon`, `dotIcon`) — no external image assets.
- Left-click opens the most recently active agent's `cwd` in Cursor; right-click shows the native menu.
- JSON via `QJsonDocument`; no external libraries.

### Node (`hooks/*.js`)

- Shebang `#!/usr/bin/env node`.
- Read hook JSON from stdin; exit quickly with `process.exit(0)`.
- Use `os.homedir()` for paths, not hardcoded `/home/...`.
- Friendly tool labels live in `TOOL_LABELS` inside `update.js`.

### Bash (`install.sh`)

- `set -euo pipefail`.
- Install the Qt6 build toolchain (`cmake`, `g++`, Qt6 base) via the system package manager (`dnf`, `apt`, `pacman`, `zypper`).

## Testing Changes

1. **Build the tray:** `cmake -S . -B build && cmake --build build -j`, then run `./build/cursor-status-bar` and manually write `~/.cursor/statusbar/state.json`:
   ```json
   {"state":"thinking","label":"Thinking…","startedAt":1719000000,"ts":1719000000}
   ```
2. **Hooks:** after editing `hooks/`, re-run `node hooks/install.js` to copy scripts (and the built binary) into place.
3. **Full flow:** start a new Cursor session so hooks reload; watch the tray icon during agent turns.
4. **Debug hook payloads:** `CLAUDE_STATUSBAR_DEBUG=1` appends to `~/.cursor/statusbar/hooks.log`.

## Common Tasks

| Task | Command |
|---|---|
| Install | `./install.sh` |
| Build the binary | `cmake -S . -B build && cmake --build build -j` |
| Re-install hooks only | `node hooks/install.js` |
| Uninstall | `node hooks/uninstall.js` |
| Run tray manually | `~/.local/share/cursor-status-bar/cursor-status-bar` |

## Git / Commits

- Use conventional commits: `feat:`, `fix:`, `chore:`, `docs:`, `refactor:`.
- Lowercase description after the prefix.
- Only commit when explicitly asked.

### Git Flow

This repo follows the **Git Flow** branching model. The Git Flow CLI is installed — use it instead of raw branch commands.

- Branches: `main` (production releases), `develop` (integration). Supporting branches: `feature/*`, `release/*`, `hotfix/*`, `support/*`.
- Start/finish work via the CLI:
  - Feature: `git flow feature start <name>` → `git flow feature finish <name>`
  - Release: `git flow release start <version>` → `git flow release finish <version>`
  - Hotfix: `git flow hotfix start <version>` → `git flow hotfix finish <version>`
- Branch off `develop` for features; release and hotfix branches merge into both `main` and `develop`.
- Never commit directly to `main`. Only commit when explicitly asked.

## Trademark

This is an unofficial side project — not affiliated with Anthropic or Cursor. Do not imply official endorsement in docs or UI copy.
