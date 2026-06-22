#!/usr/bin/env bash
# install.sh — one-shot installer for Cursor Status Bar on Linux/KDE
#
# What it does:
#   1. Installs the Qt6 build toolchain (cmake, g++, Qt6 Widgets)
#   2. Builds the native C++/Qt6 tray binary with CMake
#   3. Runs hooks/install.js to:
#      - Copy scripts to ~/.cursor/statusbar/ and the binary to
#        ~/.local/share/cursor-status-bar/
#      - Merge hooks into ~/.cursor/hooks.json
#      - Create an autostart .desktop entry
#   4. Optionally launches the tray app immediately

set -euo pipefail

REPO_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"

echo "=== Cursor Status Bar — Linux/KDE installer ==="
echo

# ── 1. Qt6 build toolchain ───────────────────────────────────────────

have_qt6() {
  cmake --version &>/dev/null && command -v g++ &>/dev/null && \
    { test -d /usr/lib64/cmake/Qt6 || test -d /usr/lib/cmake/Qt6 || \
      test -d /usr/lib/x86_64-linux-gnu/cmake/Qt6; }
}

if ! have_qt6; then
  echo "Installing Qt6 build toolchain..."
  if command -v apt-get &>/dev/null; then
    sudo apt-get install -y cmake g++ qt6-base-dev
  elif command -v dnf &>/dev/null; then
    sudo dnf install -y cmake gcc-c++ qt6-qtbase-devel
  elif command -v pacman &>/dev/null; then
    sudo pacman -S --noconfirm cmake gcc qt6-base
  elif command -v zypper &>/dev/null; then
    sudo zypper install -y cmake gcc-c++ qt6-base-devel
  else
    echo "Could not detect package manager. Install cmake, g++ and Qt6 base devel manually." >&2
    exit 1
  fi
else
  echo "Qt6 build toolchain already available."
fi

# ── 2. Build the tray binary ─────────────────────────────────────────

echo
echo "Building the tray binary..."
cmake -S "$REPO_DIR" -B "$REPO_DIR/build" -DCMAKE_BUILD_TYPE=Release
cmake --build "$REPO_DIR/build" -j

# ── 3. Node.js hooks ─────────────────────────────────────────────────

if ! command -v node &>/dev/null; then
  echo "Error: Node.js is required but not found. Install it and re-run." >&2
  exit 1
fi

echo
echo "Installing hooks..."
node "$REPO_DIR/hooks/install.js"

# ── 4. Launch now ────────────────────────────────────────────────────

TRAY="$HOME/.local/share/cursor-status-bar/cursor-status-bar"

echo
read -r -p "Launch the tray app now? [Y/n] " answer
answer="${answer:-Y}"
if [[ "$answer" =~ ^[Yy] ]]; then
  "$TRAY" &
  disown
  echo "Tray app started."
fi

echo
echo "Done! Start a new Cursor session — the spark appears whenever the agent is running."
echo "To uninstall: node $REPO_DIR/hooks/uninstall.js"
