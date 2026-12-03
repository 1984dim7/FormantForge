#!/usr/bin/env bash
# Point every sales link at the real Lemon Squeezy store in one step.
#
#   ./tools/release/set_store.sh <checkout_url> [store_id]
#
# Writes tools/release/store.env (read by build_macos_installer.sh and
# build_pages.sh) and rewrites the buy links in site/index.html.
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
URL="${1:-}"
STORE_ID="${2:-}"

if [[ ! "$URL" =~ ^https://[A-Za-z0-9.-]+\.lemonsqueezy\.com(/.*)?$ ]]; then
  echo "usage: $0 https://<store>.lemonsqueezy.com/buy/<id> [numeric_store_id]" >&2
  exit 1
fi
if [[ -n "$STORE_ID" && ! "$STORE_ID" =~ ^[0-9]+$ ]]; then
  echo "store_id must be numeric (Lemon Squeezy > Settings > Stores)" >&2
  exit 1
fi

cat > "$ROOT_DIR/tools/release/store.env" <<EOF
# Written by set_store.sh. Public values: safe to commit.
FORMANT_CHECKOUT_URL="$URL"
FORMANT_LEMON_STORE_ID="$STORE_ID"
EOF

# Replace any lemonsqueezy.com link in the landing page with the new URL.
perl -pi -e 's#https://[A-Za-z0-9.-]+\.lemonsqueezy\.com[^"]*#'"$URL"'#g' "$ROOT_DIR/site/index.html"

echo "Checkout URL : $URL"
echo "Store ID     : ${STORE_ID:-(not set: activation accepts keys from any store)}"
echo "Updated      : tools/release/store.env, site/index.html"
echo "Next         : ./tools/release/build_pages.sh   and   ./tools/release/build_macos_installer.sh"
