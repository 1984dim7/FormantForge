#!/usr/bin/env bash
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
cd "$ROOT_DIR"

FAST_LOCAL=0
DEV_UNLOCKED=0
for arg in "$@"; do
  case "$arg" in
    --fast-local) FAST_LOCAL=1 ;;
    --dev-unlocked) DEV_UNLOCKED=1 ;;
  esac
done

VERSION="$(sed -nE 's/^project\(FormantForge VERSION ([0-9.]+).*/\1/p' "$ROOT_DIR/CMakeLists.txt")"
VERSION="${VERSION:-2.1.0}"
REQUIRE_LIC="${FORMANT_REQUIRE_LICENSE:-ON}"
if [[ "$DEV_UNLOCKED" == "1" ]]; then
  REQUIRE_LIC="OFF"
fi
# Buy-button URL from set_store.sh; an explicit FORMANT_CHECKOUT_URL still wins.
if [[ -z "${FORMANT_CHECKOUT_URL:-}" && -f "$ROOT_DIR/tools/release/store.env" ]]; then
  # shellcheck source=/dev/null
  source "$ROOT_DIR/tools/release/store.env"
fi
CHECKOUT_URL="${FORMANT_CHECKOUT_URL:-https://formantforge.ormant-orge.workers.dev/#pricing}"

OUT_DIR="$ROOT_DIR/dist-installer"
STAGE_DIR="$(mktemp -d "${TMPDIR:-/tmp}/formantforge-pkg.XXXXXX")"
trap 'rm -rf "$STAGE_DIR"' EXIT
mkdir -p "$OUT_DIR" "$STAGE_DIR/vst3" "$STAGE_DIR/au" "$STAGE_DIR/app" "$STAGE_DIR/fx_vst3" "$STAGE_DIR/fx_au" "$STAGE_DIR/uninstaller"

echo "=== [1/4] Build Web UI & Plugin Binaries (v$VERSION, License=$REQUIRE_LIC) ==="
npm --prefix packages/web-ui run build

CMAKE_EXTRA=(
  "-DFORMANT_REQUIRE_LICENSE=$REQUIRE_LIC"
  "-DFORMANT_CHECKOUT_URL=$CHECKOUT_URL"
)
if [[ "$FAST_LOCAL" == "1" ]]; then
  cmake --preset plugin-macos "${CMAKE_EXTRA[@]}"
else
  cmake --preset plugin-macos -DCMAKE_OSX_ARCHITECTURES="arm64;x86_64" "${CMAKE_EXTRA[@]}"
fi
cmake --build build/plugin-macos --config Release -j

ART_DIR="build/plugin-macos/packages/plugin-juce/FormantForgePlugin_artefacts/Release"
VST3_SRC="$ART_DIR/VST3/FormantForge.vst3"
AU_SRC="$ART_DIR/AU/FormantForge.component"
APP_SRC="$ART_DIR/Standalone/FormantForge.app"

FX_ART_DIR="build/plugin-macos/packages/plugin-juce/FormantForgeFX_artefacts/Release"
FX_VST3_SRC="$FX_ART_DIR/VST3/FormantForge FX.vst3"
FX_AU_SRC="$FX_ART_DIR/AU/FormantForge FX.component"

cp -R "$VST3_SRC" "$STAGE_DIR/vst3/"
cp -R "$AU_SRC" "$STAGE_DIR/au/"
cp -R "$APP_SRC" "$STAGE_DIR/app/"
cp -R "$FX_VST3_SRC" "$STAGE_DIR/fx_vst3/"
cp -R "$FX_AU_SRC" "$STAGE_DIR/fx_au/"
xattr -cr "$STAGE_DIR/vst3" "$STAGE_DIR/au" "$STAGE_DIR/app" "$STAGE_DIR/fx_vst3" "$STAGE_DIR/fx_au"

