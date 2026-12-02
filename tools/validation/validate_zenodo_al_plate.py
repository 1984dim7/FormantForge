#!/usr/bin/env python3
"""
Validate FormantForge Stages 1-3 against real experimental impact data:
Zenodo 6813857 ("Impact hammer test of an Aluminium 6082 T6 plate, 260 x 246 x 1.5 mm, free boundary conditions").

Uses Python 3 standard library only (downloads .tdms files to build/validation/zenodo_6813857/).
"""

from __future__ import annotations

import json
import math
import os
from pathlib import Path
import struct
import subprocess
import urllib.request
import wave

ROOT = Path(__file__).resolve().parents[2]
DATA_DIR = ROOT / "build" / "validation" / "zenodo_6813857"
OUT_DIR = DATA_DIR / "results"
SPEC_PATH = ROOT / "docs" / "validation" / "examples" / "zenodo-al6082-plate.json"
MEASURE_BIN = ROOT / "build" / "core-release" / "packages" / "core-cpp" / "formant_measure"

POINTS = [
    (1, 0.00, 0.00, "corner (0, 0)"),
    (3, 0.50, 0.00, "edge-mid (0.5, 0)"),
    (5, 1.00, 0.00, "sensor corner (1, 0)"),
    (8, 0.50, 0.25, "mid-quarter (0.5, 0.25)"),
    (13, 0.50, 0.50, "center (0.5, 0.5)"),
    (18, 0.50, 0.75, "mid-3/4 (0.5, 0.75)"),
    (25, 1.00, 1.00, "opp corner (1, 1)"),
]


