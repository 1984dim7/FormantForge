#!/usr/bin/env bash
# iOS Standalone + AUv3 build gate.
#
#   ./tools/agent-harness/verify_plugin_ios.sh            # unsigned iOS Simulator build (default, CI)
#   ./tools/agent-harness/verify_plugin_ios.sh --device   # unsigned arm64 device build (compile check only)
#
# Signed device / TestFlight builds need a Team ID:
#   cmake --preset plugin-ios -DFORMANT_IOS_DEVELOPMENT_TEAM=XXXXXXXXXX
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
cd "$ROOT_DIR"

PRESET="plugin-ios-sim"
SDK="iphonesimulator"
DEST="generic/platform=iOS Simulator"
CONFIG="Debug"
if [[ "${1:-}" == "--device" ]]; then
  PRESET="plugin-ios"
  SDK="iphoneos"
  DEST="generic/platform=iOS"
  CONFIG="Release"
fi
BUILD_DIR="build/$PRESET"

if ! command -v xcodebuild >/dev/null 2>&1; then
  echo "[FAIL] xcodebuild not found. Install Xcode and run 'sudo xcode-select -s /Applications/Xcode.app'." >&2
  exit 1
fi

echo "=== [1/4] Web UI bundle (embedded into the app) ==="
if [[ ! -f packages/web-ui/dist/index.html ]]; then
  npm --prefix packages/web-ui run build
else
  echo "Using existing packages/web-ui/dist (run 'npm --prefix packages/web-ui run build' to refresh)."
fi

echo "=== [2/4] Configure $PRESET (Xcode generator) ==="
EXTRA_ARGS=()
# Reuse locally cached dependency sources when present (avoids re-cloning JUCE/Eigen/Spectra).
for dep in juce eigen spectra; do
  if [[ -d ".deps_cache/${dep}-src" ]]; then
    upper="$(echo "$dep" | tr '[:lower:]' '[:upper:]')"
    EXTRA_ARGS+=("-DFETCHCONTENT_SOURCE_DIR_${upper}=$ROOT_DIR/.deps_cache/${dep}-src")
  fi
done
cmake --preset "$PRESET" ${EXTRA_ARGS[@]+"${EXTRA_ARGS[@]}"}

echo "=== [3/4] xcodebuild Standalone + AUv3 ($SDK, $CONFIG) ==="
xcodebuild \
  -project "$BUILD_DIR/FormantForge.xcodeproj" \
  -scheme FormantForgePlugin_All \
  -configuration "$CONFIG" \
  -sdk "$SDK" \
  -destination "$DEST" \
  CODE_SIGNING_ALLOWED=NO \
  -quiet \
  build

echo "=== [4/4] Inspect bundles ==="
ART_DIR="$BUILD_DIR/packages/plugin-juce/FormantForgePlugin_artefacts/$CONFIG"
APP_PATH="$ART_DIR/Standalone/FormantForge.app"
APPEX_PATH="$APP_PATH/PlugIns/FormantForge.appex"

for bundle in "$APP_PATH" "$APPEX_PATH"; do
  if [[ ! -d "$bundle" ]]; then
    echo "[FAIL] Missing expected bundle: $bundle" >&2
    exit 1
  fi
  echo "Bundle: $bundle"
  lipo -info "$bundle/FormantForge"
done

# The AUv3 extension must advertise the same component as the desktop AU (aumu / FmFg / Alvw)
# so hosts (AUM, Logic Pro for iPad, GarageBand) find it and presets stay compatible.
PLIST="$APPEX_PATH/Info.plist"
EP="$(/usr/libexec/PlistBuddy -c 'Print :NSExtension:NSExtensionPointIdentifier' "$PLIST")"
TYPE="$(/usr/libexec/PlistBuddy -c 'Print :NSExtension:NSExtensionAttributes:AudioComponents:0:type' "$PLIST")"
SUB="$(/usr/libexec/PlistBuddy -c 'Print :NSExtension:NSExtensionAttributes:AudioComponents:0:subtype' "$PLIST")"
MFR="$(/usr/libexec/PlistBuddy -c 'Print :NSExtension:NSExtensionAttributes:AudioComponents:0:manufacturer' "$PLIST")"
echo "AUv3: $EP  type=$TYPE subtype=$SUB manufacturer=$MFR"
if [[ "$EP" != "com.apple.AudioUnit-UI" || "$TYPE" != "aumu" || "$SUB" != "FmFg" || "$MFR" != "Alvw" ]]; then
  echo "[FAIL] Unexpected AUv3 component description in $PLIST" >&2
  exit 1
fi

BG_MODES="$(/usr/libexec/PlistBuddy -c 'Print :UIBackgroundModes' "$APP_PATH/Info.plist" 2>/dev/null || true)"
if ! grep -q audio <<<"$BG_MODES"; then
  echo "[FAIL] Standalone app is missing UIBackgroundModes=audio" >&2
  exit 1
fi

echo "=== iOS PLUGIN VERIFICATION COMPLETE ==="
echo "Simulator run: xcrun simctl install booted \"$APP_PATH\" && xcrun simctl launch booted com.altviewaudio.formantforge"
