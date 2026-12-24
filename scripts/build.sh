#!/bin/bash
# Builds FlowLive, runs all tests and opens the app. Usage: scripts/build.sh
set -euo pipefail
cd "$(dirname "$0")/.."

command -v cmake >/dev/null || { echo "CMake is missing. Install it with: brew install cmake"; exit 1; }
xcrun --find clang++ >/dev/null 2>&1 || { echo "Xcode tools are missing. Install them with: xcode-select --install"; exit 1; }

cmake -S . -B build -DCMAKE_BUILD_TYPE=RelWithDebInfo
cmake --build build --parallel
ctest --test-dir build --output-on-failure

app=build/FlowLive_artefacts/RelWithDebInfo/FlowLive.app

# macOS remembers icons per app; without this it can keep showing an outdated one.
touch "$app"
/System/Library/Frameworks/CoreServices.framework/Frameworks/LaunchServices.framework/Support/lsregister -f "$app" || true

open "$app"
