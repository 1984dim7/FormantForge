# FormantForge — Product Truth

## Core Proposition
**FormantForge** is a **Hybrid Physical Acoustic Lab** and commercial physical-modeling instrument. Rather than playing back static samples, users sculpt, assemble, or import 3D acoustic bodies (thin arched soundboards with structural ribs, bronze bells, undercut marimba bars, crystal singing bowls, and custom `.OBJ`/`.STL` meshes), attach coupled dispersive strings across 3D bridges, choose orthotropic materials, and immediately play the physically simulated instrument in real time.

## Target Platforms & Commercial Rollout
1. **Browser Interactive Lab (WASM + WebGL / AudioWorklet)**: Zero-install playable showcase and sound design workbench, running the exact same C++20 FEM + DSP engine as native builds.
2. **Commercial DAW Plugins (VST3, AUv2, Standalone via JUCE 8)**: Full DAW automation, project state serialization, and embedded WebView 3D viewport for macOS and Windows.
3. **iOS / iPadOS (Standalone App + AUv3)**: Direct multi-touch 3D surface striking/bowing and expressive acoustic performance inside Logic Pro for iPad, AUM, and GarageBand.

## Primary User Modes
- **Perform**: Play immediately via 3D raycast surface striking, multi-touch, velocity keyboard, QWERTY keys, or MIDI, observing live modal wave propagation and string vibration on the instrument.
- **Acoustic Lab**: Design the instrument structure (contour, thickness, arch curvature, rib bracing, soundhole/cavity, string network, boundary conditions, material anisotropy, `.OBJ`/`.STL` import) with sub-second background sparse FEM solving and click-free audio hot-swapping.
