#!/usr/bin/env bash
set -euo pipefail

DRY_RUN=0
AUTO_YES=0
PURGE_DATA=0

for arg in "$@"; do
  case "$arg" in
    --dry-run|-n)
      DRY_RUN=1
      ;;
    --yes|-y)
      AUTO_YES=1
      ;;
    --purge-data)
      PURGE_DATA=1
      ;;
    --help|-h)
      cat <<'EOF'
Usage: uninstall_macos.sh [--dry-run] [--yes] [--purge-data]

Removes installed FormantForge & FormantForge FX bundles (VST3, AU, Standalone)
and legacy .localized installs from both system (/Library, /Applications) and
user (~/Library, ~/Applications) directories, forgets pkgutil receipts, and
restarts AudioComponentRegistrar.

Options:
  --dry-run, -n   List matching installed files and receipts without deleting anything
  --yes, -y       Skip interactive confirmation prompt
  --purge-data    Also remove user license & app data (~/Library/Altview Audio/FormantForge)
EOF
      exit 0
      ;;
    *)
      echo "Unknown option: $arg" >&2
      exit 1
      ;;
  esac
done

CANDIDATES=(
  "/Library/Audio/Plug-Ins/VST3/FormantForge.vst3"
  "/Library/Audio/Plug-Ins/VST3/FormantForge FX.vst3"
  "/Library/Audio/Plug-Ins/VST3/FormantForgeFX.vst3"
  "/Library/Audio/Plug-Ins/Components/FormantForge.component"
  "/Library/Audio/Plug-Ins/Components/FormantForge FX.component"
  "/Library/Audio/Plug-Ins/Components/FormantForgeFX.component"
  "/Applications/FormantForge.app"
  "/Applications/FormantForge FX.app"
  "$HOME/Library/Audio/Plug-Ins/VST3/FormantForge.vst3"
  "$HOME/Library/Audio/Plug-Ins/VST3/FormantForge FX.vst3"
  "$HOME/Library/Audio/Plug-Ins/VST3/FormantForgeFX.vst3"
  "$HOME/Library/Audio/Plug-Ins/Components/FormantForge.component"
  "$HOME/Library/Audio/Plug-Ins/Components/FormantForge FX.component"
  "$HOME/Library/Audio/Plug-Ins/Components/FormantForgeFX.component"
  "$HOME/Applications/FormantForge.app"
  "$HOME/Library/Caches/com.altviewaudio.formantforge"
  "$HOME/Library/Caches/com.altviewaudio.formantforge.fx"
)

shopt -s nullglob
LEGACY_LOCALIZED=(
  /Applications/FormantForge.localized
  /Applications/FormantForge-*.localized
)
shopt -u nullglob
if [[ ${#LEGACY_LOCALIZED[@]} -gt 0 ]]; then
  CANDIDATES+=("${LEGACY_LOCALIZED[@]}")
fi

USER_LICENSE_DIR="$HOME/Library/Altview Audio/FormantForge"
USER_SUPPORT_DIR="$HOME/Library/Application Support/Altview Audio/FormantForge"
if [[ "$PURGE_DATA" == "1" ]]; then
  CANDIDATES+=("$USER_LICENSE_DIR" "$USER_SUPPORT_DIR")
fi

# Clean up the pkg-installed uninstaller directory last so self-removal works cleanly.
CANDIDATES+=("/Library/Application Support/Altview Audio/FormantForge")

RECEIPT_IDS=(
  "com.altviewaudio.formantforge.vst3"
  "com.altviewaudio.formantforge.au"
  "com.altviewaudio.formantforge.app"
  "com.altviewaudio.formantforge.fx.vst3"
  "com.altviewaudio.formantforge.fx.au"
  "com.altviewaudio.formantforge.uninstaller"
  "com.formantlab.formantforge.vst3"
  "com.formantlab.formantforge.au"
  "com.formantlab.formantforge.app"
  "com.formantlab.formantforge.fx.vst3"
  "com.formantlab.formantforge.fx.au"
)

FOUND_SYSTEM=()
FOUND_USER=()
FOUND_RECEIPTS=()

for path in "${CANDIDATES[@]}"; do
  if [[ -e "$path" ]]; then
    if [[ "$path" == "$HOME/"* ]]; then
      FOUND_USER+=("$path")
    else
      FOUND_SYSTEM+=("$path")
    fi
  fi
done

for rid in "${RECEIPT_IDS[@]}"; do
  if pkgutil --pkg-info "$rid" >/dev/null 2>&1; then
    FOUND_RECEIPTS+=("$rid")
  fi
done

echo "=== FormantForge macOS Uninstaller ==="
if [[ ${#FOUND_SYSTEM[@]} -eq 0 && ${#FOUND_USER[@]} -eq 0 && ${#FOUND_RECEIPTS[@]} -eq 0 ]]; then
  echo "No installed FormantForge plugins, apps, or package receipts were found."
  exit 0
fi

if [[ ${#FOUND_SYSTEM[@]} -gt 0 ]]; then
  echo "System-wide bundles (requires administrator password):"
  for p in "${FOUND_SYSTEM[@]}"; do
    echo "  - $p"
  done
fi

if [[ ${#FOUND_USER[@]} -gt 0 ]]; then
  echo "User-level bundles / caches:"
  for p in "${FOUND_USER[@]}"; do
    echo "  - $p"
  done
fi

if [[ ${#FOUND_RECEIPTS[@]} -gt 0 ]]; then
  echo "Installer receipts (pkgutil):"
  for r in "${FOUND_RECEIPTS[@]}"; do
    echo "  - $r"
  done
fi

if [[ "$DRY_RUN" == "1" ]]; then
  echo ""
  echo "[DRY-RUN] No files or receipts were modified."
  exit 0
fi

if [[ "$AUTO_YES" != "1" ]]; then
  echo ""
  read -r -p "Remove all listed FormantForge files? [y/N] " REPLY
  case "$REPLY" in
    y|Y|yes|YES) ;;
    *)
      echo "Cancelled. Nothing was removed."
      exit 0
      ;;
  esac
fi

for p in "${FOUND_USER[@]}"; do
  echo "Removing $p"
  rm -rf "$p"
done

if [[ ${#FOUND_SYSTEM[@]} -gt 0 || ${#FOUND_RECEIPTS[@]} -gt 0 ]]; then
  for p in "${FOUND_SYSTEM[@]}"; do
    echo "Removing $p (sudo)"
    sudo rm -rf "$p"
  done
  for r in "${FOUND_RECEIPTS[@]}"; do
    echo "Forgetting receipt $r (sudo)"
    sudo pkgutil --forget "$r" || true
  done
fi

echo "Refreshing macOS Audio Unit cache (AudioComponentRegistrar)..."
killall -9 AudioComponentRegistrar 2>/dev/null || true

if [[ "$PURGE_DATA" != "1" ]] && [[ -d "$USER_LICENSE_DIR" || -d "$USER_SUPPORT_DIR" ]]; then
  echo "Note: License & user data preserved under $HOME/Library/{Altview Audio,Application Support/Altview Audio}/FormantForge (pass --purge-data to remove)."
fi

echo "Done. FormantForge has been uninstalled."
