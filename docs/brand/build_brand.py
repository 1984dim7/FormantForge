#!/usr/bin/env python3
"""Build the FormantForge brand marks: the Spectrum F symbol and the STIX Two wordmark.

Decided 2026-12-03: symbol = R1 "Spectrum F" (logo-exploration/round2), wordmark = STIX Two Text
SemiBold, upright, "Forge" in the accent colour.

The wordmark is outlined with HarfBuzz (`hb-view`, Homebrew `harfbuzz`) from STIX Two Text
(SIL Open Font License; macOS ships it in /System/Library/Fonts/Supplemental, or use the
@fontsource/stix-two-text files). Outlines make the mark identical on every host and let the app
colour it with CSS variables, so it follows the theme accent.

Writes:
  docs/brand/formantforge-*.svg                 master files
  packages/web-ui/src/brand/brandMarks.ts       inline SVG strings used by the app top bar
  packages/web-ui/public/favicon.svg            browser tab icon

Run: python3 docs/brand/build_brand.py
"""
import re
import subprocess
import sys
import tempfile
from pathlib import Path

HERE = Path(__file__).resolve().parent
REPO = HERE.parent.parent
FONT = Path("/System/Library/Fonts/Supplemental/STIXTwoText.ttf")

STAGE, TEXT, CYAN, INK, TEAL = "#070b11", "#e7effa", "#3df2ff", "#070b11", "#1c6b7a"

# ---------------------------------------------------------------- symbol (same maths as round2/R1)
STEM_L, STEM_R, TOP, BOT = 64, 100, 32, 224
PEAKS = [(TOP, 118, 22), (126, 76, 16)]  # (centre y, height, half-width at half max): F1, F2


def fmt(x):
    return f"{x:.2f}".rstrip("0").rstrip(".")


def spectrum_f(step=4):
    env = lambda y: STEM_R + sum(a / (1 + ((y - c) / w) ** 2) for c, a, w in PEAKS)
    pts = [(STEM_L, TOP)] + [(env(y), y) for y in range(TOP, BOT + 1, step)]
    pts += [(env(BOT), BOT), (STEM_L, BOT)]
    return "M" + " L".join(f"{fmt(x)} {fmt(y)}" for x, y in pts) + " Z"


F_PATH = spectrum_f()
# symbol's own bounds: x 64..~218, y 32..224 → optical centre for the tile
SYM_BOX = (64, 32, 218, 224)

# ---------------------------------------------------------------- wordmark outlines
SIZE = 200            # font size the outlines are produced at (units = px at this size)
TRACK = 3             # extra space per letter (≈ 0.015 em, what the old CSS wordmark used)
SPLIT = 7             # "Formant" | "Forge"


def outline_wordmark(text="FormantForge"):
    if not FONT.exists():
        sys.exit(f"missing font {FONT}")
    with tempfile.TemporaryDirectory() as td:
        out = Path(td) / "wm.svg"
        subprocess.run(["hb-view", "--font-file", str(FONT), "--variations=wght=600",
                        f"--font-size={SIZE}", "--margin=0", "--output-format=svg", "-o", str(out), text],
                       check=True)
        src = out.read_text()
    glyphs = dict(re.findall(r'<g id="(glyph-[\d-]+)">\s*<path d="([^"]+)"', src))
    uses = re.findall(r'<use xlink:href="#(glyph-[\d-]+)" x="([\d.]+)" y="([\d.]+)"/>', src)
    assert len(uses) == len(text), (len(uses), text)

    def shift(d, dx, dy):
        out, toks = [], re.findall(r"[MLCZ]|-?[\d.]+", d)
        it = iter(toks)
        for tok in it:
            if tok in "MLCZ":
                out.append(tok)
            else:
                x, y = float(tok), float(next(it))
                out.append(f"{fmt(x + dx)} {fmt(y + dy)}")
        return " ".join(out)

    parts = ["", ""]
    for i, (gid, x, y) in enumerate(uses):
        parts[0 if i < SPLIT else 1] += shift(glyphs[gid], float(x) + i * TRACK, float(y)) + " "
    width = float(re.search(r'width="([\d.]+)"', src).group(1)) + TRACK * (len(text) - 1)
    baseline = float(uses[0][2])
    return parts[0].strip(), parts[1].strip(), width, baseline


FORMANT, FORGE, WM_W, BASELINE = outline_wordmark()
WM_H = SIZE  # hb-view box height at margin 0 (ascender + descender)
CAP = 131.4  # cap height of F at this size (from the outline: y −131.4 above the baseline)


def svg(title, body, w, h):
    return (f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 {fmt(w)} {fmt(h)}" width="{fmt(w)}" '
            f'height="{fmt(h)}" role="img" aria-labelledby="title"><title id="title">{title}</title>{body}</svg>\n')


