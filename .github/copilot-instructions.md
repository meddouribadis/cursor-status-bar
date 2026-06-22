# Cursor Status Bar — Copilot Agent Instructions

Trust these instructions first. Only search or explore the codebase if the
information here is incomplete or proven wrong by an actual command failure.

## What this repository is

An unofficial Linux/KDE system tray app that shows **Cursor agent activity**
(thinking, tool use, awaiting permission, idle) plus a legacy macOS menu bar app.
Cursor lifecycle hooks (Node.js) write a JSON status file; a native C++/Qt6 tray
binary polls it and updates the tray icon and tooltip.

- **Size:** small (single Git repo).
- **Languages / runtimes:**
  - C++17 + **Qt6 (Widgets/Gui/Core)** (tray app, `src/tray.cpp`) — built with
    **CMake ≥ 3.16** into the `cursor-status-bar` binary.
  - Node.js (hooks, `hooks/*.js`) — **stdlib only, no npm dependencies**.
  - Bash (`install.sh` Linux installer; `build.sh` macOS build).
  - Swift/Cocoa (legacy macOS app, `Sources/`) — builds **only on macOS**.
- The Linux tray is **compiled** (CMake/Qt6). There is no `package.json` or
  Python runtime; Node hooks run the source files directly.

## Critical facts (read before editing)

1. **There is NO test suite, NO linter config, and NO CI/CD.** There is no
   `.github/workflows/`, no `pytest`, no `eslint`, no `flake8`/`mypy` config.
   `.mypy_cache/` exists but is just a stray cache — ignore it. Do not invent a
   CI pipeline or assume one will run. Validate changes manually (see below).
2. **`CLAUDE.md` is git-ignored** and only contains `See @AGENTS.md`. The real
   contributor guide is **`AGENTS.md`** in the repo root — read it for code
   conventions, the IPC contract, and Git Flow rules. Do not rely on `CLAUDE.md`.
3. **Keep the IPC contract stable.** `~/.cursor/statusbar/state.json` fields
   (`state`, `label`, `startedAt`, `ts`, `tool`, `project`, `cwd`, `sessionId`,
   `transcript`) are written by `hooks/update.js` and read by `src/tray.cpp`.
   Add fields additively; never rename one side without updating the other.
4. **Hooks must stay fast, silent, and dependency-free.** They run on every
   agent action. Use only Node stdlib, `os.homedir()` for paths, and
   `process.exit(0)` to exit quickly. Debug logging is gated behind
   `CLAUDE_STATUSBAR_DEBUG=1`.
5. **Platform separation.** Linux work lives in `src/` and `hooks/`. The macOS
   Swift code in `Sources/` and `build.sh` are legacy — do not refactor them when
   fixing Linux issues, and do not try to run `build.sh` on Linux (it needs
   `swiftc`, `codesign`, `xcrun`, and macOS).

## Validate changes (manual — no automated checks exist)

Run these from the repo root. The Node checks are fast (<1s each); the first
CMake configure + build takes a few seconds. Validated with **Qt 6.11, g++ 16,
CMake 4.3, and Node v24** on this machine.

**Always run these after editing the relevant file type:**

- Node hooks — syntax check each edited file (run one at a time; a `for` loop
  over all files can stall under load):
  ```bash
  node --check hooks/update.js
  node --check hooks/install.js
  node --check hooks/lifecycle.js
  node --check hooks/uninstall.js
  ```
- C++/Qt6 tray app — configure once, then build:
  ```bash
  cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
  cmake --build build -j
  ```

**Functional smoke test of a hook** (writes/updates the real state file at
`~/.cursor/statusbar/state.json`):
```bash
printf '%s' '{"tool_name":"Edit","cwd":"/tmp/foo"}' | node hooks/update.js pre
cat ~/.cursor/statusbar/state.json
# Expect: {"state":"tool","label":"Editing","tool":"Edit","project":"foo",...}
```
Event arg maps to: `prompt`→thinking, `pre`→tool, `post`→thinking, `notify`→
permission/waiting, `stop`→done. Hooks read the payload as JSON on **stdin** and
exit immediately; always pipe JSON in or they wait for stdin EOF.

**Run the tray app manually** (needs a desktop session with a system tray; it
runs a Qt event loop, so launch it backgrounded and it will not return):
```bash
./build/cursor-status-bar &
```
To drive it without Cursor, hand-write `~/.cursor/statusbar/state.json`, e.g.
`{"state":"thinking","label":"Thinking…","startedAt":1719000000,"ts":1719000000}`.

