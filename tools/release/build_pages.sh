#!/usr/bin/env bash
# Build the public site: landing page at / and the free browser trial at /demo/.
# Output: build/pages-deploy/  (live at https://formantforge.ormant-orge.workers.dev).
#
#   ./tools/release/build_pages.sh            # build only
#   ./tools/release/build_pages.sh --deploy   # build, then publish as a Cloudflare Workers static site (needs `npx wrangler login` once)
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
cd "$ROOT_DIR"

# shellcheck source=/dev/null
[[ -f tools/release/store.env ]] && source tools/release/store.env
CHECKOUT_URL="${FORMANT_CHECKOUT_URL:-https://altviewaudio.lemonsqueezy.com}"
PROJECT="${CF_PAGES_PROJECT:-formantforge}"

VITE_EDITION=trial VITE_CHECKOUT_URL="$CHECKOUT_URL" \
  npm --prefix packages/web-ui run build

OUT="build/pages-deploy"
rm -rf "$OUT"
mkdir -p "$OUT/demo"
cp -R site/. "$OUT/"
cp -R packages/web-ui/dist/. "$OUT/demo/"
# Same cross-origin isolation headers the Vite dev server sends (Cloudflare Pages / Netlify format).
printf '/*\n  Cross-Origin-Opener-Policy: same-origin\n  Cross-Origin-Embedder-Policy: require-corp\n' > "$OUT/_headers"

echo "Built $OUT  (checkout: $CHECKOUT_URL)"

if [[ "${1:-}" == "--deploy" ]]; then
  # Cloudflare Pages now hands new projects to Workers; deploy the folder as Workers static assets.
  npx --yes wrangler deploy --assets "$OUT" --name "$PROJECT" --compatibility-date 2026-12-01
fi
