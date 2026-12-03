#!/usr/bin/env bash
# Point every Buy button at the Stripe Payment Link, and tell the license Worker
# which product and download to use. Run once after creating them in Stripe.
#
#   ./tools/release/set_store.sh <payment_link_url> <stripe_product_id> [download_url]
#
# Writes tools/release/store.env (read by build_macos_installer.sh and build_pages.sh),
# the Buy links in site/index.html (anchors marked data-buy), and the Worker vars in
# site-worker/wrangler.jsonc. All three values are public: safe to commit.
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
URL="${1:-}"
PRODUCT="${2:-}"
DOWNLOAD="${3:-}"

if [[ ! "$URL" =~ ^https://(buy\.stripe\.com|checkout\.stripe\.com)/[A-Za-z0-9_/-]+$ ]]; then
  echo "usage: $0 https://buy.stripe.com/<link> prod_<id> [https://.../FormantForge.pkg]" >&2
  exit 1
fi
if [[ ! "$PRODUCT" =~ ^prod_[A-Za-z0-9]+$ ]]; then
  echo "product id must look like prod_XXXX (Stripe > Product catalogue > the product)" >&2
  exit 1
fi
if [[ -n "$DOWNLOAD" && ! "$DOWNLOAD" =~ ^https:// ]]; then
  echo "download url must start with https://" >&2
  exit 1
fi

cat > "$ROOT_DIR/tools/release/store.env" <<EOF
# Written by set_store.sh. Public values: safe to commit.
FORMANT_CHECKOUT_URL="$URL"
EOF

perl -pi -e 's#(<a [^>]*data-buy href=")[^"]*(")#${1}'"$URL"'${2}#g' "$ROOT_DIR/site/index.html"
perl -pi -e 's#("STRIPE_PRODUCT_ID": ")[^"]*#${1}'"$PRODUCT"'#; s#("DOWNLOAD_URL": ")[^"]*#${1}'"$DOWNLOAD"'#' \
  "$ROOT_DIR/site-worker/wrangler.jsonc"

echo "Buy link   : $URL"
echo "Product    : $PRODUCT"
echo "Download   : ${DOWNLOAD:-(not set yet: the thanks page hides the download button)}"
echo "Next       : ./tools/release/build_pages.sh --deploy"
