# FormantForge Commercial Launch & Distribution Playbook

Target pricing:
- **macOS (Instrument + FX / VST3, AUv2, Standalone)**: **$29** (decided 2026-12-06; earlier $79 with a $49 promo code) (one-time via Stripe Managed Payments, Stripe is Merchant of Record)
- **iOS / iPadOS (Standalone + AUv3)**: **$14.99 – $19.99** (App Store, **zero external license/payment UI**)
- **Web Browser WASM Demo (`?edition=trial`)**: **Free** (4 instruments unlocked)

---

## 1. Apple Developer Signing & Notarization (macOS `.pkg`)

Once you have `Developer ID Application` and `Developer ID Installer` certificates installed in Keychain:

```bash
xcrun notarytool store-credentials "AC_PASSWORD" \
  --apple-id "YOUR_APPLE_ID" \
  --team-id "YOUR_10_CHAR_TEAM_ID" \
  --password "APP_SPECIFIC_PASSWORD"
```

---

## 2. Stripe Managed Payments + License Keys

Lemon Squeezy stopped taking new stores (Nov 2026) and stops payments on 2027-03-31, so FormantForge sells through **Stripe Managed Payments** (Stripe is Merchant of Record: EU VAT, US sales tax). Managed Payments does not issue license keys or deliver files, so this repo does both:

- **Keys**: `FF1-<payload>.<signature>`, ECDSA P-256. `site-worker` signs them after a paid checkout; the app checks them offline (`packages/plugin-juce/src/LicenseVerify.cpp`, Apple Security framework). No activation server, no per-machine limit; the key carries the buyer's email.
- **Signing key**: private half at `~/Library/Application Support/FormantForge-release/license-signing-key.jwk` (back it up in a password manager: losing it means new keys need a new app build). Public half is `FORMANT_LICENSE_PUBKEY` in `packages/plugin-juce/CMakeLists.txt`.
- **Test**: `./tools/release/license_test/run.sh` (Worker signs, app verifies; tampered and foreign keys rejected; Worker against a stubbed Stripe).

Setup, once:
1. Stripe: create the product **FormantForge Desktop (macOS)**, price **USD 29, one-time** (no promo code needed).
2. Stripe: create a **Payment Link** for it. Under *After payment*, choose *Don't show confirmation page* and redirect to
   `https://formantforge.ormant-orge.workers.dev/thanks?session_id={CHECKOUT_SESSION_ID}`
3. Stripe: Developers > API keys > **Create restricted key**, permission *Checkout Sessions: Read* only.
4. Give the Worker its two secrets (each command prompts; paste the value there, never in a file):
   ```bash
   npx wrangler secret put STRIPE_SECRET_KEY --config site-worker/wrangler.jsonc
   ```
   ```bash
   npx wrangler secret put LICENSE_PRIVATE_JWK --config site-worker/wrangler.jsonc < "$HOME/Library/Application Support/FormantForge-release/license-signing-key.jwk"
   ```
5. Wire the link, product and download into the site and Worker, then deploy (section 4):
   ```bash
   ./tools/release/set_store.sh https://buy.stripe.com/<link> prod_<id> https://github.com/1984dim7/FormantForge/releases/download/v2.1.0/FormantForge-2.1.0-macOS.pkg
   ```
   The `.pkg` can be public: it does nothing without a key.

---

## 3. Build Signed, Notarized, License-Gated `.pkg`

```bash
DEVELOPER_ID_APP="Developer ID Application: Altview Audio (TEAMID)" \
DEVELOPER_ID_INSTALLER="Developer ID Installer: Altview Audio (TEAMID)" \
NOTARY_PROFILE="AC_PASSWORD" \
FORMANT_REQUIRE_LICENSE="ON" \
./tools/release/build_macos_installer.sh
```

Output file: `dist-installer/FormantForge-2.1.0-macOS.pkg` — upload this `.pkg` (plus `Uninstall FormantForge.command` if desired, or zip them together) to the download URL given to `set_store.sh` (for example a GitHub Release).

