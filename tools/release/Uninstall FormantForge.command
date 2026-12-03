#!/usr/bin/env bash
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"

echo "============================================================"
echo " FormantForge / FormantForge FX — macOS Uninstaller"
echo " FormantForge アンインストーラ (VST3 / AU / Standalone)"
echo "============================================================"
echo ""

"$SCRIPT_DIR/uninstall_macos.sh" "$@"

echo ""
read -r -p "Press Enter to close / Enter キーで終了します..." _
