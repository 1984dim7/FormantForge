# FormantForge 3D Visual Model Drop-In (`public/models/`)

High-detail `.glb` visual assets placed in this directory are automatically indexed into `manifest.json` during `predev` / `prebuild` (`npm run build`) and rendered in place of the coarse parametric shell while keeping the fast C++ FEM solver underneath.

## Supported Slugs (Filenames)

| Target Instrument | Filename (`<slug>.glb`) |
|---|---|
| Concert Grand Piano | `grand-spruce-piano.glb` |
| Dreadnought Acoustic Guitar | `dreadnought-acoustic-guitar.glb` |
| Alto / Tenor Saxophone *(Phase 3)* | `alto-saxophone.glb` |
| Crash / Ride Cymbal *(Phase 4)* | `bronze-crash-cymbal.glb` |
| Violin / Cello Body | `arched-violin.glb` |
| Acoustic Harp | `braced-acoustic-harp.glb` |
| Rosewood Marimba | `rosewood-arch-marimba.glb` |
| Bronze Bell | `bronze-cathedral-bell.glb` |
| Crystal Singing Bowl | `crystal-singing-bowl.glb` |
| Wind Flute / Bore | `volcanic-obsidian-flute.glb` |

## Geometry & Size Guidelines

- **License**: **CC0 1.0 Universal** (recommended for commercial bundling without attribution conflicts) or verified commercial royalty-free assets.
- **Format**: Binary `.glb` (embedded textures, Draco compression optional under `./draco/`).
- **Budget**: `<= 15,000` triangles and `<= 1.2 MB` per instrument recommended.
- **Orientation**: Length along `+X` (headstock / tail / neck direction), Up along `+Y`, centered near origin.
- **Resonator Sub-Meshes**: Naming radiating wooden/bronze parts with `resonator`, `soundboard`, `top`, `plate`, `belly`, `bell`, or `body` enables focused acoustic energy emissive glow.

## Optional Alignment Overrides (`models.config.json`)

Create `models.config.json` in this folder to tweak alignment or metadata per slug without touching code:

```json
{
  "dreadnought-acoustic-guitar": {
    "rotationDeg": [0, 90, 0],
    "offset": [0, 0, 0],
    "scaleMultiplier": 1.0,
    "resonatorMeshPattern": "top|soundboard|body",
    "license": "CC0-1.0",
    "sourceUrl": "https://..."
  }
}
```
