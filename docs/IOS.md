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
