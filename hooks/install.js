#!/usr/bin/env node
// Installs the status-bar hooks into ~/.cursor/hooks.json (merging, never clobbering
// existing hooks), copies scripts to ~/.cursor/statusbar/, and copies the compiled
// tray binary to ~/.local/share/cursor-status-bar/.
// Re-runnable: existing status-bar hooks are stripped before re-adding.

const fs = require("fs");
const os = require("os");
const path = require("path");
const cp = require("child_process");

const home = os.homedir();
const sbDir = path.join(home, ".cursor", "statusbar");
const trayDir = path.join(home, ".local", "share", "cursor-status-bar");
const autostartDir = path.join(home, ".config", "autostart");

const MARKER = sbDir; // every hook command we own points inside this dir

const updateDest = path.join(sbDir, "update.js");
const lifecycleDest = path.join(sbDir, "lifecycle.js");
const trayDest = path.join(trayDir, "cursor-status-bar");
const hooksPath = path.join(home, ".cursor", "hooks.json");
const desktopPath = path.join(autostartDir, "cursor-status-bar.desktop");
const node = process.execPath;

// Locate the compiled tray binary relative to this script (built by CMake into
// ../build, see install.sh).
const scriptDir = __dirname;
const srcTray = path.join(scriptDir, "..", "build", "cursor-status-bar");

fs.mkdirSync(sbDir, { recursive: true });
fs.mkdirSync(trayDir, { recursive: true });
fs.mkdirSync(autostartDir, { recursive: true });

fs.copyFileSync(path.join(scriptDir, "update.js"), updateDest);
fs.copyFileSync(path.join(scriptDir, "lifecycle.js"), lifecycleDest);

if (fs.existsSync(srcTray)) {
  fs.copyFileSync(srcTray, trayDest);
  fs.chmodSync(trayDest, 0o755);
  console.log("Copied tray binary to", trayDest);
} else {
  console.warn("Warning: tray binary not found at", srcTray,
    "\n  Build it first:  cmake -S . -B build && cmake --build build");
}

// ── ~/.cursor/hooks.json ────────────────────────────────────────────

let config = { version: 1, hooks: {} };
if (fs.existsSync(hooksPath)) {
  try {
    config = JSON.parse(fs.readFileSync(hooksPath, "utf8"));
    const bak = hooksPath + ".bak-statusbar";
    if (!fs.existsSync(bak)) fs.copyFileSync(hooksPath, bak);
  } catch {}
}
config.version = config.version ?? 1;
config.hooks = config.hooks || {};

// Strip any commands we previously installed (identified by MARKER in the command string).
const strip = (arr) => (arr || []).filter((h) => !(h.command || "").includes(MARKER));

const cmd = (evt) => `${node} "${updateDest}" ${evt}`;
const life = (evt) => `${node} "${lifecycleDest}" ${evt}`;

// Status hooks — drive the animated tray icon
config.hooks.beforeSubmitPrompt = [...strip(config.hooks.beforeSubmitPrompt), { command: cmd("prompt") }];
config.hooks.preToolUse         = [...strip(config.hooks.preToolUse),         { command: cmd("pre") }];
config.hooks.postToolUse        = [...strip(config.hooks.postToolUse),        { command: cmd("post") }];
config.hooks.stop               = [...strip(config.hooks.stop),               { command: cmd("stop") }];
// Lifecycle hooks — launch the tray on session start, track session files
config.hooks.sessionStart       = [...strip(config.hooks.sessionStart),       { command: life("start") }];
config.hooks.sessionEnd         = [...strip(config.hooks.sessionEnd),         { command: life("end") }];

fs.writeFileSync(hooksPath, JSON.stringify(config, null, 2) + "\n");
console.log("Installed hooks into", hooksPath);

// ── autostart .desktop entry ────────────────────────────────────────

const desktop = `[Desktop Entry]
Type=Application
Name=Cursor Status Bar
Comment=System tray indicator for Cursor agent activity
Exec=${trayDest}
Icon=utilities-system-monitor
Terminal=false
X-GNOME-Autostart-enabled=true
`;
fs.writeFileSync(desktopPath, desktop);
console.log("Created autostart entry at", desktopPath);
console.log("\nDone. Start a new Cursor session to activate the hooks.");
console.log("The tray app will launch automatically on your next login,");
console.log("or run it now: ", trayDest);
