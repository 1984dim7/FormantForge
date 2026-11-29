# FormantForge `.ffinst.json` Instrument Authoring Spec (For External Agents)

External agents (Sonnet 5.5, research workers, automated pipelines) can design **real orchestral instruments** and **physically impossible / exotic material instruments** purely by generating `.ffinst.json` files—zero C++ edits required—and immediately self-verify their acoustics with `formant_analyzer`.

---

## 1. Self-Verification Command for Agents
After generating `instruments/my_instrument.ffinst.json`, run:
```bash
./build/core-release/packages/core-cpp/formant_analyzer --spec instruments/my_instrument.ffinst.json --out-dir build/renders
```
Verify:
- `hasNanOrInf == false`
- `abs(dcOffset) < 0.01`
- `-24.0 < peakDb < -0.2`
- `modeCount >= 40`
- `femFundamentalHz` and `topPeaksHz` match the physical target.

---

## 2. Geometry & Material Reference Values (SI Units)

### `bodyType` Enum
| ID | Name | Best Used For |
|---|---|---|
| `0` | `GrandSoundboard` | Piano soundboards, harps, arched violin/cello top plates with ribs |
| `1` | `RevolvedBell` | Bells, singing bowls, brass/diamond chimes, timpani shells |
| `2` | `ArchMarimbaBar` | Xylophone, marimba, vibraphone, 24K gold glockenspiel bars |
| `3` | `RectangularPlate` | Chladni plates, gong plates, celesta plates |
| `4` | `HollowBox` | Cajon, guitar/oud soundboxes |
| `6` | `TubularBore` | Flutes, clarinets, oboes, tubular bells, wind pipes (`undercutDepth` controls bell flare) |

### `excitation` Enum
| ID | Name | Coupling |
|---|---|---|
| `0` | `Hammer` | Nonlinear Hertz contact mallet (`hammerHardness` = felt to steel) |
| `1` | `Pluck` | Harpsichord / harp / pizzicato release |
| `2` | `Bow` | Friedlander stick-slip violin / singing bowl bow |
| `3` | `AirJet` | Open-open flute air jet + 3D wall resonance coupling |
| `4` | `SingleReed` | Closed-open clarinet reed valve + 3D wall resonance coupling |

### Real-World & Exotic Material Constants
| Material | `materialId` | `youngsModulusGPa` | `densityKgM3` | `poissonRatio` | `anisotropyRatio` | `rayleighAlpha` | Acoustic Speed $\sqrt{E/\rho}$ |
|---|---|---|---|---|---|---|---|
| Sitka Spruce | `0` | `13.8` | `430` | `0.37` | `0.075` | `1.6` | `5665 m/s` |
| Cast Bronze | `1` | `105.0` | `8600` | `0.34` | `1.0` | `0.42` | `3494 m/s` |
| Rosewood | `2` | `16.5` | `840` | `0.35` | `0.11` | `1.4` | `4432 m/s` |
| Optical Crystal | `3` | `72.0` | `2200` | `0.17` | `1.0` | `0.28` | `5721 m/s` |
| Spring Steel | `4` | `205.0` | `7850` | `0.29` | `1.0` | `0.38` | `5110 m/s` |
| 24K Pure Gold | `6` | `79.0` | `19300` | `0.42` | `1.0` | `0.65` | `2023 m/s` |
| Volcanic Obsidian | `7` | `70.0` | `2400` | `0.20` | `1.0` | `0.22` | `5400 m/s` |
| Single-Crystal Diamond | `8` | `1050.0` | `3515` | `0.10` | `1.0` | `0.12` | `17284 m/s` |
| Glacial Ice | `9` | `9.3` | `917` | `0.33` | `1.0` | `2.4` | `3185 m/s` |
| Titanium Grade 5 | `10` | `114.0` | `4430` | `0.34` | `1.0` | `0.34` | `5073 m/s` |
| Grenadilla Blackwood | `11` | `17.6` | `1270` | `0.36` | `0.14` | `1.9` | `3723 m/s` |
