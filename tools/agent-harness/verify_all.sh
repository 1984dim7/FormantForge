#!/usr/bin/env bash
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
cd "$ROOT_DIR"

echo "=== [1/6] Static RT-Safety Gate ==="
python3 tools/agent-harness/check_rt_safety.py

echo "=== [2/6] Configure & Build Core C++20 Engine ==="
cmake --preset core-release
cmake --build build/core-release -j

echo "=== [3/6] Run Physics & RT Zero-Allocation Tests ==="
ctest --test-dir build/core-release --output-on-failure

echo "=== [4/6] Run Headless Acoustic JSON Analyzer ==="
./build/core-release/packages/core-cpp/formant_analyzer --all-presets --out-dir build/renders

echo "=== [5/6] Build Emscripten WASM Modules ==="
emcmake cmake --preset wasm-release
cmake --build build/wasm-release -j

echo "=== [6/6] Typecheck & Build Shared Web UI ==="
npm --prefix packages/web-ui run build

echo "=== ALL HARNESS CHECKS PASSED ==="
