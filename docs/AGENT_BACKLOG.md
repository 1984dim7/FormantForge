# FormantForge v2 — Multi-Agent Feature Backlog (Ready for Sonnet 5.5)

Each ticket is self-contained with exact target files and verification criteria.

## Physics & Geometry
1. **FF-01: Custom Soundboard Contour Spline Editor & Arch Profile**
   - *Scope*: Replace fixed grand piano S-curve formula with control-point Bezier outline + variable thickness tapering map in `InstrumentSpec` and `ParametricBuilders.cpp`.
   - *Verify*: `test_physics_fem` confirms smooth eigenvalue shift vs taper ratio; `verify_all.sh` passes.
2. **FF-02: Interactive 3D Bridge & Rib Drag Placement in Viewport**
   - *Scope*: Add gizmo/surface-drag handles in `AcousticViewport3D.ts` to drag `bridgeU/bridgeV` and individual `RibSpec` endpoints directly on the 3D soundboard.
   - *Verify*: Live re-solve updates mode shapes and bridge coupling timbre in Web UI.
3. **FF-03: Two-Way Energy-Preserving WDF Bridge Junction (Scattering Wave Digital Filter)**
   - *Scope*: Upgrade `WaveguideString` + `ModalBank` coupling in `AudioEngine.cpp` to a Wave Digital Filter scattering junction across multiple coupled strings (sympathetic resonance across all held notes!).
   - *Verify*: `check_rt_safety.py`, `test_rt_audio` (0 allocs), `formant_analyzer` passivity check.
4. **FF-04: Multi-Point Coupled Air-Structure Cavity FEM**
   - *Scope*: Extend `CavityAndTail.cpp` with coupled 2-mode acoustic box Helmholtz + longitudinal air column modes for hollow bodies and tubes.
   - *Verify*: `test_physics_fem` validates cavity resonance peak shift with volume/radius.

## DSP & Expressive Performance
5. **FF-05: MPE (MIDI Polyphonic Expression) Per-Note Pitch, Slide & Pressure Bowing**
   - *Scope*: Support MPE per-channel pitch bend, Y-axis strike position slide (`strikeU` modulation), and Z-axis continuous bow pressure in `AudioEngine` and `PluginProcessor`.
   - *Verify*: `test_rt_audio` MPE stress sequence + `check_rt_safety.py`.
6. **FF-06: Stereo Convolution Early-Reflections & Binaural Mic Placement**
   - *Scope*: Allow dragging left/right virtual microphones `(micLeft, micRight)` in 3D space around the instrument to recalculate PAT radiation in real time.
   - *Verify*: `SparseFemSolver` left/right gain asymmetry matches mic placement in `test_physics_fem`.
7. **FF-07: Multi-Strike & Dual-Mallet Roll Generator**
   - *Scope*: Add secondary damped/bouncing mallet model and tremolo roll exciter mode in `Exciter.hpp`.
   - *Verify*: `formant_analyzer` spectral/envelope output + `test_rt_audio`.

## UI, WebGL & Commercial Productization
8. **FF-08: Chladni Nodal Line Iso-Contour Mode Inspector**
   - *Scope*: Allow clicking any eigenfrequency bar in `SpectrumAndModes.ts` to solo-visualize that exact FEM mode's Chladni nodal line pattern on the 3D mesh shader.
   - *Verify*: Web UI production build + browser visual inspection.
9. **FF-09: WebMIDI Input & Audio Recording / WAV Export in Browser**
   - *Scope*: Add WebMIDI device selector and client-side stereo WAV capture buffer in `BrowserWasmBridge.ts`.
   - *Verify*: `npm --prefix packages/web-ui run build` passes cleanly.
10. **FF-10: Preset Save/Load & Shareable URL Spec Encoding**
    - *Scope*: Serialize `InstrumentSpecJson + SynthParamsJson` into base64 URL hash and `.ffpreset` JSON import/export.
    - *Verify*: Round-trip serialization test in Web UI & JUCE state restore.
11. **FF-11: iOS AUv3 + Multi-Touch Velocity/Pressure Calibration**
    - *Status*: Build foundation done (`plugin-ios-sim` preset, `verify_plugin_ios.sh`, CI job, iOS editor sizing, `config/platform.ts`, compact phone layout IOS-1). See `docs/IOS.md`.
    - *Remaining scope*: Phone polish (IOS-1b), `AVAudioSession` low-latency buffer (IOS-2), touch velocity/pressure mapping (IOS-3), AUv3 view sizing in hosts (IOS-4).
    - *Verify*: `./tools/agent-harness/verify_plugin_ios.sh` passes; app launches in the iOS Simulator and plays a note.
12. **FF-12: Automated PluginVal & AU Validation CI Workflow**
    - *Scope*: Add GitHub Actions / local script running `verify_all.sh`, `auval -v aumu FmFg FmLb`, and `pluginval` on `FormantForge.vst3`.
    - *Verify*: Exit code 0 across all formats.
