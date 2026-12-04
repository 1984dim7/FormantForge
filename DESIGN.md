# FormantForge Design System — Obsidian Chassis & Precision Acoustic Stage

## Visual World & Physical Scene
FormantForge pairs a neutral matte-anodized obsidian chassis (`#07090d` / `#0f1218` / `#161b24`) with a live 3D acoustic measurement stage so physical instrument materials—Sitka spruce, bronze, glass, granite, steel—pop against calibrated grayscale surfaces instead of tinted navy chrome. Semantic accents stay strictly reserved for telemetry and the 4 DSP signal blocks.

## Color Tokens
| Role | Value | Usage |
|---|---|---|
| `--bg-stage` | `#07090d` | 3D viewport radial dark ground & outer canvas |
| `--bg-panel` | `#0f1218` | Right inspector drawer, bottom spectrum/keyboard dock |
| `--bg-elevated` | `#161b24` | Raised instrument cards & popover surfaces |
| `--bg-well` | `#080a0f` | Recessed capsules, A/B switch wells, gimbal & stage basins |
| `--border-hairline` | `rgba(255, 255, 255, 0.075)` | 1px optical dividers & subtle chassis seams |
| `--border-subtle` | `rgba(255, 255, 255, 0.12)` | Active container borders & popover frames |
| `--bevel-top` | `inset 0 1px 0 rgba(255, 255, 255, 0.07)` | Machined hardware top-lip bevel |
| `--well-shadow` | `inset 0 1.5px 3.5px rgba(0, 0, 0, 0.72)` | Recessed switch-well inner shadow |
| `--accent-exciter` | `#38e8f8` | Exciter geometry, directional gimbal, active key illumination |
| `--accent-strings` | `#eba84e` | Virtual Strings & Bridge controls, FEM solve indicators |
| `--accent-space` | `#86a8ff` | Body Acoustic Cavity, 2.5D Room Simulator & Mics |
| `--accent-sampler` | `#f26d7d` | Forge Sampler transport & recording controls |
| `--text-primary` | `#eef2f7` | Primary control labels & tabular readouts |
| `--text-secondary` | `#9aa3b2` | Parameter titles & axis annotations |
| `--text-muted` | `#5d6676` | Sub-captions, footer attribution, inactive ticks |

## Layout & Surface Rules
1. **Viewport-First Hierarchy (2-Column Stage + Right DSP Inspector)**:
   - The center-left 3D stage dominates ≥65% of the window; the slim topbar houses the **Instrument Capsule** (triggering a 3-Tab `Presets` / `Shape & Structure` / `Material` Workbench Popover), **A/B Split (`[ A | B | ⧉ ]`)**, Save icon, and Right Panel toggle.
   - Left drawer is eliminated; `Perform` mode collapses directly to full-stage mode with the edge tab or topbar toggle.
   - Contextual `Strings & Bridge` section appears only when `stringMix > 0` or `Enable Virtual Strings` is toggled on.
   - Footer stays crisp at `22px` with clickable `Altview Audio · v2.0` opening Settings > About.