def read_tdms_two_channels(tdms_path: Path) -> tuple[float, list[float], list[float], dict]:
    """Decode NI TDMS v2.0 single/multi-segment float64 waveform file (stdlib only)."""
    data = tdms_path.read_bytes()
    pos = 0
    channels: dict[str, list[float]] = {}
    chan_meta: dict[str, dict] = {}
    active_raw_order: list[str] = []
    all_raw_channels: list[str] = []

    while pos + 28 <= len(data):
        tag, toc, ver, next_off, raw_off = struct.unpack_from("<4sIIQQ", data, pos)
        if tag != b"TDSm":
            raise ValueError(f"{tdms_path}: bad TDMS tag {tag!r} at {pos}")

        meta_start = pos + 28
        raw_start = pos + 28 + raw_off
        seg_end = pos + 28 + next_off if next_off != 0xFFFFFFFFFFFFFFFF else len(data)
        p = meta_start

        if toc & (1 << 1):  # kTocMetaData
            num_obj = struct.unpack_from("<I", data, p)[0]
            p += 4
            if toc & (1 << 2):  # kTocNewObjList
                active_raw_order = []
            for _ in range(num_obj):
                plen = struct.unpack_from("<I", data, p)[0]
                p += 4
                obj_path = data[p : p + plen].decode("utf-8", "replace")
                p += plen
                raw_idx = struct.unpack_from("<I", data, p)[0]
                p += 4

                meta = chan_meta.setdefault(obj_path, {"props": {}})
                if raw_idx == 0xFFFFFFFF:
                    pass
                elif raw_idx == 0x00000000:
                    if obj_path not in active_raw_order and "dtype" in meta:
                        active_raw_order.append(obj_path)
                else:
                    dtype, dim, nval = struct.unpack_from("<IIQ", data, p)
                    p += 16
                    meta["dtype"] = dtype
                    meta["dim"] = dim
                    meta["nval"] = nval
                    if obj_path not in active_raw_order:
                        active_raw_order.append(obj_path)
                    if obj_path not in all_raw_channels:
                        all_raw_channels.append(obj_path)

                nprops = struct.unpack_from("<I", data, p)[0]
                p += 4
                for _ in range(nprops):
                    klen = struct.unpack_from("<I", data, p)[0]
                    p += 4
                    key = data[p : p + klen].decode("utf-8", "replace")
                    p += klen
                    pdtype = struct.unpack_from("<I", data, p)[0]
                    p += 4
                    if pdtype == 0x20:  # string
                        slen = struct.unpack_from("<I", data, p)[0]
                        p += 4
                        val = data[p : p + slen].decode("utf-8", "replace")
                        p += slen
                    elif pdtype == 10:  # float64
                        val = struct.unpack_from("<d", data, p)[0]
                        p += 8
                    elif pdtype == 9:  # float32
                        val = struct.unpack_from("<f", data, p)[0]
                        p += 4
                    elif pdtype == 0x44:  # timestamp
                        val = struct.unpack_from("<qQ", data, p)
                        p += 16
                    elif pdtype == 3:
                        val = struct.unpack_from("<i", data, p)[0]
                        p += 4
                    elif pdtype == 7:
                        val = struct.unpack_from("<I", data, p)[0]
                        p += 4
                    elif pdtype == 0x21:  # bool
                        val = bool(struct.unpack_from("<B", data, p)[0])
                        p += 1
                    else:
                        raise ValueError(f"Unsupported TDMS property dtype {pdtype} for {key}")
                    meta["props"][key] = val

        if toc & (1 << 3):  # kTocRawData
            if toc & (1 << 5):  # interleaved
                raise ValueError("Interleaved TDMS raw layout not implemented")
            rp = raw_start
            while rp < seg_end:
                advanced = False
                for obj_path in active_raw_order:
                    meta = chan_meta[obj_path]
                    nval = meta.get("nval", 0)
                    dtype = meta.get("dtype", 0)
                    if nval <= 0:
                        continue
                    if dtype == 10:  # float64
                        nbytes = nval * 8
                        vals = list(struct.unpack_from(f"<{nval}d", data, rp))
                    elif dtype == 9:  # float32
                        nbytes = nval * 4
                        vals = list(struct.unpack_from(f"<{nval}f", data, rp))
                    else:
                        raise ValueError(f"Unsupported TDMS raw dtype {dtype}")
                    channels.setdefault(obj_path, []).extend(vals)
                    rp += nbytes
                    advanced = True
                if not advanced:
                    break

        pos = seg_end

    if len(all_raw_channels) < 2:
        raise ValueError(f"{tdms_path}: expected >=2 channels, got {all_raw_channels}")

    ch0_path, ch1_path = all_raw_channels[0], all_raw_channels[1]
    wf_inc = chan_meta[ch1_path]["props"].get("wf_increment", 0.0001171875)
    fs_exact = 1.0 / float(wf_inc)
    return fs_exact, channels[ch0_path], channels[ch1_path], chan_meta[ch1_path]["props"]


def compute_impulse_ns(force_n: list[float], fs: float) -> tuple[float, float]:
    """Compute hammer impulse integral [N*s] and peak force [N] above baseline."""
    n = len(force_n)
    if n == 0:
        return 0.0, 0.0
    # Baseline from quiet tail after contact (last 20% of recording)
    tail = force_n[int(0.8 * n) :]
    dc = sum(tail) / len(tail)
    shifted = [f - dc for f in force_n]
    peak_idx = max(range(min(n, int(0.2 * fs))), key=lambda i: shifted[i])
    peak_val = shifted[peak_idx]
    # Integrate contiguous pulse window around peak where force > 1% of peak (typically ~1-4 ms)
    lo = peak_idx
    while lo > 0 and shifted[lo - 1] > 0.005 * peak_val:
        lo -= 1
    hi = peak_idx
    while hi + 1 < n and shifted[hi + 1] > 0.005 * peak_val:
        hi += 1
    # Guard +- 1 sample
    lo = max(0, lo - 1)
    hi = min(n - 1, hi + 1)
    impulse = sum(shifted[lo : hi + 1]) / fs
    return impulse, peak_val


def write_wav_pcm24(path: Path, samples: list[float], sample_rate: int) -> None:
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


