#!/usr/bin/env python3
"""
Validate FormantForge Stage 4 (Unbaffled Pade-KHI acoustic radiation directivity & ABX audio)
against Stanford RealImpact `67_IronPlate` using HTTP Range partial ZIP streaming (~18 MB of 2.3 GB).

Uses Python 3 standard library + curl only.
"""

from __future__ import annotations

import ast
import json
import math
from pathlib import Path
import struct
import subprocess
import time
import wave
import zlib

ROOT = Path(__file__).resolve().parents[2]
CACHE_DIR = ROOT / "build" / "validation" / "realimpact_67_IronPlate"
ABX_DIR = CACHE_DIR / "abx"
MICS_DIR = CACHE_DIR / "mics"
MEASURE_BIN = ROOT / "build" / "core-release" / "packages" / "core-cpp" / "formant_measure"
ZIP_URL = "http://downloads.cs.stanford.edu/viscam/RealImpact/67_IronPlate.zip"


def fetch_range(start: int, end: int) -> bytes:
    """Fetch inclusive HTTP byte range [start, end] with retry on transient 503."""
    for attempt in range(5):
        res = subprocess.run(
            ["curl", "-fSL", "--max-time", "60", "-r", f"{start}-{end}", ZIP_URL],
            capture_output=True,
        )
        if res.returncode == 0:
            return res.stdout
        time.sleep(1.5 * (attempt + 1))
    raise RuntimeError(f"Failed HTTP range {start}-{end}: {res.stderr.decode('utf-8', 'replace')}")


def get_zip_directory() -> tuple[int, dict[str, tuple[int, int, int, int]]]:
    """Read ZIP Content-Length + Central Directory via HTTP Range (no full download)."""
    cd_cache = CACHE_DIR / "zip_directory.json"
    if cd_cache.exists():
        obj = json.loads(cd_cache.read_text())
        return obj["totalSize"], {k: tuple(v) for k, v in obj["entries"].items()}

    head = subprocess.run(["curl", "-sIL", "--max-time", "20", ZIP_URL], capture_output=True, text=True, check=True)
    total_size = 0
    for line in head.stdout.splitlines():
        if line.lower().startswith("content-length:"):
            total_size = int(line.split(":", 1)[1].strip())
    if total_size <= 0:
        raise RuntimeError(f"Could not determine Content-Length from headers:\n{head.stdout}")

    tail_len = min(65536, total_size)
    tail_start = total_size - tail_len
    tail = fetch_range(tail_start, total_size - 1)
    eocd = tail.rfind(b"PK\x05\x06")
    if eocd < 0:
        raise RuntimeError("EOCD not found in last 64 KB")
    cd_size, cd_off = struct.unpack_from("<II", tail, eocd + 12)
    rel = cd_off - tail_start
    cd = tail[rel : rel + cd_size] if rel >= 0 else fetch_range(cd_off, cd_off + cd_size - 1)

    entries: dict[str, tuple[int, int, int, int]] = {}
    p = 0
    while p + 46 <= len(cd) and cd[p : p + 4] == b"PK\x01\x02":
        method = struct.unpack_from("<H", cd, p + 10)[0]
        csize, usize, nlen, elen, clen = struct.unpack_from("<IIHHH", cd, p + 20)
        lh_off = struct.unpack_from("<I", cd, p + 42)[0]
        name = cd[p + 46 : p + 46 + nlen].decode("utf-8", "replace")
        entries[name] = (method, csize, usize, lh_off)
        p += 46 + nlen + elen + clen

    cd_cache.write_text(json.dumps({"totalSize": total_size, "entries": entries}, indent=2))
    return total_size, entries


