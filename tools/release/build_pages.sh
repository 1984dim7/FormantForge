#!/usr/bin/env bash
# Build the public site: landing page at / and the free browser trial at /demo/.
# Output: build/pages-deploy/, published two ways from the same files:
#   - https://dim7.jp/FormantForge/  official site (GitHub Pages, .github/workflows/pages.yml runs this script)
#   - https://formantforge.ormant-orge.workers.dev  license Worker: /thanks, /api/license and the policy pages
#     Stripe reviewed; its / and /demo/ redirect to dim7.jp (site-worker/src/index.js)
#
#   ./tools/release/build_pages.sh            # build only
#   ./tools/release/build_pages.sh --deploy   # build, then publish as a Cloudflare Workers static site (needs `npx wrangler login` once)
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
cd "$ROOT_DIR"

# shellcheck source=/dev/null
[[ -f tools/release/store.env ]] && source tools/release/store.env
CHECKOUT_URL="${FORMANT_CHECKOUT_URL:-https://dim7.jp/FormantForge/#pricing}"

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
  # Static site + /api/license, see site-worker/wrangler.jsonc.
  npx --yes wrangler deploy --config site-worker/wrangler.jsonc
fi
