# FormantForge Commercial Launch & Distribution Playbook

Target pricing:
- **macOS (Instrument + FX / VST3, AUv2, Standalone)**: **$49 launch** → **$79 regular** (one-time via Lemon Squeezy MoR)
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

## 2. Lemon Squeezy Setup

1. Create Store on **Lemon Squeezy** (Merchant of Record handles EU VAT / US sales tax automatically).
2. Create Product **FormantForge Desktop (macOS)** (`$79`, launch promo code or intro price `$49`).
3. Under Product Settings:
   - Enable **Generate license keys** (recommended limit: `3` activations per key for studio + laptop).
   - Note your numeric **Store ID** and **Checkout URL** (e.g. `https://altviewaudio.lemonsqueezy.com/buy/...`).
4. Wire both into every build and the landing page in one step:
   ```bash
   ./tools/release/set_store.sh https://<store>.lemonsqueezy.com/buy/<id> <store_id>
   ```
   This writes `tools/release/store.env` (read by the installer and site build scripts) and rewrites the buy links in `site/index.html`. Commit both.

---

## 3. Build Signed, Notarized, License-Gated `.pkg`

```bash
DEVELOPER_ID_APP="Developer ID Application: Altview Audio (TEAMID)" \
DEVELOPER_ID_INSTALLER="Developer ID Installer: Altview Audio (TEAMID)" \
NOTARY_PROFILE="AC_PASSWORD" \
FORMANT_REQUIRE_LICENSE="ON" \
./tools/release/build_macos_installer.sh
```

Output file: `dist-installer/FormantForge-2.1.0-macOS.pkg` — upload this `.pkg` (plus `Uninstall FormantForge.command` if desired, or zip them together) directly as the Lemon Squeezy downloadable file.

To build an unlocked local test installer without activation gate:
```bash
./tools/release/build_macos_installer.sh --fast-local --dev-unlocked
```

---

## 4. Deploy Landing Page + Free Browser Trial Demo (Cloudflare Workers)

```bash
./tools/release/build_pages.sh            # builds build/pages-deploy/
./tools/release/build_pages.sh --deploy   # same, then publishes to https://formantforge.ormant-orge.workers.dev (run `npx wrangler login` once first)
```

- `/` serves `site/index.html`; `/refund`, `/terms`, `/privacy` are the policy pages Stripe reviews
- `/demo/?edition=trial` runs the WASM synth in the visitor's browser (a `_headers` file adds the cross-origin isolation headers)