def extract_zip_entry(entry_info: tuple[int, int, int, int]) -> bytes:
    """Fetch and decompress one full small ZIP entry via HTTP Range."""
    method, csize, _usize, lh_off = entry_info
    blob = fetch_range(lh_off, lh_off + 30 + 256 + csize - 1)
    if blob[:4] != b"PK\x03\x04":
        raise RuntimeError(f"Bad local header signature at {lh_off}")
    fn_len, ex_len = struct.unpack_from("<HH", blob, 26)
    payload_start = 30 + fn_len + ex_len
    comp = blob[payload_start : payload_start + csize]
    if method == 0:
        return comp
    if method == 8:
        return zlib.decompress(comp, -15)
    raise RuntimeError(f"Unsupported ZIP compression method {method}")


def parse_npy(raw: bytes) -> tuple[tuple[int, ...], str, bytes, int]:
    """Parse NumPy .npy v1/v2 header; return (shape, descr, raw_payload_bytes, data_offset)."""
    if raw[:6] != b"\x93NUMPY":
        raise RuntimeError("Invalid NPY magic")
    major = raw[6]
    if major == 1:
        hlen = struct.unpack_from("<H", raw, 8)[0]
        hoff = 10
    else:
        hlen = struct.unpack_from("<I", raw, 8)[0]
        hoff = 12
    hdr = ast.literal_eval(raw[hoff : hoff + hlen].decode("latin1").strip())
    data_off = hoff + hlen
    return tuple(hdr["shape"]), str(hdr["descr"]), raw[data_off:], data_off


def unpack_npy_array(raw: bytes) -> tuple[tuple[int, ...], list]:
    shape, descr, payload, _ = parse_npy(raw)
    total = 1
    for dim in shape:
        total *= dim
    fmt_char = {"<f4": "f", "<f8": "d", "<i4": "i", "<i8": "q"}[descr]
    vals = list(struct.unpack_from(f"<{total}{fmt_char}", payload, 0))
    return shape, vals


def stream_first_recordings(entry_info: tuple[int, int, int, int], num_rows: int = 15) -> tuple[tuple[int, ...], list[list[float]]]:
    """Stream just enough compressed bytes from deconvolved_0db.npy to decode the first num_rows recordings."""
    method, csize, _usize, lh_off = entry_info
    if method != 8:
        raise RuntimeError(f"Expected deflate method 8 for deconvolved_0db.npy, got {method}")

    hdr_probe = fetch_range(lh_off, lh_off + 256)
    fn_len, ex_len = struct.unpack_from("<HH", hdr_probe, 26)
    stream_start = lh_off + 30 + fn_len + ex_len
    stream_end = stream_start + csize - 1

    decomp = zlib.decompressobj(-15)
    out = bytearray()
    chunk_bytes = 2 * 1024 * 1024
    cur = stream_start
    needed_total = None
    shape: tuple[int, ...] = ()
    itemsize = 4
    fmt_char = "f"
    data_off = 0

    while cur <= stream_end:
        hi = min(stream_end, cur + chunk_bytes - 1)
        print(f"  Streaming deconvolved_0db.npy bytes {cur - stream_start}..{hi - stream_start} ...", flush=True)
        comp_chunk = fetch_range(cur, hi)
        out.extend(decomp.decompress(comp_chunk))
        cur = hi + 1

        if needed_total is None and len(out) >= 256:
            try:
                shape, descr, _, data_off = parse_npy(bytes(out[:4096]))
                itemsize = 4 if "4" in descr else 8
                fmt_char = "f" if itemsize == 4 else "d"
                cols = shape[1]
                needed_total = data_off + num_rows * cols * itemsize
                print(f"  deconvolved_0db shape={shape}, descr={descr}, need={needed_total} bytes", flush=True)
            except Exception:
                pass

        if needed_total is not None and len(out) >= needed_total:
            break

    if needed_total is None or len(out) < needed_total:
        raise RuntimeError("Failed to stream enough bytes for deconvolved_0db.npy rows")

    cols = shape[1]
    rows: list[list[float]] = []
    for r in range(num_rows):
        off = data_off + r * cols * itemsize
        rows.append(list(struct.unpack_from(f"<{cols}{fmt_char}", out, off)))
    return shape, rows


