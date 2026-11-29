# FormantForge Engineering & Multi-Agent Contract (`AGENTS.md`)

This repository is engineered so multiple coding agents (e.g., Sonnet 5.5, parallel feature workers) can safely implement new 3D geometries, FEM elements, physical exciters, waveguides, UI shaders, and DAW/iOS host features **without introducing audio glitches, real-time thread violations, numerical blowups, or cross-platform regressions**.

---

## 1. Repository Map & Strict Module Boundaries

| Path | Ownership | Forbidden Dependencies |
|---|---|---|
| `packages/core-cpp/include/formant/common/` | Math types, `Simd4f`, lock-free `SpscQueue` | Any OS header, JUCE, Emscripten |
| `packages/core-cpp/include/formant/schema/` | `InstrumentSpec`, `SynthParams`, `ParamRegistry` | Any OS header, JUCE, Emscripten |
| `packages/core-cpp/src/geometry/` | Parametric mesh builders, `.OBJ`/`.STL` voxelizer | Any OS header, JUCE, Emscripten |
| `packages/core-cpp/src/fem/` | Mindlin shell, Rib beam, P1 tet, `SparseFemSolver`, Helmholtz/Weyl tail | `<Accelerate>`, OS headers, JUCE |
| `packages/core-cpp/src/dsp/` | **RT-critical** `AudioEngine`, `ModalBank`, `WaveguideString`, `Exciter` | **`<mutex>`, `<thread>`, `<shared_mutex>`, `shared_ptr`, `malloc/free`, `new/delete` in `processBlock()`, `<iostream>`** |
| `packages/wasm-bridge/` | `dsp_worklet_abi.cpp` (Standalone WASM) & `fem_worker_bindings.cpp` (Worker) | JUCE, macOS/Windows APIs |
| `packages/web-ui/` | Shared TypeScript + Three.js GLSL UI (Browser, JUCE WebView, iOS WKWebView) | Direct C++ calls outside `BridgeProtocol.ts` |
| `packages/plugin-juce/` | JUCE 8 VST3 / AUv2 / Standalone / iOS AUv3 wrapper + `WebBrowserComponent` | Direct Eigen/Spectra math inside audio callback |
| `legacy_proto/` | Archived v1 prototype — **READ-ONLY reference** | Do not import or build from `legacy_proto/` |

---

## 2. Non-Negotiable Physical & Real-Time Invariants

1. **Zero Allocations & Zero Locks on Audio Thread**:
   - `ff::dsp::AudioEngine::processBlock()` and every helper it calls MUST remain 100% lock-free and zero-allocation.
   - `python3 tools/agent-harness/check_rt_safety.py` statically enforces banned headers/symbols in `packages/core-cpp/{include,src}/formant/dsp/`.
   - `test_rt_audio` enables a thread-local `operator new`/`delete` trap (`RtSafetyHarness.hpp`) during polyphonic rendering, parameter updates, and live modal bank hot-swaps. `allocs == 0 && frees == 0` is mandatory.
2. **Strict SI Units Everywhere in `core-cpp`**:
   - Length: meters (`m`), Mass density: `kg/m^3`, Young's modulus $E$: Pascals (`Pa`), Frequency: `Hz` ($\omega = 2\pi f$).
   - Never mix `mm` or `GPa` inside FEM element assembly (`ShellElement.cpp`, `TetElement.cpp`).
3. **Passivity & Stability**:
   - Every waveguide loop gain and bridge coupling feedback must remain strictly energy-bounded (`lossGain < 1.0`, clamped feedback, `std::isfinite()` guard on output).
   - Output peaks from `formant_analyzer --all-presets` must maintain `hasNanOrInf == false`, `abs(dcOffset) < 0.01`, and `peakDb < 0.0`.
4. **Triple-Buffered Modal Hot-Swap**:
   - Background FEM solvers NEVER mutate the active `ModalBankData`. Always pack into `acquireStagingSlot()` and publish via `commitStagingSlot()`.