def main() -> int:
    if not MEASURE_BIN.exists():
        print(f"ERROR: {MEASURE_BIN} not found. Build core-release first.")
        return 1

    DATA_DIR.mkdir(parents=True, exist_ok=True)
    OUT_DIR.mkdir(parents=True, exist_ok=True)

    raw_records = []
    for pt, u, v, label in POINTS:
        fname = f"Waveforms Point{pt:02d}.tdms"
        tdms_path = DATA_DIR / fname
        if not tdms_path.exists() or tdms_path.stat().st_size < 1024:
            url = f"https://zenodo.org/api/records/6813857/files/Waveforms%20Point{pt:02d}.tdms/content"
            print(f"Downloading {fname} ...", flush=True)
            subprocess.run(["curl", "-fSL", "--max-time", "30", url, "-o", str(tdms_path)], check=True)

        fs_exact, force_n, accel_g, props = read_tdms_two_channels(tdms_path)
        impulse, peak_n = compute_impulse_ns(force_n, fs_exact)
        tail_a = accel_g[int(0.8 * len(accel_g)) :]
        dc_a = sum(tail_a) / len(tail_a)
        norm_accel = [(a - dc_a) / max(impulse, 1e-9) for a in accel_g]
        peak_norm = max(abs(a) for a in norm_accel)
        raw_records.append((pt, u, v, label, fs_exact, impulse, peak_n, peak_norm, norm_accel))

    # Single common scale across all 7 points so formant_measure levelDb reflects true impulse-normalized mobility [dB]
    global_peak = max(r[7] for r in raw_records)
    global_scale = 0.75 / max(global_peak, 1e-12)
    fs_exact0 = raw_records[0][4]
    fs_wav = int(round(fs_exact0))
    fs_err_pct = 100.0 * (fs_wav / fs_exact0 - 1.0)
    lead_zeros = [0.0] * int(round(0.25 * fs_wav))  # 0.25 s clean silence before trigger

    print("\n=== Zenodo 6813857: Aluminium 6082-T6 Free Plate (260 x 246 x 1.50 mm) ===")
    print(f"TDMS sample rate: exact {fs_exact0:.6f} Hz -> WAV integer {fs_wav} Hz (rounding offset {fs_err_pct:+.4f}%)")
    print(f"Global impulse-normalized accelerometer scale: {global_scale:.6e} (1 / (g / N*s))\n")

    summaries = []
    for pt, u, v, label, fs_exact, impulse, peak_n, peak_norm, norm_accel in raw_records:
        wav_path = OUT_DIR / f"point_{pt:02d}.wav"
        json_path = OUT_DIR / f"point_{pt:02d}_compare.json"
        scaled = lead_zeros + [a * global_scale for a in norm_accel]
        write_wav_pcm24(wav_path, scaled, fs_wav)

        cmd = [
            str(MEASURE_BIN),
            "compare",
            str(wav_path),
            str(SPEC_PATH),
            "--physical-damping",
            "--strike",
            f"{u:.4f},{v:.4f}",
            "--sensor",
            "1.0,0.0",
            "--fmin",
            "30",
            "--fmax",
            "3500",
            "--json",
            str(json_path),
        ]
        res = subprocess.run(cmd, capture_output=True, text=True)
        if res.returncode != 0:
            print(f"Point {pt:02d} FAILED: {res.stderr}")
            return 1

        report = json.loads(json_path.read_text())
        summaries.append((pt, u, v, label, impulse, peak_n, report))

    # Stage 1 & 2 table across points
    print("--- Summary per strike point ---")
    print("Pt  Strike(u,v)  Label               Imp[Ns]  Peak[N]  Pairs   f1_meas   f1_mod   f1_err    Scale    Spread   Unmatched")
    for pt, u, v, label, impulse, peak_n, r in summaries:
        matches = r["matches"]
        f1_m = matches[0]["measuredHz"] if matches else 0.0
        f1_p = matches[0]["modelHz"] if matches else 0.0
        f1_err = 100.0 * (f1_m / f1_p - 1.0) if f1_p > 0 else 0.0
        print(
            f"{pt:2d}  ({u:.2f},{v:.2f})  {label:<19s}  {impulse:7.4f}  {peak_n:7.2f}   {len(matches):2d}    "
            f"{f1_m:7.3f}  {f1_p:7.3f}  {f1_err:+6.2f}%  {r['scale']:7.5f}  {r['scaleSpreadPercent']:6.3f}%     "
            f"{len(r['unmatchedMeasuredHz'])}"
        )

    # Detailed mode-by-mode inspection on Point 01 (corner strike: maximally excites all modes!)
    p1 = summaries[0][6]
    print("\n--- Point 01 (Corner 0,0 -> Corner 1,0): Stage 1 & Stage 2 detailed modes ---")
    print(" #   Meas Hz   Model Hz  RatioErr  AfterScale   MeasSigma   ModelSigma   SigmaRatio   T60_meas[s]  ModelLevelDb")
    for idx, m in enumerate(p1["matches"], 1):
        as_is = 100.0 * (m["ratio"] - 1.0)
        sc_err = 100.0 * (m["ratioAfterScale"] - 1.0)
        sig_m = m["sigma"] if m["decayValid"] else float("nan")
        sig_p = m["modelSigma"]
        sig_rat = (sig_m / sig_p) if (m["decayValid"] and sig_p > 0) else float("nan")
        t60_m = m["t60Sec"] if m["decayValid"] else float("nan")
        print(
            f"{idx:2d}  {m['measuredHz']:8.3f}  {m['modelHz']:8.3f}  {as_is:+6.3f}%    {sc_err:+6.3f}%    "
            f"{sig_m:8.4f}    {sig_p:8.4f}     {sig_rat:6.2f}x       {t60_m:7.2f}      {m['modelExcitationDb']:+6.1f} dB"
        )

    # Stage 3: Spatial variation at lowest modes across strike points relative to Point 01
    print("\n--- Stage 3: Strike-position level delta relative to Point 01 (impulse-normalized) ---")
    p1_by_model = {round(m["modelHz"], 1): m for m in p1["matches"]}
    target_modes = [round(m["modelHz"], 1) for m in p1["matches"][:4]]
    for fkey in target_modes:
        m_ref = p1_by_model[fkey]
        print(f"Model mode ~{fkey:.1f} Hz (measured {m_ref['measuredHz']:.2f} Hz):")
        for pt, u, v, label, impulse, peak_n, r in summaries[1:]:
            found = None
            for m in r["matches"]:
                if abs(round(m["modelHz"], 1) - fkey) < 0.5:
                    found = m
                    break
            if found:
                if found.get("amplitude", 0.0) > 0.0 and m_ref.get("amplitude", 0.0) > 0.0:
                    d_meas = 20.0 * math.log10(found["amplitude"] / m_ref["amplitude"])
                else:
                    d_meas = found["levelDb"] - m_ref["levelDb"]
                if found.get("modelResponse", 0.0) > 0.0 and m_ref.get("modelResponse", 0.0) > 0.0:
                    d_mod = 20.0 * math.log10(found["modelResponse"] / m_ref["modelResponse"])
                else:
                    d_mod = found["modelExcitationDb"] - m_ref["modelExcitationDb"]
                err = d_meas - d_mod
                print(f"  Pt{pt:02d} ({u:.2f},{v:.2f}) {label:<19s}: meas {d_meas:+6.2f} dB | model {d_mod:+6.2f} dB | err {err:+6.2f} dB")
            else:
                print(f"  Pt{pt:02d} ({u:.2f},{v:.2f}) {label:<19s}: [not paired / nodal]")

    return 0


if __name__ == "__main__":
    raise SystemExit(main())
