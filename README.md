# FormantForge v2 — Hybrid 3D Physical Acoustic Lab

**FormantForge** is a cross-platform 3D physical-modeling instrument & acoustic design workbench uniting:
- **2-Tier Sparse Structural & Acoustic FEM (`packages/core-cpp`)**: Locking-free discrete-Kirchhoff / Timoshenko thin-shell soundboards + 1D Euler-Bernoulli rib stiffeners, orthotropic 3D solid bricks with incompatible modes, P1 tetrahedra as the fallback (`.OBJ`/`.STL` auto-voxelization), `Eigen` + `Spectra` Shift-Invert Lanczos generalized eigensolver, Rayleigh surface PAT stereo radiation, Helmholtz air cavity resonance, and Weyl high-frequency statistical modal tails.
- **Zero-Allocation Real-Time DSP (`packages/core-cpp/src/dsp`)**: Lock-free triple-buffered modal hot-swapping, portable 4-lane SIMD (`ARM_NEON`, `WASM_SIMD128`, `X86_SSE2`), 4x-oversampled Hertz nonlinear contact hammer, Friedlander stick-slip bow, and passivity-bounded dispersive 1D waveguide string network coupling.
- **Browser WASM + Three.js GLSL Lab (`packages/wasm-bridge` + `packages/web-ui`)**: Runs 100% locally in the browser (`AudioWorklet` + `WebWorker`) with custom GLSL modal displacement, shockwave ripples, Chladni nodal contours, and raycast 3D surface striking.
- **Commercial DAW & iOS Host (`packages/plugin-juce`)**: JUCE 8 `VST3`, `AU`, `Standalone`, and iOS `AUv3` targets embedding the exact same Web UI via `juce::WebBrowserComponent`.

---

## Measuring a real object
`formant_measure` compares a recording of a struck bar or plate with the engine's prediction for the same object (frequencies, decay, the Young's modulus that would make the model fit). Procedure and examples: [`docs/validation/measurement-protocol.md`](docs/validation/measurement-protocol.md).

## Quickstart

### 1. Run Full Multi-Agent Verification Harness
```bash
./tools/agent-harness/verify_all.sh
```

### 2. Launch Interactive Browser Lab
```bash
npm --prefix packages/web-ui run dev
```

### 3. Build Native DAW Plugins (macOS VST3 / AU / Standalone)
```bash
cmake --preset plugin-macos
cmake --build build/plugin-macos --config Release -j
```

### 4. Headless Acoustic Telemetry CLI
```bash
./build/core-release/packages/core-cpp/formant_analyzer --all-presets
```

---

## Documentation for Agents & Contributors
- [AGENTS.md](AGENTS.md) — Engineering boundaries, RT-safety invariants, and feature extension playbooks.
- [PRODUCT.md](PRODUCT.md) & [DESIGN.md](DESIGN.md) — Product truth and Precision Dark Acoustic Lab design tokens.
- [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md) — Numerical methods & cross-platform protocol details.
- [docs/AGENT_BACKLOG.md](docs/AGENT_BACKLOG.md) — 12 ready-to-execute feature tickets for downstream agents.
- `legacy_proto/` — Archived v1 prototype for reference only.
