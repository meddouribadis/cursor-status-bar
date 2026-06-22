#!/usr/bin/env node
// Invoked by Cursor hooks. Reads the hook JSON payload on stdin, maps the
// event to a status, and atomically writes ~/.cursor/statusbar/state.json.
// Usage: node update.js <prompt|pre|post|stop>

const fs = require("fs");
const os = require("os");
const path = require("path");

const dir = path.join(os.homedir(), ".cursor", "statusbar");
const sessDir = path.join(dir, "sessions.d");
const statePath = path.join(dir, "state.json");
const event = process.argv[2] || "";

const safeId = (s) => String(s || "").replace(/[^A-Za-z0-9_.-]/g, "").slice(0, 64) || "default";

function writeAtomic(file, obj) {
  const tmp = file + "." + process.pid + ".tmp";
  fs.writeFileSync(tmp, JSON.stringify(obj));
  fs.renameSync(tmp, file);
}

const TOOL_LABELS = {
  Bash: "Running command", Edit: "Editing", Write: "Writing", MultiEdit: "Editing",
  NotebookEdit: "Editing", Read: "Reading", Grep: "Searching", Glob: "Searching",
  WebFetch: "Browsing web", WebSearch: "Searching web", Task: "Delegating",
  TodoWrite: "Planning",
};

let raw = "";
process.stdin.on("data", (d) => (raw += d));
process.stdin.on("end", () => {
  let p = {};
  try { p = JSON.parse(raw || "{}"); } catch {}

  // Optional debug log of every hook invocation (event, tool, message, payload keys).
  // Off by default; enable with CLAUDE_STATUSBAR_DEBUG=1 to inspect what fires.
  if (process.env.CLAUDE_STATUSBAR_DEBUG === "1") {
    try {
      fs.mkdirSync(dir, { recursive: true });
      fs.appendFileSync(path.join(dir, "hooks.log"),
        `${new Date().toISOString()} [${event}] tool=${p.tool_name || "-"} mode=${p.permission_mode || "-"} msg=${JSON.stringify(p.message || "").slice(0, 160)} keys=${Object.keys(p).join(",")}\n`);
    } catch {}
  }

  let prev = {};
  try { prev = JSON.parse(fs.readFileSync(statePath, "utf8")); } catch {}

  // Cursor uses conversation_id; fall back to session_id for compatibility.
  const sessionId = p.conversation_id || p.session_id || "";
  const cwd = p.cwd || (p.workspace_roots && p.workspace_roots[0]) || "";
  const project = cwd ? path.basename(cwd) : prev.project || "";
  const ts = Math.floor(Date.now() / 1000);
  let state = "idle", label = "", startedAt = prev.startedAt || 0;

  switch (event) {
    case "prompt":
      state = "thinking"; label = "Thinking…"; startedAt = ts; break;
    case "pre": {
      const t = p.tool_name || "";
      // Known tools get a friendly verb; everything else (incl. long mcp__server__method
      // names) collapses to a generic "Using tool".
      state = "tool"; label = TOOL_LABELS[t] || "Using tool";
      if (!startedAt) startedAt = ts;
      break;
    }
    case "post":
      state = "thinking"; label = "Thinking…";
      if (!startedAt) startedAt = ts;
      break;
    case "notify": {
      // Notification hooks fire when the agent needs permission or is waiting
      // for input. Inspect the message to pick the matching tray state.
      const msg = String(p.message || "");
      if (/permission|approve|allow/i.test(msg)) {
        state = "permission"; label = msg || "Awaiting permission";
      } else {
        state = "waiting"; label = msg || "Waiting";
      }
      if (!startedAt) startedAt = ts;
      break;
    }
    case "stop":
      state = "done"; label = "Done"; startedAt = 0; break;
    default:
      return;
  }

  const out = { state, label, tool: p.tool_name || "", project, cwd: cwd || prev.cwd || "", sessionId, transcript: p.transcript_path || prev.transcript || "", startedAt, ts };
  try {
    fs.mkdirSync(dir, { recursive: true });
    writeAtomic(statePath, out);
    // Per-session state so the tray can list every active agent, not just the
    // most recent one. Keyed by conversation id; cleaned up on sessionEnd.
    fs.mkdirSync(sessDir, { recursive: true });
    writeAtomic(path.join(sessDir, safeId(sessionId) + ".json"), out);
  } catch {}
});