To build an unlocked local test installer without activation gate:
```bash
./tools/release/build_macos_installer.sh --fast-local --dev-unlocked
```

Or test the exact release-gated (`FORMANT_REQUIRE_LICENSE=ON`) build unlocked or locked on your own Mac using your local signing JWK:
```bash
node tools/release/issue_owner_key.mjs --install  # unlock locally via ~/Library/Altview Audio/FormantForge/license.json
node tools/release/issue_owner_key.mjs --remove   # switch back to locked Trial mode
node tools/release/issue_owner_key.mjs --print    # print a fresh key to paste into the UI
```

---

## 4. Official Site (dim7.jp) + License Worker (Cloudflare Workers)

The official site is **https://dim7.jp/FormantForge/** (the link in the Instagram bio). `.github/workflows/pages.yml` runs `build_pages.sh` on every push to `main` and publishes `build/pages-deploy` to GitHub Pages: landing page at `/FormantForge/`, free trial at `/FormantForge/demo/` (always `VITE_EDITION=trial`; never publish the unlocked web build there). `dim7.jp` DNS stays as is (Cloudflare DNS only, GitHub Pages behind it).

The Worker host below keeps what needs a server or was given to Stripe: `/thanks`, `/api/license`, `/refund`, `/terms`, `/privacy`. Its `/` and `/demo/` redirect to dim7.jp (`site-worker/src/index.js`, `run_worker_first` in `wrangler.jsonc`). If `thanks.html` is opened on dim7.jp it hands the order over to the Worker host.

```bash
./tools/release/build_pages.sh            # builds build/pages-deploy/
./tools/release/build_pages.sh --deploy   # same, then publishes site + license Worker to https://formantforge.ormant-orge.workers.dev (run `npx wrangler login` once first)
```

- `/` serves `site/index.html`; `/refund`, `/terms`, `/privacy` are the policy pages Stripe reviews
- `/thanks?session_id=...` shows the buyer their key and download (from `/api/license`)
- `/demo/?edition=trial` runs the WASM synth in the visitor's browser (a `_headers` file adds the cross-origin isolation headers)

---

## Analytics (visitors, clicks, abandoned checkouts)

Cookie-free counting, added 2026-12-06. `site/ff-track.js` (landing page, /thanks) and `packages/web-ui/src/config/siteEvents.ts` (trial demo only) send events to the license Worker (`POST /api/e`, `site-worker/src/stats.js`), which keeps them in the D1 database `formantforge-analytics` for 400 days. Visitors are a daily hash of IP + browser + a secret, so they are unique per day. The checkout outcome comes from Stripe: Checkout Sessions created in the period, split into paid, expired (abandoned: opened the Stripe page and did not pay within 24 h) and still open. The privacy page describes all of this; keep it in step when an event is added.

Dashboard: https://formantforge.ormant-orge.workers.dev/stats (asks for the token once per browser).

Setup, once:
1. The database exists (binding `DB` in `site-worker/wrangler.jsonc`). Schema changes go in `site-worker/migrations/`, then:
   ```bash
   npx wrangler d1 migrations apply formantforge-analytics --remote --config site-worker/wrangler.jsonc
   ```
2. The dashboard token (any long random string; it also salts the visitor hash, so changing it only restarts the daily visitor codes):
   ```bash
   npx wrangler secret put STATS_TOKEN --config site-worker/wrangler.jsonc
   ```
3. The Stripe restricted key already has *Checkout Sessions: Read*, which is all the dashboard needs.
4. Optional: put the Payment Link id (`plink_...`) in `STRIPE_PAYMENT_LINK_ID` to count only that link's checkouts.

Label links you post with `?ref=instagram` (or `utm_source=`), for example `https://dim7.jp/FormantForge/?ref=instagram`; the dashboard lists them. Test: `node tools/release/license_test/stats_test.mjs`.