if [[ -n "${DEVELOPER_ID_APP:-}" ]]; then
  echo "=== Signing bundles with $DEVELOPER_ID_APP ==="
  codesign --force --deep --options runtime --timestamp --sign "$DEVELOPER_ID_APP" "$STAGE_DIR/vst3/FormantForge.vst3"
  codesign --force --deep --options runtime --timestamp --sign "$DEVELOPER_ID_APP" "$STAGE_DIR/au/FormantForge.component"
  codesign --force --deep --options runtime --timestamp --sign "$DEVELOPER_ID_APP" "$STAGE_DIR/app/FormantForge.app"
  codesign --force --deep --options runtime --timestamp --sign "$DEVELOPER_ID_APP" "$STAGE_DIR/fx_vst3/FormantForge FX.vst3"
  codesign --force --deep --options runtime --timestamp --sign "$DEVELOPER_ID_APP" "$STAGE_DIR/fx_au/FormantForge FX.component"
  codesign --verify --deep --strict "$STAGE_DIR/vst3/FormantForge.vst3"
  codesign --verify --deep --strict "$STAGE_DIR/au/FormantForge.component"
  codesign --verify --deep --strict "$STAGE_DIR/app/FormantForge.app"
  codesign --verify --deep --strict "$STAGE_DIR/fx_vst3/FormantForge FX.vst3"
  codesign --verify --deep --strict "$STAGE_DIR/fx_au/FormantForge FX.component"
fi

echo "=== [2/4] Build Component Packages ==="
build_component_pkg() {
  local root_dir="$1"
  local id="$2"
  local install_loc="$3"
  local out_pkg="$4"
  local plist="$STAGE_DIR/${id}.plist"
  pkgbuild --analyze --root "$root_dir" "$plist"
  /usr/libexec/PlistBuddy -c "Set :0:BundleIsRelocatable false" "$plist" 2>/dev/null || true
  COPYFILE_DISABLE=1 pkgbuild --root "$root_dir" --component-plist "$plist" --identifier "$id" --version "$VERSION" \
    --install-location "$install_loc" "$out_pkg"
}

build_component_pkg "$STAGE_DIR/vst3" "com.altviewaudio.formantforge.vst3" "/Library/Audio/Plug-Ins/VST3" "$STAGE_DIR/FormantForge-VST3.pkg"
build_component_pkg "$STAGE_DIR/au" "com.altviewaudio.formantforge.au" "/Library/Audio/Plug-Ins/Components" "$STAGE_DIR/FormantForge-AU.pkg"
build_component_pkg "$STAGE_DIR/fx_vst3" "com.altviewaudio.formantforge.fx.vst3" "/Library/Audio/Plug-Ins/VST3" "$STAGE_DIR/FormantForgeFX-VST3.pkg"
build_component_pkg "$STAGE_DIR/fx_au" "com.altviewaudio.formantforge.fx.au" "/Library/Audio/Plug-Ins/Components" "$STAGE_DIR/FormantForgeFX-AU.pkg"
build_component_pkg "$STAGE_DIR/app" "com.altviewaudio.formantforge.app" "/Applications" "$STAGE_DIR/FormantForge-App.pkg"

cp "$ROOT_DIR/tools/release/uninstall_macos.sh" "$STAGE_DIR/uninstaller/"
cp "$ROOT_DIR/tools/release/Uninstall FormantForge.command" "$STAGE_DIR/uninstaller/"
chmod +x "$STAGE_DIR/uninstaller/uninstall_macos.sh" "$STAGE_DIR/uninstaller/Uninstall FormantForge.command"
COPYFILE_DISABLE=1 pkgbuild --root "$STAGE_DIR/uninstaller" \
  --identifier "com.altviewaudio.formantforge.uninstaller" --version "$VERSION" \
  --install-location "/Library/Application Support/Altview Audio/FormantForge" \
  "$STAGE_DIR/FormantForge-Uninstaller.pkg"