5. **Single-Source Parameters (`ParamRegistry.hpp`)**:
   - Any new synth parameter must be registered in `ParamId` + `getParamDescriptors()` in `packages/core-cpp/include/formant/schema/ParamRegistry.hpp`, mapped in `packages/web-ui/src/protocol/BridgeProtocol.ts`, and bound in `PluginProcessor.cpp`.

---

## 3. Mandatory Verification Harness (Run Before Every Handoff)

Run the single-command gate after any change:

```bash
./tools/agent-harness/verify_all.sh
```

What it verifies automatically:
1. `python3 tools/agent-harness/check_rt_safety.py` — Static DSP RT-safety lint.
2. `cmake --preset core-release && cmake --build build/core-release -j` — Native C++20 compilation.
3. `ctest --test-dir build/core-release --output-on-failure` — Analytical FEM scaling, rib stiffening, cavity mode, OBJ import, and RT zero-alloc trap tests.
4. `./build/core-release/packages/core-cpp/formant_analyzer --all-presets` — Renders all presets to WAV and prints JSON acoustic telemetry (`solveTimeMs`, `femFundamentalHz`, `spectralCentroidHz`, `topPeaksHz`, `peakDb`, `dcOffset`, `hasNanOrInf`, `realtimeFactor`).
5. `emcmake cmake --preset wasm-release && cmake --build build/wasm-release -j` — Compiles `formant_dsp.wasm` (`-sSTANDALONE_WASM=1`) and `formant_fem.{js,wasm}`.
6. `npm --prefix packages/web-ui run build` — TypeScript `tsc --noEmit` + Vite production bundle (`dist/`).

For native DAW plugin verification on macOS:
```bash
cmake --preset plugin-macos && cmake --build build/plugin-macos --config Release -j
# For universal arm64+x86_64 distribution builds:
cmake --preset plugin-macos -DCMAKE_OSX_ARCHITECTURES="arm64;x86_64" && cmake --build build/plugin-macos --config Release -j
```

For iOS / iPadOS (Standalone app + AUv3 extension) — required for any change to `packages/plugin-juce/` or `packages/web-ui/`:
```bash
./tools/agent-harness/verify_plugin_ios.sh            # unsigned Simulator build + AUv3 Info.plist checks
./tools/agent-harness/verify_plugin_ios.sh --device   # unsigned arm64 device compile check
```
iOS-specific rules live in `docs/IOS.md` (no desktop-only sizing on iOS, platform checks via `config/platform.ts`, never `#if JUCE_IOS` inside `core-cpp`).

---

## 4. Feature Extension Playbooks for Worker Agents

### A. Adding a New 3D Parametric Instrument Shape
1. Add enum entry to `BodyGeneratorType` in `packages/core-cpp/include/formant/schema/InstrumentSpec.hpp`.
2. Implement builder in `packages/core-cpp/src/geometry/ParametricBuilders.cpp` (populate `vertices`, `uvCoords`, `surfaceTriangles`, `pinnedVertices`, and either `shellTriangles`+`ribSegments` or `tets`).
3. Add a physics test case in `packages/core-cpp/tests/test_physics_fem.cpp`.
4. Add UI option in `BODY_TYPES` inside `packages/web-ui/src/main.ts`.

### B. Adding a New Exciter or String Coupling Model
1. Add pure RT-safe math to `packages/core-cpp/include/formant/dsp/Exciter.hpp` or `WaveguideString.cpp`.
2. Wire into `AudioEngine::processBlock()` with `std::isfinite` / passivity bounds.
3. Verify zero allocations via `test_rt_audio` and inspect harmonic spectrum via `formant_analyzer`.

### C. Refining Visual Shaders & UI
1. Follow `DESIGN.md` tokens (`--bg-stage`, `--wave-cyan`, `--harmonic-amber`, tabular monospace readouts).
2. Keep `BridgeProtocol.ts` backend-agnostic (`BrowserWasmBridge` and `NativeHostBridge` must remain interchangeable).
