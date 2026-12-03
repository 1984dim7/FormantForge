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
  packages/plugin-juce/resources/AppIcon-*.png  1024x1024 native macOS (RGBA) & iOS (opaque RGB) app icons

Run: python3 docs/brand/build_brand.py
"""
import math
import re
import struct
import subprocess
import sys
import tempfile
import zlib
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


def _write_png(path, width, height, rows, has_alpha):
    def chunk(tag, data):
        crc = zlib.crc32(tag + data) & 0xFFFFFFFF
        return struct.pack(">I", len(data)) + tag + data + struct.pack(">I", crc)

    color_type = 6 if has_alpha else 2
    ihdr = struct.pack(">IIBBBBB", width, height, 8, color_type, 0, 0, 0)
    raw = b"".join(b"\x00" + row for row in rows)
    idat = zlib.compress(raw, 9)
    png = b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", ihdr) + chunk(b"IDAT", idat) + chunk(b"IEND", b"")
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_bytes(png)


def _rounded_rect_sd(x, y, cx, cy, half_size, rx):
    inner = half_size - rx
    qx = abs(x - cx) - inner
    qy = abs(y - cy) - inner
    return math.hypot(max(qx, 0.0), max(qy, 0.0)) + min(max(qx, qy), 0.0) - rx


def _clamp01(v):
    return 0.0 if v < 0.0 else (1.0 if v > 1.0 else v)


def _render_spectrum_f_cov(px, py, ox, oy, k, env_lookup, sy_min, sy_max, x_left, x_right_max):
    # Quick bounding reject/accept before 4x4 subpixel supersampling
    if px + 1.0 < x_left or px > x_right_max or py + 1.0 < sy_min or py > sy_max:
        return 0.0
    sub_offsets = (0.125, 0.375, 0.625, 0.875)
    hits = 0
    for dy in sub_offsets:
        sy = (py + dy - oy) / k
        if sy < TOP or sy > BOT:
            continue
        r_bound = ox + env_lookup(sy) * k
        x_hi = px + 1.0
        if x_hi <= x_left or px >= r_bound:
            continue
        if px >= x_left and x_hi <= r_bound:
            hits += 4
            continue
        for dx in sub_offsets:
            x = px + dx
            if x_left <= x <= r_bound:
                hits += 1
    return hits / 16.0


def render_app_icons(size=1024):
    res_dir = REPO / "packages/plugin-juce/resources"
    sx0, sy0, sx1, sy1 = SYM_BOX
    cx_sym, cy_sym = (sx0 + sx1) / 2.0, (sy0 + sy1) / 2.0

    # Precompute dense 1D envelope LUT over TOP..BOT (resolution 0.05 unit) for fast O(1) lookup
    lut_step = 0.05
    lut_len = int(round((BOT - TOP) / lut_step)) + 2
    env_lut = [
        STEM_R + sum(a / (1.0 + (((TOP + i * lut_step) - c) / w) ** 2) for c, a, w in PEAKS)
        for i in range(lut_len)
    ]

    def env_lookup(sy):
        idx_f = (sy - TOP) / lut_step
        idx = int(idx_f)
        if idx < 0:
            return env_lut[0]
        if idx >= lut_len - 1:
            return env_lut[-1]
        t = idx_f - idx
        return env_lut[idx] * (1.0 - t) + env_lut[idx + 1] * t

    fg_r, fg_g, fg_b = 61, 242, 255   # #3df2ff
    bg_r, bg_g, bg_b = 7, 11, 17      # #070b11

    # 1. iOS App Icon (1024x1024, opaque RGB, NO alpha channel)
    k_ios = size * 0.74 / 256.0
    ox_ios = size / 2.0 - cx_sym * k_ios
    oy_ios = size / 2.0 - cy_sym * k_ios - size * 0.01
    x_l_ios = ox_ios + STEM_L * k_ios
    x_r_ios = ox_ios + sx1 * k_ios + 8.0
    y_t_ios = oy_ios + TOP * k_ios
    y_b_ios = oy_ios + BOT * k_ios

    ios_rows = []
    bg_px_rgb = bytes((bg_r, bg_g, bg_b))
    for py in range(size):
        if py + 1 < y_t_ios or py > y_b_ios:
            ios_rows.append(bg_px_rgb * size)
            continue
        row = bytearray(size * 3)
        for px in range(size):
            cov = _render_spectrum_f_cov(px, py, ox_ios, oy_ios, k_ios, env_lookup, y_t_ios, y_b_ios, x_l_ios, x_r_ios)
            off = px * 3
            if cov == 0.0:
                row[off] = bg_r
                row[off + 1] = bg_g
                row[off + 2] = bg_b
            elif cov == 1.0:
                row[off] = fg_r
                row[off + 1] = fg_g
                row[off + 2] = fg_b
            else:
                inv = 1.0 - cov
                row[off] = int(round(bg_r * inv + fg_r * cov))
                row[off + 1] = int(round(bg_g * inv + fg_g * cov))
                row[off + 2] = int(round(bg_b * inv + fg_b * cov))
        ios_rows.append(bytes(row))
    _write_png(res_dir / "AppIcon-iOS.png", size, size, ios_rows, has_alpha=False)

    # 2. macOS App Icon (1024x1024, straight RGBA, HIG 824x824 rounded square + soft shadow + rim)
    tile_size = 824.0
    half_tile = tile_size / 2.0
    rx_tile = 185.0
    cx_tile = size / 2.0
    cy_tile = size / 2.0
    cy_shadow = 524.0

    k_mac = tile_size * 0.74 / 256.0
    ox_mac = cx_tile - cx_sym * k_mac
    oy_mac = cy_tile - cy_sym * k_mac - tile_size * 0.01
    x_l_mac = ox_mac + STEM_L * k_mac
    x_r_mac = ox_mac + sx1 * k_mac + 8.0
    y_t_mac = oy_mac + TOP * k_mac
    y_b_mac = oy_mac + BOT * k_mac

    mac_rows = []
    for py in range(size):
        yc = py + 0.5
        t_grad = _clamp01((yc - (cy_tile - half_tile)) / tile_size)
        base_r = 13.0 * (1.0 - t_grad) + 7.0 * t_grad   # #0d1626 -> #070b11
        base_g = 22.0 * (1.0 - t_grad) + 11.0 * t_grad
        base_b = 38.0 * (1.0 - t_grad) + 17.0 * t_grad
        in_sym_y = not (py + 1 < y_t_mac or py > y_b_mac)

        row = bytearray(size * 4)
        for px in range(size):
            xc = px + 0.5
            sd_tile = _rounded_rect_sd(xc, yc, cx_tile, cy_tile, half_tile, rx_tile)
            tile_a = _clamp01(0.5 - sd_tile)

            sd_sh = _rounded_rect_sd(xc, yc, cx_tile, cy_shadow, half_tile, rx_tile)
            sh_a = 0.36 if sd_sh <= 0.0 else 0.36 * math.exp(-((sd_sh / 22.0) ** 2))
            if sh_a < 0.002:
                sh_a = 0.0

            if tile_a <= 0.0 and sh_a <= 0.0:
                continue

            if tile_a > 0.0:
                # Inner 2.5px subtle rim (#223654 = 34, 54, 84) so the dark tile reads on dark docks too
                rim_t = _clamp01(1.0 - max(0.0, (-sd_tile) - 2.2)) if sd_tile < 0.0 else 1.0
                tr = base_r * (1.0 - rim_t) + 34.0 * rim_t
                tg = base_g * (1.0 - rim_t) + 54.0 * rim_t
                tb = base_b * (1.0 - rim_t) + 84.0 * rim_t

                if in_sym_y:
                    cov = _render_spectrum_f_cov(
                        px, py, ox_mac, oy_mac, k_mac, env_lookup, y_t_mac, y_b_mac, x_l_mac, x_r_mac
                    )
                    if cov > 0.0:
                        inv = 1.0 - cov
                        tr = tr * inv + fg_r * cov
                        tg = tg * inv + fg_g * cov
                        tb = tb * inv + fg_b * cov
            else:
                tr, tg, tb = 0.0, 0.0, 0.0

            # Porter-Duff "over" of tile over black drop shadow in premultiplied, then unpremultiply
            out_a = tile_a + sh_a * (1.0 - tile_a)
            if out_a <= 0.001:
                continue
            pr = tr * tile_a
            pg = tg * tile_a
            pb = tb * tile_a
            off = px * 4
            row[off] = min(255, int(round(pr / out_a)))
            row[off + 1] = min(255, int(round(pg / out_a)))
            row[off + 2] = min(255, int(round(pb / out_a)))
            row[off + 3] = min(255, int(round(out_a * 255.0)))
        mac_rows.append(bytes(row))
    _write_png(res_dir / "AppIcon-macOS.png", size, size, mac_rows, has_alpha=True)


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
    render_app_icons()
    print("wrote", ", ".join(sorted(out)), "+ brandMarks.ts + favicon.svg + AppIcon-{iOS,macOS}.png")


if __name__ == "__main__":
    main()