echo "=== [3/4] Build Product Installer (.pkg) ==="
DIST_XML="$STAGE_DIR/distribution.xml"
cat > "$DIST_XML" <<EOF
<?xml version="1.0" encoding="utf-8"?>
<installer-gui-script minSpecVersion="1">
  <title>FormantForge $VERSION — Altview Audio</title>
  <options customize="always" require-scripts="false"/>
  <choices-outline>
    <line choice="vst3"/>
    <line choice="au"/>
    <line choice="fx_vst3"/>
    <line choice="fx_au"/>
    <line choice="app"/>
    <line choice="uninstaller"/>
  </choices-outline>
  <choice id="vst3" title="FormantForge Instrument VST3 Plugin"><pkg-ref id="com.altviewaudio.formantforge.vst3"/></choice>
  <choice id="au" title="FormantForge Instrument Audio Unit (AUv2)"><pkg-ref id="com.altviewaudio.formantforge.au"/></choice>
  <choice id="fx_vst3" title="FormantForge FX Resonator VST3 Effect"><pkg-ref id="com.altviewaudio.formantforge.fx.vst3"/></choice>
  <choice id="fx_au" title="FormantForge FX Resonator Audio Unit (AU)"><pkg-ref id="com.altviewaudio.formantforge.fx.au"/></choice>
  <choice id="app" title="FormantForge Standalone Studio"><pkg-ref id="com.altviewaudio.formantforge.app"/></choice>
  <choice id="uninstaller" title="FormantForge Uninstaller" description="Installs the uninstaller into /Library/Application Support/Altview Audio/FormantForge"><pkg-ref id="com.altviewaudio.formantforge.uninstaller"/></choice>
  <pkg-ref id="com.altviewaudio.formantforge.vst3" version="$VERSION">FormantForge-VST3.pkg</pkg-ref>
  <pkg-ref id="com.altviewaudio.formantforge.au" version="$VERSION">FormantForge-AU.pkg</pkg-ref>
  <pkg-ref id="com.altviewaudio.formantforge.fx.vst3" version="$VERSION">FormantForgeFX-VST3.pkg</pkg-ref>
  <pkg-ref id="com.altviewaudio.formantforge.fx.au" version="$VERSION">FormantForgeFX-AU.pkg</pkg-ref>
  <pkg-ref id="com.altviewaudio.formantforge.app" version="$VERSION">FormantForge-App.pkg</pkg-ref>
  <pkg-ref id="com.altviewaudio.formantforge.uninstaller" version="$VERSION">FormantForge-Uninstaller.pkg</pkg-ref>
</installer-gui-script>
EOF

OUT_PKG="$OUT_DIR/FormantForge-$VERSION-macOS.pkg"
if [[ -n "${DEVELOPER_ID_INSTALLER:-}" ]]; then
  COPYFILE_DISABLE=1 productbuild --distribution "$DIST_XML" --package-path "$STAGE_DIR" --sign "$DEVELOPER_ID_INSTALLER" "$OUT_PKG"
else
  COPYFILE_DISABLE=1 productbuild --distribution "$DIST_XML" --package-path "$STAGE_DIR" "$OUT_PKG"
fi

cp "$ROOT_DIR/tools/release/uninstall_macos.sh" "$OUT_DIR/uninstall_macos.sh"
cp "$ROOT_DIR/tools/release/Uninstall FormantForge.command" "$OUT_DIR/Uninstall FormantForge.command"
chmod +x "$OUT_DIR/uninstall_macos.sh" "$OUT_DIR/Uninstall FormantForge.command"

if [[ -n "${NOTARY_PROFILE:-}" ]]; then
  echo "=== [4/5] Notarize & Staple Installer ==="
  xcrun notarytool submit "$OUT_PKG" --keychain-profile "$NOTARY_PROFILE" --wait
  xcrun stapler staple "$OUT_PKG"
  xcrun stapler validate "$OUT_PKG"
fi

echo "=== Installer Built & Verified ==="
pkgutil --check-signature "$OUT_PKG" || true
ls -lh "$OUT_PKG"