**Re-install hooks after editing `hooks/*.js`** so the copies under
`~/.cursor/statusbar/` are refreshed (the installed copies are what Cursor runs):
```bash
node hooks/install.js
```

## Known environment quirks / workarounds

- The interactive shell here is **fish** and the host is under heavy load.
  Chained loops or many commands in one line have stalled mid-run. **Prefer one
  short command per invocation** and avoid `for`-loops over files; this reliably
  avoids the hangs.
- `install.sh` runs `sudo` package-manager installs (`apt`/`dnf`/`pacman`/
  `zypper`) and writes to `~/.cursor/`, `~/.local/share/`, and
  `~/.config/autostart/`. Do **not** run the full `./install.sh` to validate code
  changes — use the targeted commands above instead.
- The macOS `build.sh` cannot run on this Linux box and is not part of any
  Linux change validation.

## Project layout

Repo root files: `AGENTS.md` (the real guide), `README.md`, `CHANGELOG.md`,
`LICENSE`, `Makefile` (agent-tooling symlink setup — unrelated to building this
app), `CMakeLists.txt` (Qt6 build), `install.sh`, `build.sh` (macOS only),
`CLAUDE.md` (git-ignored stub).

```
src/tray.cpp       # Linux tray app — SOURCE OF TRUTH for the UI (C++17/Qt6).
                   #   - polls state.json every 400 ms (m_poll), animates at 5 fps (m_anim)
                   #   - m_glyphs spinner, BRAND #d97757, AMBER #f2ba2d permission dot
                   #   - stale-state safety: thinking >120s / tool >600s -> idle
                   #   - icons drawn inline (sparkIcon/glyphIcon/dotIcon) — no image assets
                   #   - left-click opens the active agent's cwd in Cursor
CMakeLists.txt     # Qt6 Widgets/Gui/Core build -> cursor-status-bar binary.
hooks/
  update.js        # hook handler: stdin JSON + event arg -> atomic write of state.json.
                   #   TOOL_LABELS maps tool names to friendly verbs.
  lifecycle.js     # sessionStart/End: launch tray, track sessions.d/ files.
  install.js       # copy scripts to ~/.cursor/statusbar/ & ~/.local/share/,
                   #   MERGE into ~/.cursor/hooks.json (never clobber user hooks;
                   #   backs up to hooks.json.bak-statusbar), write autostart .desktop.
  uninstall.js     # strip our hooks (matched by the statusbar dir marker), remove files.
  hooks.json       # Claude Code PLUGIN manifest (macOS path), uses ${CLAUDE_PLUGIN_ROOT}.
install.sh         # one-shot Linux installer (Qt6 toolchain + CMake build, then install.js).
build.sh           # macOS-only: swiftc build + sign/notarize DMG. Do not run on Linux.
Sources/           # legacy macOS Swift app (main.swift, LogoFrame.swift, SparkFrames.swift).
assets/            # AppIcon.icns, App_icon.png, download.png (macOS packaging assets).
.claude-plugin/    # Claude Code marketplace manifest JSON (version 0.0.4).
```

Installed runtime paths (created by `hooks/install.js`, not in the repo):
`~/.cursor/statusbar/{update.js,lifecycle.js,state.json,sessions.d/}`,
`~/.local/share/cursor-status-bar/cursor-status-bar`, `~/.cursor/hooks.json`,
`~/.config/autostart/cursor-status-bar.desktop`.

## Code conventions (summary — full detail in AGENTS.md)

- **C++/Qt6:** single-file `StatusTray : QSystemTrayIcon` (no Q_OBJECT, lambda
  connects); brand color `#d97757`; keep the 400 ms poll / 5 fps animation
  timings; JSON via `QJsonDocument`; link only Qt6 Widgets/Gui/Core (no KDE
  Frameworks).
- **Node:** shebang `#!/usr/bin/env node`; read hook JSON from stdin; exit fast;
  `os.homedir()` paths; tool labels live in `TOOL_LABELS` in `update.js`;
  preserve atomic writes (write to temp file, then `rename`).
- **Bash:** `set -euo pipefail`; install the Qt6 build toolchain via the system
  package manager.
- **Commits:** Conventional Commits (`feat:`, `fix:`, `chore:`, `docs:`,
  `refactor:`), lowercase description. **Only commit when explicitly asked.**
- **Branching:** Git Flow. `main` = releases, `develop` = integration; never
  commit directly to `main`. The current remote `origin` is a fork; `upstream`
  points at the original project.

## Trademark

Unofficial side project — not affiliated with Anthropic or Cursor. Do not imply
official endorsement in docs or UI copy.
