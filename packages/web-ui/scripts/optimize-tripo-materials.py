#!/usr/bin/env python3
"""Optimize Tripo 3D GLB material spheres by downscaling embedded textures to 512x512 JPEG."""
import json
import os
import pathlib
import struct
import subprocess
import sys
import tempfile

ROOT = pathlib.Path(__file__).resolve().parents[3]
SRC_DIR = ROOT / "tripo"
OUT_DIR = ROOT / "packages" / "web-ui" / "public" / "models" / "materials"

TRIPO_MAP = [
    ("04bffc33-dd74-4a9b-8c93-e53957ea9e04.glb", "mat_00_sitka_spruce.glb"),
    ("9e9772c8-e7d5-4cf5-9361-6045597c9cf0.glb", "mat_01_cast_bronze.glb"),
    ("72a25604-0c25-4ff7-aa97-fa6096f25f7a.glb", "mat_02_rosewood.glb"),
    ("fbe8b10e-3e8b-4a55-a2a7-b5344a3cf379.glb", "mat_03_quartz_crystal.glb"),
    ("4787be9e-6219-4017-9f1b-a332567179dd.glb", "mat_04_spring_steel.glb"),
    ("a1f300b3-98bd-4b61-aada-fd152bfa7dca.glb", "mat_05_aluminum.glb"),
    ("ab472533-177a-41d8-9f93-800f1e08fd51.glb", "mat_06_gold_24k.glb"),
    ("4aad0452-48b4-4d3d-b655-c04b77c9692d.glb", "mat_07_obsidian.glb"),
    ("4eab3741-6498-41a1-b6c6-81329bace376.glb", "mat_08_diamond.glb"),
    ("58a6430a-b444-4f75-a1a9-58c611508192.glb", "mat_09_glacial_ice.glb"),
    ("ea17c8de-3d36-4fd6-bebd-151213820619.glb", "mat_10_titanium.glb"),
    ("5db1f33b-1c8a-4770-87f4-c74004833569.glb", "mat_11_grenadilla.glb"),
    ("95f0f096-f7dd-4fee-8dd9-63820ff7c810.glb", "mat_13_red_cedar.glb"),
    ("0d0d6677-90fc-408b-81b1-479324b7b99d.glb", "mat_14_flamed_maple.glb"),
    ("8bac89bc-98d4-4fff-8ce2-c598608aff68.glb", "mat_15_bamboo.glb"),
    ("549c34b5-0f12-452e-a2af-b6c9bf2a364f.glb", "mat_16_brass.glb"),
    ("286452f4-7f88-482b-bf4d-0c579df5b415.glb", "mat_17_copper.glb"),
    ("73a77107-9868-4f03-99e3-d2ee8cfe58f7.glb", "mat_18_porcelain.glb"),
    ("824c8621-753e-4f02-861e-db0f69130e89.glb", "mat_19_cfrp.glb"),
    ("944aa872-a33e-4534-97d4-fc86f240c2b7.glb", "mat_20_cast_iron.glb"),
    ("透明ガラスブロック3Dモデル.glb", "mat_21_acrylic.glb"),
    ("acece08d-b94a-483c-b07f-cf44c1609dd7.glb", "mat_22_beryllium.glb"),
    ("cdaf6064-7830-4f59-911b-3b97e275ef55.glb", "mat_23_tungsten.glb"),
    ("3a867493-abd6-4312-82eb-1f38dbc0cef1.glb", "mat_24_vitreloy.glb"),
    ("0e16a334-44d8-4484-86e5-c4a315ca648b.glb", "mat_25_paulownia.glb"),
    ("9bc45a7b-c4d3-4cdf-b3a7-cc2d9a773e96.glb", "mat_26_lead_crystal.glb"),
    ("f9bbd2ad-e548-46a4-966f-1a8ad5eca257.glb", "mat_27_pure_lead.glb"),
    ("黒い石の3Dモデル.glb", "mat_28_sanukite.glb"),
    ("6a6230a7-07ad-4ef1-a3d4-90a3e4925dbf.glb", "mat_29_meteorite.glb"),
    ("円形金属プレート3Dモデル.glb", "mat_30_silicon.glb"),
    ("19fa173a-31b6-439c-a5f8-f8ed308f7899.glb", "mat_31_rawhide.glb"),
    ("0b26264e-ed23-4713-8189-6d59ffc88255.glb", "mat_32_mammoth_ivory.glb"),
    ("e22de29b-7797-46e3-bf3c-03f0d55078bb.glb", "mat_33_bismuth.glb"),
    ("幾何学的なフラクタル3Dモデル.glb", "mat_34_auxetic.glb"),
    ("874d8420-1549-4df1-b69f-33306a48c1e3.glb", "mat_35_aerogel.glb"),
    ("e375e75c-1102-4a2d-8364-55ed5c423d09.glb", "mat_36_elastomer.glb"),
    ("462ffad7-53d1-47bf-95a0-577885fa6410.glb", "mat_37_pyrolytic_graphite.glb"),
    ("71bf7603-bd5f-46f9-89bf-5abed0cabcf6.glb", "mat_39_uranium_glass.glb"),
]