def wordmark_body(c_formant, c_forge, x=0.0, y=0.0, scale=1.0):
    t = f' transform="translate({fmt(x)} {fmt(y)}) scale({fmt(scale)})"' if (x or y or scale != 1) else ""
    return (f'<g{t}><path fill="{c_formant}" d="{FORMANT}"/>'
            f'<path fill="{c_forge}" d="{FORGE}"/></g>')


def tile_body(fg, bg, size=256, stroke=None):
    # symbol centred optically in a rounded tile (scaled to 74 % of the tile)
    sx0, sy0, sx1, sy1 = SYM_BOX
    k = size * 0.74 / 256
    cx, cy = (sx0 + sx1) / 2, (sy0 + sy1) / 2
    ox, oy = size / 2 - cx * k, size / 2 - cy * k - size * 0.01  # 1 % above centre
    st = f' stroke="{stroke}" stroke-width="{fmt(size / 42)}"' if stroke else ""
    return (f'<rect x="0" y="0" width="{size}" height="{size}" rx="{fmt(size * 0.22)}" fill="{bg}"{st}/>'
            f'<path fill="{fg}" d="{F_PATH}" transform="translate({fmt(ox)} {fmt(oy)}) scale({fmt(k)})"/>')


# lockup: symbol (cap 192 units tall) next to the wordmark scaled so its cap height ≈ 0.52 × the F
def lockup(c_sym, c_formant, c_forge, bg=None):
    sym_h = SYM_BOX[3] - SYM_BOX[1]
    scale = sym_h * 0.52 / CAP
    gap = 44
    wm_x = SYM_BOX[2] + gap
    wm_y = SYM_BOX[3] - (BASELINE * scale) - (sym_h - CAP * scale) / 2  # centre caps on the F
    width = wm_x + WM_W * scale + 64
    body = (f'<rect width="{fmt(width)}" height="256" fill="{bg}"/>' if bg else "")
    body += f'<path fill="{c_sym}" d="{F_PATH}"/>' + wordmark_body(c_formant, c_forge, wm_x, wm_y, scale)
    return body, width


def main():
    out = {}
    out["formantforge-symbol-black.svg"] = svg("FormantForge", f'<path fill="#000" d="{F_PATH}"/>', 256, 256)
    out["formantforge-symbol-cyan.svg"] = svg("FormantForge", f'<path fill="{CYAN}" d="{F_PATH}"/>', 256, 256)
    out["formantforge-app-icon.svg"] = svg("FormantForge", tile_body(CYAN, STAGE), 256, 256)
    out["formantforge-wordmark-dark.svg"] = svg("FormantForge", wordmark_body(TEXT, CYAN), WM_W, WM_H)
    out["formantforge-wordmark-light.svg"] = svg("FormantForge", wordmark_body(INK, TEAL), WM_W, WM_H)
    for name, cols in (("dark", (CYAN, TEXT, CYAN, STAGE)), ("light", (INK, INK, TEAL, None)),
                       ("black", ("#000", "#000", "#000", None))):
        body, w = lockup(*cols)
        out[f"formantforge-lockup-{name}.svg"] = svg("FormantForge", body, w, 256)
    for name, content in out.items():
        (HERE / name).write_text(content)

    # app: inline strings coloured by CSS variables, so the theme accent recolours them
    icon = (f'<svg class="ff-brand-icon" viewBox="0 0 256 256" width="22" height="22" aria-hidden="true">'
            f'{tile_body("var(--wave-cyan)", "#0b1220", stroke="#1e2b42")}</svg>')
    wordmark = (f'<svg class="ff-wordmark" viewBox="0 0 {fmt(WM_W)} {WM_H}" '
                f'style="aspect-ratio: {fmt(WM_W)} / {WM_H}" role="img" aria-label="FormantForge">'
                f'{wordmark_body("var(--text-primary)", "var(--wave-cyan)")}</svg>')
    ts = ("// Generated by docs/brand/build_brand.py — do not edit by hand.\n"
          "// Spectrum F symbol + STIX Two Text SemiBold wordmark (outlined, SIL OFL).\n\n"
          f"export const BRAND_ICON_SVG = `{icon}`;\n\n"
          f"export const BRAND_WORDMARK_SVG = `{wordmark}`;\n")
    brand_dir = REPO / "packages/web-ui/src/brand"
    brand_dir.mkdir(exist_ok=True)
    (brand_dir / "brandMarks.ts").write_text(ts)
    (REPO / "packages/web-ui/public/favicon.svg").write_text(svg("FormantForge", tile_body(CYAN, STAGE), 256, 256))
    print("wrote", ", ".join(sorted(out)), "+ brandMarks.ts + favicon.svg")


if __name__ == "__main__":
    main()