def write_wav_pcm24(path: Path, samples: list[float], sample_rate: int = 48000) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    max_int = (1 << 23) - 1
    buf = bytearray(len(samples) * 3)
    for idx, x in enumerate(samples):
        v = max(-1.0, min(1.0, x))
        q = int(round(v * max_int))
        if q < 0:
            q += 1 << 24
        off = idx * 3
        buf[off] = q & 0xFF
        buf[off + 1] = (q >> 8) & 0xFF
        buf[off + 2] = (q >> 16) & 0xFF
    with wave.open(str(path), "wb") as wf:
        wf.setnchannels(1)
        wf.setsampwidth(3)
        wf.setframerate(sample_rate)
        wf.writeframes(bytes(buf))


def parse_obj_bbox(obj_path: Path) -> tuple[list[float], list[float], list[float], float]:
    bmin = [1e30, 1e30, 1e30]
    bmax = [-1e30, -1e30, -1e30]
    vcount = 0
    for line in obj_path.read_text(errors="replace").splitlines():
        if line.startswith("v "):
            parts = line.split()
            if len(parts) >= 4:
                x, y, z = float(parts[1]), float(parts[2]), float(parts[3])
                bmin = [min(bmin[i], val) for i, val in enumerate((x, y, z))]
                bmax = [max(bmax[i], val) for i, val in enumerate((x, y, z))]
                vcount += 1
    center = [0.5 * (bmin[i] + bmax[i]) for i in range(3)]
    ext = [bmax[i] - bmin[i] for i in range(3)]
    print(f"OBJ parsed: {vcount} vertices, raw ext = {[round(e*1000, 2) for e in ext]} mm, center = {[round(c, 5) for c in center]}")
    return bmin, bmax, center, max(ext)


