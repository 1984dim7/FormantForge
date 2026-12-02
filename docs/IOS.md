# FormantForge on iOS / iPadOS

The iOS edition ships the **same** C++ core and Web UI as the desktop plugin, wrapped by JUCE 8:

| Product | JUCE format | Bundle |
|---|---|---|
| Standalone app (iPhone + iPad) | `Standalone` | `FormantForge.app` (`com.altviewaudio.formantforge`) |
| AUv3 instrument for AUM / Logic Pro for iPad / GarageBand | `AUv3` | `FormantForge.app/PlugIns/FormantForge.appex` |

The AUv3 advertises the same component as the desktop AU (`aumu` / `FmFg` / `Alvw`). Do not change these codes: hosts and saved projects key on them.

## Build & run

```bash
npm --prefix packages/web-ui run build          # the UI is embedded as BinaryData
./tools/agent-harness/verify_plugin_ios.sh      # Simulator build + bundle checks (also runs in CI)
xcrun simctl install booted build/plugin-ios-sim/packages/plugin-juce/FormantForgePlugin_artefacts/Debug/Standalone/FormantForge.app
xcrun simctl launch booted com.altviewaudio.formantforge
```

Open in Xcode: `open build/plugin-ios-sim/FormantForge.xcodeproj` (scheme `FormantForgePlugin_Standalone`).

### Signed device / TestFlight builds

```bash
cmake --preset plugin-ios -DFORMANT_IOS_DEVELOPMENT_TEAM=<TEAM_ID>
open build/plugin-ios/FormantForge.xcodeproj    # Product → Archive
```

With no Team ID, code signing is disabled (fine for Simulator and CI, not installable on hardware).

| Preset | SDK | Purpose |
|---|---|---|
| `plugin-ios-sim` | `iphonesimulator` | Daily dev, CI, agent verification |
| `plugin-ios` | `iphoneos` | Device builds / App Store archive |

## Rules for iOS work

1. **No platform code in `core-cpp`.** `#if JUCE_IOS` belongs only in `packages/plugin-juce/`. The DSP RT rules in `AGENTS.md` apply unchanged; iOS hosts often run 64–128 frame buffers, which leaves even less headroom.
2. **The host owns the window size on iOS.** `PluginEditor` skips desktop resize limits and ignores `resize-window` under `JUCE_IOS`; `NativeHostBridge` leaves `requestWindowSize` undefined on iOS.
3. **Web UI platform checks go through `src/config/platform.ts`.** It sets `html[data-platform="ios"]`; style iOS-only tweaks with that selector, not UA sniffing in components. Audio logic must stay behind `FormantBridge`.
4. **Safe areas.** `index.html` uses `viewport-fit=cover`, and `#app` pads with `env(safe-area-inset-*)` on iOS.
5. **`init-response` carries `hostPlatform` (`ios` | `desktop`) and `wrapperType`** (`Standalone`, `AUv3`, …) for features that differ between the app and the plugin.

## Status (2026-11-29)

Done:
- Simulator build of Standalone + AUv3 passes; app launches, solves the default preset, renders the 3D view and plays notes.
- Background audio (`UIBackgroundModes=audio`) enabled for the Standalone app.
- Fixed: editor forced to ≥820 pt wide on iPhone (UI ran off-screen).
- Fixed: at ≤760 px width the 3D stage fell into a 0 px grid column (also affected narrow desktop browsers).
- **IOS-1 Phone layout (done).** The compact layout turns on at `(max-width: 760px), (max-height: 500px)`. `main.ts` sets `.ff-shell.is-compact` from a single `matchMedia`, and all compact CSS keys off that class.
  - The app starts in Perform with the instrument full-width.
  - Lab and the left edge tab open the structure/material sheet. The right edge tab opens the exciter/output sheet. Only one sheet is open at a time.
  - Tapping the dimmed stage closes the open sheet and does not strike the instrument.
  - The top bar shows an icon-only brand and the library select; the category strip is hidden.
  - The keyboard runs full width with 1 octave + a fifth (C–G). The spectrum strip is hidden.
  - Phone landscape hides the footer to give the stage more height.

## Remaining work (IOS-1b … IOS-6)

- **IOS-1b Phone polish.** The modal spectrum is not shown on phones; it could go in a sheet or a HUD toggle. The keyboard could take a horizontal swipe to shift octaves. iPad Split View widths still need a check.
- **IOS-2 Audio session.** Request a low-latency `AVAudioSession` buffer in the Standalone app. Handle interruptions (calls, Siri) and route changes (AirPods) without glitches.
- **IOS-3 Touch expression.** Map touch velocity, and `UITouch.force` / Apple Pencil pressure where available, to strike velocity on the 3D surface and keyboard. Enable multi-touch chords.
- **IOS-4 AUv3 in hosts.** Check view sizing and preferred content sizes in AUM, Logic Pro for iPad and GarageBand. Make sure state save/restore round-trips.
- **IOS-5 App Store.** App icons and launch screen, privacy manifest (`PrivacyInfo.xcprivacy`), App Group for presets shared between the app and the extension, and the signing/archive pipeline.
- **IOS-6 Performance budget.** Profile FEM solve time and DSP load on an A15-class device. Pick mode-count and mesh-resolution defaults for mobile.
  - Measured Native macOS (`formant_analyzer --all-presets`) vs WASM (`formant_fem.js` in Node/V8, Apple Silicon host) FEM baseline:
    - `grand-spruce-piano` (504 DOF): Native `13.6 ms` / WASM solve `35.5 ms` (`48.1 ms` wall incl. mesh+marshal)
    - `bronze-cathedral-bell` (960 DOF): Native `45.3 ms` / WASM solve `68.9 ms` (`73.9 ms` wall)
    - `rosewood-arch-marimba` (612 DOF): Native `16.4 ms` / WASM solve `21.5 ms` (`23.5 ms` wall)
    - `crystal-singing-bowl` (960 DOF): Native `40.1 ms` / WASM solve `51.8 ms` (`55.3 ms` wall)
    - `braced-acoustic-harp` (504 DOF): Native `13.5 ms` / WASM solve `20.0 ms` (`26.6 ms` wall)
    - `24k-gold-glockenspiel` (612 DOF): Native `11.8 ms` / WASM solve `15.9 ms` (`17.8 ms` wall)
    - `volcanic-obsidian-flute` (1092 DOF): Native `30.4 ms` / WASM solve `39.3 ms` (`42.3 ms` wall)
    - `dreadnought-acoustic-guitar` (1008 DOF): Native `24.4 ms` / WASM solve `35.6 ms` (`42.8 ms` wall)
    - `workshop-outline-shell` (492 DOF): WASM solve `16.1 ms` (`19.3 ms` wall) — safely within 100 ms live-drag budget; A15 physical iOS hardware measurements remain pending device profiling.
  - Update 2026-11-30: the solid presets moved from P1 tetrahedra to bricks with incompatible modes, with finer default meshes. Bell and bowl are now 2160 DOF (native solve about `150 ms` and `108 ms`), the flute 3312 DOF (`163 ms`), marimba and glockenspiel 612 DOF (`25 ms` and `21 ms`). The WASM and iOS numbers above for bell, bowl and flute are from the old meshes and have not been re-measured; expect roughly 1.5 to 3 times the native time. Shell presets are unchanged.
