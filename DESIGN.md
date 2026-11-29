# FormantForge Design System — Precision Dark Acoustic Lab

## Visual World & Physical Scene
FormantForge is an acoustic luthier's bench inside a dark anechoic measurement studio. Physical instrument materials—matte cast-iron rims, warm Sitka spruce grain, brushed bronze, rosewood, and optical crystal—sit on an obsidian stage (`#070b11`) while real-time modal energy, strike wavefronts, Chladni nodal contours, and vibrating string harmonics illuminate the geometry in calibrated bioluminescent cyan (`#3df2ff`) and warm harmonic amber (`#f4b860`).

## Color Tokens
| Role | Hex | Usage |
|---|---|---|
| `--bg-stage` | `#070b11` | Primary studio canvas & 3D viewport radial dark ground |
| `--bg-panel` | `#0d131f` | Sidebars, transport bar, bottom keyboard dock |
| `--bg-control` | `#131c2e` | Recessed inputs, selects, inactive buttons |
| `--bg-control-hover` | `#19263d` | Hover states on interactive surfaces |
| `--border-hairline` | `#1e2b42` | 1px structural dividers & card rims |
| `--border-active` | `#2b6b7d` | Focused or active structural borders |
| `--frame-teal` | `#1c6b7a` | Anodized cast-frame rim highlight & secondary structural accent |
| `--wave-cyan` | `#3df2ff` | Active modal wave glow, strike ripple, active string & key illumination |
| `--wave-cyan-dim` | `rgba(61, 242, 255, 0.14)` | Selected preset / active pill fill |
| `--harmonic-amber` | `#f4b860` | FEM solve indicator, peak/clip telemetry, nonlinearity highlight |
| `--text-primary` | `#e7effa` | Primary labels & control names |
| `--text-secondary` | `#8ea3bf` | Parameter labels & metadata |
| `--text-muted` | `#566a85` | Sub-captions & inactive scale ticks |

## Typography
- **UI Sans**: `"Inter", -apple-system, BlinkMacSystemFont, "SF Pro Text", sans-serif` — clean, restrained operational labeling.
- **Telemetry / Numeric**: `"JetBrains Mono", "SF Mono", ui-monospace, monospace` with `font-variant-numeric: tabular-nums` strictly for frequencies (Hz), solve times (ms), dB meters, and parameter readouts.

## Layout & Surface Rules
1. **Viewport-First Hierarchy**: The 3D acoustic instrument occupies the dominant center stage at ≥55% of viewport area. Controls frame the instrument without obscuring it.
2. **Mode Switcher (`Perform` / `Acoustic Lab`)**:
   - `Perform`: Collapses geometry/FEM engineering drawers, expanding the 3D stage and macro performance/exciter controls.
   - `Acoustic Lab`: Reveals the left 3D Structural Assembly & Material drawer and right Exciter/String/Body Coupling drawer.
3. **3D Shader & Geometry Grammar**:
   - Real-time GLSL vertex displacement scales along per-vertex modal eigenvectors weighted by instantaneous DSP modal amplitudes.
   - Fragment shader renders PBR-inspired directional + rim lighting over procedural wood grain / brushed metal / crystal shading, overlaid with animated strike shockwave rings, Chladni nodal energy contours, and glowing active strings.
   - Zero-scroll single-screen layout (`100vw × 100vh`) compatible with desktop browser, DAW plugin window (`1180×760` down to `860×580`), and iPad touch viewports.
