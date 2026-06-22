#!/usr/bin/env bash
# install.sh — one-shot installer for Cursor Status Bar on Linux/KDE
#
# What it does:
#   1. Installs PyQt5 (system package preferred, pip fallback)
#   2. Runs hooks/install.js to:
#      - Copy scripts to ~/.cursor/statusbar/ and ~/.local/share/cursor-status-bar/
#      - Merge hooks into ~/.cursor/hooks.json
#      - Create an autostart .desktop entry
#   3. Optionally launches the tray app immediately

set -euo pipefail

REPO_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"

echo "=== Cursor Status Bar — Linux/KDE installer ==="
echo

# ── 1. Python / PyQt5 ────────────────────────────────────────────────

check_pyqt5() {
  python3 -c "from PyQt5.QtWidgets import QApplication" 2>/dev/null
}

if ! check_pyqt5; then
  echo "Installing PyQt5..."
  if command -v apt-get &>/dev/null; then
    sudo apt-get install -y python3-pyqt5
  elif command -v dnf &>/dev/null; then
    sudo dnf install -y python3-qt5
  elif command -v pacman &>/dev/null; then
    sudo pacman -S --noconfirm python-pyqt5
  elif command -v zypper &>/dev/null; then
    sudo zypper install -y python3-qt5
  else
    echo "Could not detect package manager. Installing via pip..."
    pip3 install --user PyQt5
  fi
else
  echo "PyQt5 already available."
fi

# ── 2. Node.js hooks ─────────────────────────────────────────────────

if ! command -v node &>/dev/null; then
  echo "Error: Node.js is required but not found. Install it and re-run." >&2
  exit 1
fi

echo
echo "Installing hooks..."
node "$REPO_DIR/hooks/install.js"

# ── 3. Launch now ────────────────────────────────────────────────────

TRAY="$HOME/.local/share/cursor-status-bar/tray.py"

echo
read -r -p "Launch the tray app now? [Y/n] " answer
answer="${answer:-Y}"
if [[ "$answer" =~ ^[Yy] ]]; then
  python3 "$TRAY" &
  disown
  echo "Tray app started."
fi

echo
echo "Done! Start a new Cursor session — the spark appears whenever the agent is running."
echo "To uninstall: node $REPO_DIR/hooks/uninstall.js"