def main() -> int:
    if not MEASURE_BIN.exists():
        print(f"ERROR: {MEASURE_BIN} not found. Build core-release first.")
        return 1

    CACHE_DIR.mkdir(parents=True, exist_ok=True)
    ABX_DIR.mkdir(parents=True, exist_ok=True)
    MICS_DIR.mkdir(parents=True, exist_ok=True)

    _, entries = get_zip_directory()

    # Cache metadata + mesh locally (~600 KB)
    meta_files = [
        "transformed.obj",
        "listenerXYZ.npy",
        "vertexXYZ.npy",
        "angle.npy",
        "distance.npy",
        "micID.npy",
        "vertexID.npy",
    ]
    for name in meta_files:
        dest = CACHE_DIR / name
        if not dest.exists():
            print(f"Fetching 67_IronPlate/preprocessed/{name} ...", flush=True)
            dest.write_bytes(extract_zip_entry(entries[f"67_IronPlate/preprocessed/{name}"]))

    recordings_cache = CACHE_DIR / "first15_deconvolved.json"
    if recordings_cache.exists():
        first15 = json.loads(recordings_cache.read_text())
    else:
        shape, first15 = stream_first_recordings(entries["67_IronPlate/preprocessed/deconvolved_0db.npy"], 15)
        recordings_cache.write_text(json.dumps(first15))

    _, listener_vals = unpack_npy_array((CACHE_DIR / "listenerXYZ.npy").read_bytes())
    _, vertex_vals = unpack_npy_array((CACHE_DIR / "vertexXYZ.npy").read_bytes())
    _, angle_vals = unpack_npy_array((CACHE_DIR / "angle.npy").read_bytes())
    _, dist_vals = unpack_npy_array((CACHE_DIR / "distance.npy").read_bytes())

    obj_path = CACHE_DIR / "transformed.obj"
    _bmin, _bmax, raw_center, max_dim = parse_obj_bbox(obj_path)
    # ObjStlLoader centers at rawBox.center() and scales so max_dim == size_m (keep 1:1 meters)
    strike_centered = [vertex_vals[i] - raw_center[i] for i in range(3)]
    mics_centered = [[listener_vals[r * 3 + i] - raw_center[i] for i in range(3)] for r in range(15)]

    mics_csv = CACHE_DIR / "mics.csv"
    with mics_csv.open("w") as f:
        for r, mc in enumerate(mics_centered):
            f.write(f"{r},{mc[0]:.6f},{mc[1]:.6f},{mc[2]:.6f}\n")

    print(f"\nMeasurement #0..14 metadata: angle={angle_vals[0]} deg, distance={dist_vals[0]} mm")
    print(f"Strike (centered): {[round(v, 4) for v in strike_centered]} m")
    print(f"Mic 07 (center gantry): {[round(v, 4) for v in mics_centered[7]]} m (dist={math.sqrt(sum(c*c for c in mics_centered[7])):.4f} m)")

    # Write all 15 RealImpact anechoic recordings at ONE shared scale so inter-mic levels are exact
    global_peak = max(max(abs(s) for s in row) for row in first15)
    shared_scale = 0.75 / max(global_peak, 1e-12)
    lead_zeros = [0.0] * int(0.25 * 48000)

    mic_analyses = []
    for r in range(15):
        wav_p = MICS_DIR / f"real_mic_{r:02d}.wav"
        json_p = MICS_DIR / f"real_mic_{r:02d}.json"
        scaled = lead_zeros + [s * shared_scale for s in first15[r]]
        write_wav_pcm24(wav_p, scaled, 48000)
        res = subprocess.run(
            [
                str(MEASURE_BIN),
                "analyze",
                str(wav_p),
                "--fmin",
                "80",
                "--fmax",
                "8000",
                "--snr",
                "12",
                "--json",
                str(json_p),
            ],
            capture_output=True,
            text=True,
        )
        if res.returncode != 0:
            raise RuntimeError(f"analyze failed for mic {r}: {res.stderr}")
        mic_analyses.append(json.loads(json_p.read_text()))

    # Save ABX-ready peak-normalized real Mic 07 alongside FormantForge render of the same object + strike + mic 07
    mic07_raw = first15[7]
    mic07_peak = max(abs(s) for s in mic07_raw)
    real_abx_wav = ABX_DIR / "real_ironplate_mic07.wav"
    write_wav_pcm24(real_abx_wav, lead_zeros + [s * (0.75 / max(mic07_peak, 1e-12)) for s in mic07_raw], 48000)

    model_abx_wav = ABX_DIR / "model_ironplate_mic07.wav"
    model_json = CACHE_DIR / "model_ironplate_rad.json"
    render_cmd = [
        str(MEASURE_BIN),
        "render-obj",
        str(obj_path),
        str(model_abx_wav),
        "--material",
        "steel",
        "--size-m",
        f"{max_dim:.6f}",
        "--voxel-res",
        "14",
        "--strike",
        f"{strike_centered[0]:.6f},{strike_centered[1]:.6f},{strike_centered[2]:.6f}",
        "--mic",
        f"{mics_centered[7][0]:.6f},{mics_centered[7][1]:.6f},{mics_centered[7][2]:.6f}",
        "--mics",
        str(mics_csv),
        "--modes",
        "32",
        "--seconds",
        "2.5",
        "--json",
        str(model_json),
    ]
    res = subprocess.run(render_cmd, capture_output=True, text=True)
    if res.returncode != 0:
        raise RuntimeError(f"render-obj failed: {res.stderr}\n{res.stdout}")
    print("\n" + res.stdout.strip())
    model_data = json.loads(model_json.read_text())

    # Identify top dominant real modes from center Mic 07
    center_modes = [m for m in mic_analyses[7]["modes"] if not m["stationary"]]
    center_modes_sorted = sorted(center_modes, key=lambda m: m["levelDb"], reverse=True)
    print("\n--- Top 8 RealImpact `67_IronPlate` modes measured at center Mic 07 ---")
    for m in center_modes_sorted[:8]:
        t60 = f"{m['t60Sec']:.2f} s" if m["decayValid"] else "-"
        print(f"  {m['frequencyHz']:8.2f} Hz  level={m['levelDb']:+6.2f} dB  sigma={m['sigma']:6.2f}/s  T60={t60}")

    print("\n--- First 8 FormantForge voxel-FEM modes (steel default, no tuning) ---")
    for idx, md in enumerate(model_data["modes"][:8], 1):
        print(f"  Mode {idx:2d}: {md['frequencyHz']:8.2f} Hz  sigma={md['dampingRate']:6.3f}/s  mic07_tr={md['micTransfers'][7]:.4f}")

    # Rank real modes by median amplitude across all 15 mics so an edge-on null at Mic 07 doesn't hide the main lobe mode.
    def find_amp_near(an: dict, target_hz: float) -> float:
        best_a = 0.0
        best_df = 1e9
        for m in an["modes"]:
            df = abs(m["frequencyHz"] - target_hz)
            if df < 25.0 and df < best_df:
                best_df = df
                best_a = m.get("amplitude", 0.0)
        return best_a

    # Collect distinct candidate frequencies from Mic 07 & Mic 08
    cand_freqs: list[float] = []
    for m in mic_analyses[7]["modes"] + mic_analyses[8]["modes"]:
        if m["stationary"]:
            continue
        f = m["frequencyHz"]
        if not any(abs(f - cf) < 25.0 for cf in cand_freqs):
            cand_freqs.append(f)

    scored = []
    for f in cand_freqs:
        amps = [find_amp_near(an, f) for an in mic_analyses]
        present = sum(1 for a in amps if a > 0.0)
        mean_a = sum(amps) / len(amps)
        scored.append((present, mean_a, f))
    scored.sort(key=lambda t: (t[0], t[1]), reverse=True)
    probe_freqs = [t[2] for t in scored[:2]]

    for target_hz in probe_freqs:
        best_mod_idx = min(range(len(model_data["modes"])), key=lambda k: abs(model_data["modes"][k]["frequencyHz"] - target_hz))
        best_mod = model_data["modes"][best_mod_idx]
        print(f"\n--- Stage 4 Directivity Curve (Real {target_hz:.1f} Hz vs Model {best_mod['frequencyHz']:.1f} Hz, dB rel Mic 07) ---")
        print("Mic  Pos_Z[m]  Dist[m]   Real_Amp     Model_Tr     Real_dB   Model_dB   Diff_dB")
        ref_real_a = find_amp_near(mic_analyses[7], target_hz)
        ref_mod_tr = best_mod["micTransfers"][7]
        for r in range(15):
            ra = find_amp_near(mic_analyses[r], target_hz)
            mt = best_mod["micTransfers"][r]
            mc = mics_centered[r]
            dist = math.sqrt(sum(c * c for c in mc))
            r_db = 20.0 * math.log10(ra / ref_real_a) if (ra > 0 and ref_real_a > 0) else float("nan")
            m_db = 20.0 * math.log10(mt / ref_mod_tr) if (mt > 0 and ref_mod_tr > 0) else float("nan")
            diff = r_db - m_db if (math.isfinite(r_db) and math.isfinite(m_db)) else float("nan")
            print(f" {r:2d}   {mc[2]:+6.3f}    {dist:5.3f}   {ra:10.6f}   {mt:10.5f}   {r_db:+6.2f}    {m_db:+6.2f}    {diff:+6.2f}")

    print("\n--- ABX Listening Pair Ready ---")
    print(f"  Real (RealImpact anechoic Mic 07): {real_abx_wav}")
    print(f"  Model (FormantForge Stage 2-4):    {model_abx_wav}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