def downscale_image(raw_bytes: bytes, mime_type: str, tmpdir: str, index: int) -> bytes:
    ext = ".png" if "png" in mime_type else ".jpg"
    src_path = os.path.join(tmpdir, f"in_{index}{ext}")
    dst_path = os.path.join(tmpdir, f"out_{index}.jpg")
    with open(src_path, "wb") as f:
        f.write(raw_bytes)
    subprocess.run(
        [
            "sips",
            "-s",
            "format",
            "jpeg",
            "-s",
            "formatOptions",
            "78",
            "-Z",
            "256",
            src_path,
            "--out",
            dst_path,
        ],
        check=True,
        stdout=subprocess.DEVNULL,
        stderr=subprocess.DEVNULL,
    )
    with open(dst_path, "rb") as f:
        return f.read()


def optimize_glb(src_path: pathlib.Path, dst_path: pathlib.Path) -> tuple[int, int]:
    data = src_path.read_bytes()
    magic, version, total_len = struct.unpack_from("<III", data, 0)
    if magic != 0x46546C67 or version != 2:
        raise ValueError(f"Unsupported GLB header in {src_path}")

    json_len, json_type = struct.unpack_from("<II", data, 12)
    if json_type != 0x4E4F534A:
        raise ValueError(f"Missing JSON chunk in {src_path}")
    gltf = json.loads(data[20 : 20 + json_len].decode("utf-8"))

    bin_header_off = 20 + json_len
    bin_len, bin_type = struct.unpack_from("<II", data, bin_header_off)
    if bin_type != 0x004E4942:
        raise ValueError(f"Missing BIN chunk in {src_path}")
    old_bin = data[bin_header_off + 8 : bin_header_off + 8 + bin_len]

    img_bv_map: dict[int, int] = {}
    for im_idx, im in enumerate(gltf.get("images", [])):
        if "bufferView" in im:
            img_bv_map[im["bufferView"]] = im_idx

    new_bin_parts: list[bytes] = []
    cur_offset = 0
    with tempfile.TemporaryDirectory() as tmpdir:
        for bv_idx, bv in enumerate(gltf.get("bufferViews", [])):
            old_off = bv.get("byteOffset", 0)
            old_len = bv["byteLength"]
            slice_bytes = old_bin[old_off : old_off + old_len]

            if bv_idx in img_bv_map:
                im = gltf["images"][img_bv_map[bv_idx]]
                mime = im.get("mimeType", "image/jpeg")
                slice_bytes = downscale_image(slice_bytes, mime, tmpdir, bv_idx)
                im["mimeType"] = "image/jpeg"

            pad = (-len(slice_bytes)) & 3
            bv["byteOffset"] = cur_offset
            bv["byteLength"] = len(slice_bytes)
            new_bin_parts.append(slice_bytes + (b"\x00" * pad))
            cur_offset += len(slice_bytes) + pad

    new_bin = b"".join(new_bin_parts)
    if gltf.get("buffers"):
        gltf["buffers"][0]["byteLength"] = len(new_bin)

    json_bytes = json.dumps(gltf, separators=(",", ":"), ensure_ascii=False).encode("utf-8")
    json_pad = (-len(json_bytes)) & 3
    json_chunk = json_bytes + (b" " * json_pad)

    total_out = 12 + 8 + len(json_chunk) + 8 + len(new_bin)
    out_bytes = (
        struct.pack("<III", 0x46546C67, 2, total_out)
        + struct.pack("<II", len(json_chunk), 0x4E4F534A)
        + json_chunk
        + struct.pack("<II", len(new_bin), 0x004E4942)
        + new_bin
    )
    dst_path.parent.mkdir(parents=True, exist_ok=True)
    dst_path.write_bytes(out_bytes)
    return len(data), len(out_bytes)


def main() -> None:
    total_before = 0
    total_after = 0
    for src_name, dst_name in TRIPO_MAP:
        src = SRC_DIR / src_name
        dst = OUT_DIR / dst_name
        if not src.exists():
            raise FileNotFoundError(f"Missing Tripo source: {src}")
        b, a = optimize_glb(src, dst)
        total_before += b
        total_after += a
        print(f"{dst_name:28s} {b/1024:7.1f} KB -> {a/1024:7.1f} KB")
    print(f"TOTAL: {total_before/1024/1024:.2f} MB -> {total_after/1024/1024:.2f} MB")
    # The web UI is embedded in every plugin binary, so also quantize the vertex data (tools/materials/README.md).
    subprocess.run(
        [sys.executable, str(ROOT / "tools" / "materials" / "quantize_glb.py"),
         *[str(OUT_DIR / dst) for _, dst in TRIPO_MAP]],
        check=True,
    )


if __name__ == "__main__":
    main()
