# FormantForge v2 Architecture

## 1. Two-Stage Decoupled Physics + Real-Time DSP

### Phase 1: Asynchronous Sparse Structural & Acoustic Solver (`packages/core-cpp/src/fem`)
- **2-Tier Element Formulation**:
  - **Thin-Shell Soundboards (`ShellElement.cpp`)**: Stabilized Mindlin-Reissner 9-DOF triangular plate element (`[w, theta_x, theta_y]`) with orthotropic rotated constitutive stiffness and Hughes-Tesar shear-lock stabilization $\frac{t^2}{t^2 + 0.14 h^2}$. Coupled directly to 1D Euler-Bernoulli + torsion rib stiffener beam elements (`assembleRibBeamElement`) on shared mesh nodes.
  - **3D Solid Bodies (`TetElement.cpp`)**: 4-node P1 tetrahedral element (`[u, v, w]`) with SPD-preserving orthotropic elasticity and blended consistent/lumped mass.
- **Sparse Generalized Eigensolver (`SparseFemSolver.cpp`)**:
  - Uses `Eigen::SparseMatrix<double>` and `Spectra::SymGEigsShiftSolver` with negative shift $\sigma = -1200.0$ so $(K - \sigma M)$ is strictly SPD even under Free-Free boundary conditions.
  - Zero platform lock-in (replaces Apple `Accelerate` dense `dsygvx_`), compiling identically for macOS, Windows, Linux, iOS, and WebAssembly.
- **Acoustic Transfer & Completion (`CavityAndTail.cpp`)**:
  - Computes left/right virtual microphone pressure via Rayleigh surface integral (PAT).
  - Appends theoretical Helmholtz air cavity breathing mode $f_H = \frac{c}{2\pi}\sqrt{\frac{A}{V L_{\text{eff}}}}$ when cavity/soundhole is enabled.
  - Appends Weyl asymptotic statistical modal tail up to 18.5 kHz.

### Phase 2: Lock-Free Real-Time Audio Engine (`packages/core-cpp/src/dsp`)
- **Zero-Allocation Triple-Buffered Bank Swap**: `AudioEngine` pre-allocates 3 `ModalBankData` arenas at construction. Background FEM updates write into the inactive staging slot and publish atomically (`std::memory_order_release`), triggering a click-free crossfade on active voices.
- **Portable 4-Lane SIMD (`Simd4f.hpp`)**: Compiles down to ARM NEON (`arm_neon.h`), Emscripten WASM SIMD128 (`wasm_simd128.h`), x86 SSE2 (`emmintrin.h`), or scalar fallback.
- **Exciters & Dispersive String Network**:
  - 4x-oversampled Hertz nonlinear contact hammer ($F = k \delta^{1.5}$).
  - Pluck impulse and Friedlander stick-slip bow friction.
  - Dispersive unison waveguide strings (3rd-order Lagrange fractional delay + 1st-order allpass stiffness dispersion) coupled passively to 3D bridge modes, followed by a 12 Hz DC blocker and `0.94 * tanh()` soft limiter.

## 2. Multi-Target Deployment
- **Web (`packages/wasm-bridge` + `packages/web-ui`)**:
  - `formant_fem.{js,wasm}` runs inside a WebWorker (`fem.worker.ts`).
  - `formant_dsp.wasm` (`-sSTANDALONE_WASM=1 --no-entry -msimd128`) runs directly inside `AudioWorkletProcessor` (`formant-worklet-processor.js`) with zero `fetch` or COOP/COEP dependency.
- **Desktop DAW & iOS (`packages/plugin-juce`)**:
  - JUCE 8 `AudioProcessor` hosts `AudioEngine` + background `SparseFemSolver` thread + `APVTS` automation + full `InstrumentSpec` XML/JSON project state.
  - `juce::WebBrowserComponent` renders the identical `packages/web-ui/dist` bundle via `ResourceProvider` + native bidirectional messaging.
