#!/bin/bash
# Builds Grunge Wall on this Mac and installs it for GarageBand (this user only).
set -euo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
CACHE="$HOME/Library/Caches/GrungeWallBuild"
PLUGIN="$HOME/Library/Audio/Plug-Ins/Components/Grunge Wall.component"

[ "$(uname)" = Darwin ] || { echo "This script is for macOS."; exit 1; }
if ! xcode-select -p >/dev/null 2>&1; then
    echo "Apple's free developer tools are needed first. A window will ask to install them."
    echo "When that finishes, run this same command again."
    xcode-select --install || true
    exit 1
fi

mkdir -p "$CACHE"
if command -v cmake >/dev/null 2>&1 && cmake -P "$HERE/check-cmake.cmake" >/dev/null 2>&1; then
    CMAKE=cmake
else
    echo "Getting CMake (kept in a private folder, not installed system-wide)..."
    /usr/bin/python3 -m venv "$CACHE/tools"
    "$CACHE/tools/bin/python" -m pip install --quiet --upgrade pip "cmake>=3.22,<5"
    CMAKE="$CACHE/tools/bin/cmake"
fi

echo "Downloading JUCE and building. This takes a few minutes..."
"$CMAKE" -S "$HERE" -B "$CACHE/build" -G "Unix Makefiles" -DCMAKE_BUILD_TYPE=Release
"$CMAKE" --build "$CACHE/build" --target GrungeWall_AU --parallel 4

[ -d "$PLUGIN" ] || { echo "The build finished but the plugin was not installed."; exit 1; }
codesign --force --deep --sign - "$PLUGIN"
killall -9 AudioComponentRegistrar >/dev/null 2>&1 || true   # makes macOS notice the new plugin
sleep 2

echo "Running Apple's plugin check..."
if auval -v aufx Grwl Noah > "$CACHE/auval.txt" 2>&1; then
    echo "Done. Grunge Wall passed. Quit and reopen GarageBand to use it."
else
    tail -25 "$CACHE/auval.txt"
    echo "Installed, but Apple's check failed. Full report: $CACHE/auval.txt"
    exit 1
fi
