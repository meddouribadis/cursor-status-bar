#!/usr/bin/env node
// SessionStart/SessionEnd lifecycle: launch the tray app when Cursor opens a session
// and track active sessions so the app knows when all sessions have ended.
//
// Active sessions are tracked as one file per conversation id under sessions.d/.
// Usage: node lifecycle.js <start|end>   (hook JSON arrives on stdin)

const fs = require("fs");
const os = require("os");
const path = require("path");
const cp = require("child_process");

const dir = path.join(os.homedir(), ".cursor", "statusbar");
const sessDir = path.join(dir, "sessions.d");
const trayScript = path.join(os.homedir(), ".local", "share", "cursor-status-bar", "tray.py");
const event = process.argv[2];

fs.mkdirSync(sessDir, { recursive: true });

const running = () => {
  try { cp.execSync("pgrep -f cursor-status-bar", { stdio: "ignore" }); return true; } catch { return false; }
};
const safeId = (s) => String(s || "").replace(/[^A-Za-z0-9_.-]/g, "").slice(0, 64) || "unknown";

let input = "", done = false;
process.stdin.on("data", (d) => (input += d));
process.stdin.on("end", () => run());
process.stdin.on("error", () => run());
setTimeout(run, 1000);

function run() {
  if (done) return; done = true;
  let id = "";
  try {
    const p = JSON.parse(input);
    id = p.conversation_id || p.session_id || "";
  } catch {}
  id = safeId(id);

  if (event === "start") {
    // Clear stale session files left by a previous crash.
    if (!running()) {
      try { for (const f of fs.readdirSync(sessDir)) fs.rmSync(path.join(sessDir, f), { force: true }); } catch {}
    }
    try { fs.writeFileSync(path.join(sessDir, id), ""); } catch {}

    if (!running() && fs.existsSync(trayScript)) {
      cp.spawn("python3", [trayScript], { stdio: "ignore", detached: true }).unref();
    }
  } else if (event === "end") {
    try { fs.rmSync(path.join(sessDir, id), { force: true }); } catch {}
  }
  process.exit(0);
}
