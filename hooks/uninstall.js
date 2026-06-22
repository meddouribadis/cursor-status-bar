#!/usr/bin/env node
// Removes status-bar hooks from ~/.cursor/hooks.json and cleans up installed files.

const fs = require("fs");
const os = require("os");
const path = require("path");
const cp = require("child_process");

const home = os.homedir();
const sbDir = path.join(home, ".cursor", "statusbar");
const trayDir = path.join(home, ".local", "share", "cursor-status-bar");
const hooksPath = path.join(home, ".cursor", "hooks.json");
const desktopPath = path.join(home, ".config", "autostart", "cursor-status-bar.desktop");

const MARKER = sbDir;

// Kill the running tray app.
try { cp.execSync("pkill -f cursor-status-bar", { stdio: "ignore" }); } catch {}

// Strip our hooks from hooks.json.
if (fs.existsSync(hooksPath)) {
  const config = JSON.parse(fs.readFileSync(hooksPath, "utf8"));
  const strip = (arr) => (arr || []).filter((h) => !(h.command || "").includes(MARKER));
  for (const evt of Object.keys(config.hooks || {})) {
    config.hooks[evt] = strip(config.hooks[evt]);
    if (config.hooks[evt].length === 0) delete config.hooks[evt];
  }
  fs.writeFileSync(hooksPath, JSON.stringify(config, null, 2) + "\n");
  console.log("Removed status-bar hooks from", hooksPath);
}

// Remove the autostart entry.
try { fs.rmSync(desktopPath, { force: true }); console.log("Removed autostart entry."); } catch {}

// Remove installed scripts.
try { fs.rmSync(sbDir, { recursive: true, force: true }); console.log("Removed", sbDir); } catch {}
try { fs.rmSync(trayDir, { recursive: true, force: true }); console.log("Removed", trayDir); } catch {}

console.log("\nUninstalled. Restart Cursor for the hook changes to take effect.");
