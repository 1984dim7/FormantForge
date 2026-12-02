#!/usr/bin/env bash
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
cd "$ROOT_DIR"

INSTALL_LOCAL=0
if [[ "${1:-}" == "--install-local" ]]; then
  INSTALL_LOCAL=1
fi

echo "=== [1/4] Build JUCE 8 macOS Plugin Targets ==="
cmake --preset plugin-macos
cmake --build build/plugin-macos --config Release -j

ART_DIR="build/plugin-macos/packages/plugin-juce/FormantForgePlugin_artefacts/Release"
VST3_PATH="$ART_DIR/VST3/FormantForge.vst3"
AU_PATH="$ART_DIR/AU/FormantForge.component"
APP_PATH="$ART_DIR/Standalone/FormantForge.app"

FX_ART_DIR="build/plugin-macos/packages/plugin-juce/FormantForgeFX_artefacts/Release"
FX_VST3_PATH="$FX_ART_DIR/VST3/FormantForge FX.vst3"
FX_AU_PATH="$FX_ART_DIR/AU/FormantForge FX.component"

echo "=== [2/4] Inspect Bundle Structure, Lipo & Code Signatures ==="
for bundle in "$VST3_PATH" "$AU_PATH" "$APP_PATH" "$FX_VST3_PATH" "$FX_AU_PATH"; do
  if [[ ! -d "$bundle" ]]; then
    echo "[FAIL] Missing expected bundle: $bundle" >&2
    exit 1
  fi
  BIN_NAME="$(basename "${bundle%.*}")"
  BIN_PATH="$bundle/Contents/MacOS/$BIN_NAME"
  echo "Bundle: $bundle"
  lipo -info "$BIN_PATH"
  codesign -dv --verbose=2 "$bundle" 2>&1 | grep -E "Identifier=|Format=|Signature=" || true
done

echo "=== [3/4] Audio Unit Validation (auval) ==="
if [[ "$INSTALL_LOCAL" == "1" ]]; then
  mkdir -p "$HOME/Library/Audio/Plug-Ins/Components"
  rm -rf "$HOME/Library/Audio/Plug-Ins/Components/FormantForge.component"
  rm -rf "$HOME/Library/Audio/Plug-Ins/Components/FormantForge FX.component"
  cp -R "$AU_PATH" "$HOME/Library/Audio/Plug-Ins/Components/FormantForge.component"
  cp -R "$FX_AU_PATH" "$HOME/Library/Audio/Plug-Ins/Components/FormantForge FX.component"
  killall -9 AudioComponentRegistrar 2>/dev/null || true
fi

if [[ -d "$HOME/Library/Audio/Plug-Ins/Components/FormantForge.component" ]]; then
  auval -v aumu FmFg Alvw
else
  echo "[INFO] FormantForge.component not installed in ~/Library/Audio/Plug-Ins/Components/."
  echo "       Run with --install-local to register and execute 'auval -v aumu FmFg Alvw'."
fi

if [[ -d "$HOME/Library/Audio/Plug-Ins/Components/FormantForge FX.component" ]]; then
  auval -v aumf FmFx Alvw
else
  echo "[INFO] FormantForge FX.component not installed in ~/Library/Audio/Plug-Ins/Components/."
  echo "       Run with --install-local to register and execute 'auval -v aumf FmFx Alvw'."
fi

echo "=== [4/4] VST3 Validation (pluginval) ==="
if command -v pluginval >/dev/null 2>&1; then
  pluginval --strictness-level 5 --validate-in-process --validate "$VST3_PATH"
else
  echo "[INFO] 'pluginval' not found in PATH; skipping automated VST3 stress validation."
fi

echo "=== PLUGIN VERIFICATION COMPLETE ==="
