# FormantForge v2 Architecture

## 1. Two-Stage Decoupled Physics + Real-Time DSP

### Phase 1: Asynchronous Sparse Structural & Acoustic Solver (`packages/core-cpp/src/fem`)
- **2-Tier Element Formulation**:
  - **Thin-Shell Soundboards (`ShellElement.cpp`)**: 9-DOF triangular plate-bending element (`[w, theta_x, theta_y]`, shear strain $\gamma = \nabla w + \theta$): discrete-Kirchhoff bending (DKT/DKMT family) with a Timoshenko-beam relation along each edge, so it reduces to the Kirchhoff DKT triangle for thin plates and to Timoshenko beams for thick strips without shear locking. Orthotropic stiffness is rotated by the grain angle with the classical laminate transformation. Coupled directly to 1D Euler-Bernoulli + torsion rib stiffener beam elements (`assembleRibBeamElement`) on shared mesh nodes; the rib's slope DOF takes the opposite sign of the shell rotation ($\theta = -\nabla w$). A rib glued under the plate is a T-beam: its bending stiffness carries the parallel-axis term $E A_f A_r / (A_f + A_r) d^2$ with $d = (t + h)/2$, the flange being the plate over the rib width plus 10 plate thicknesses on each side (a modelling choice to calibrate) with its area scaled by the plate's modulus along the rib over the rib's. The plate has no in-plane DOFs, so this is applied as an equivalent bending stiffness (`RibSegment::plateThickness`, `flangeWidth`; 0 keeps the rib centred on the midsurface). Accuracy is tracked by the `fem_accuracy` test (`packages/core-cpp/tests/test_fem_accuracy.cpp`).
  - **3D Solid Bodies (`HexElement.cpp`, fallback `TetElement.cpp`)**: 8-node brick (`[u, v, w]`) with 9 incompatible modes condensed per element (Wilson/Taylor with Taylor's patch-test correction), so one or two bricks through a wall represent bending without locking. Every builder records its bricks in `MeshData::hexes`; the solver assembles those and falls back to the six P1 tetrahedra of a brick only when it is degenerate. A mesh that has no bricks (`hexes` empty) still uses the 4-node P1 tetrahedron, which locks in bending (the `fem_accuracy` test keeps that visible). Wood is transversely isotropic with the grain along x: the stiffness matrix is the exact inverse of the compliance matrix built from $E_L$, $E_T$, $\nu$, $G_{LT} = \sqrt{E_L E_T}/(2(1+\nu))$ (the shear modulus the plate elements use) and $G_{TR} = E_T/(2(1+\nu))$, and equals the isotropic Lame matrix when $E_T = E_L$. Mass is blended consistent/lumped. Brick accuracy follows the mesh: a thin ring converges with the circumferential divisions (error ~ 1/nTheta^2), which is why the bell builder uses 36 and the tube builder 24 x 24 by default.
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

## 3. Validation Against Real Objects (`packages/core-cpp/src/analysis`, `formant_measure`)
A struck bar or plate is the simplest object whose sound the engine can be held to. `formant_measure` takes a WAV of one strike and a specimen file (shape, size in mm, mass in g, material, where it was hit) and compares the recording with the engine's own prediction of that object.
- **Modal parameters from a recording (`ModalAnalysis.cpp`)**: the strike is found, the ringing part is windowed with the falling half of a Blackman-Harris window (a symmetric window would erase fast-decaying modes), peaks are picked above the local noise floor and kept only if they fall away on both sides (ripple on the skirt of a strong peak is rejected), and each peak is followed with a sliding single-frequency transform. Decay: the energy is fitted with `P exp(-2 sigma t) + N` (a constant noise power N, so a mode that sinks into the noise does not bend the rate); frequency: refined from the phase advance of the frames. Hum is recognised by its presence before the strike. A decay that is not one clean exponential (close modes) is flagged, not reported.
- **Specimen model (`SpecimenModel.cpp`)**: a free-free solid bar (`buildSpecimenBar`, hexahedra) or thin plate (`buildSpecimenPlate`, DKT shell) with no minimum sizes, solved by `SparseFemSolver`. Modes are classified (bending in the thickness or width direction, torsion, axial) from their shapes; the response at the strike point comes from the mass-normalised eigenvector (`AcousticModeData::eigenvectorScale`); the effect of the measured dimensions and mass on every frequency is propagated by finite differences; the default mesh is compared with a refined one.
- **Matching (`ModeMatching.cpp`)**: measured peaks and model modes are paired in frequency order by dynamic programming, with one whole-spectrum scale searched at the same time. The scale is what a different E or density would do to every mode (`E_fit = E x scale^2`); the spread of the pairs around it is what the model's shape gets wrong. Damping is fitted with the engine's Rayleigh law and with a constant loss factor.
- **Guards**: `modal_analysis` (recordings made from known modes, noise, hum, sample rates), `measure_pipeline` (specimen file to recording to comparison, with E changed on purpose), `measure_cli`, and the free-bar and free-plate cases of `fem_accuracy` (ASTM E1876, Leissa). The procedure for a person is `docs/validation/measurement-protocol.md`.

