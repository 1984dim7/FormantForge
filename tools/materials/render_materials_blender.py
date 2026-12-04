#!/usr/bin/env python3
"""
FormantForge Material Specimen Turntable Batch Renderer (Blender Cycles).

Takes Tripo-exported .glb files from `tools/materials/glb/`, normalizes their
scale/center, lights them in FormantForge's Precision Dark Acoustic Lab studio
(#070b11 ground + softbox key + subtle cyan/amber rim lights), applies physical
optical overrides (IOR / transmission) for transparent materials (diamond,
quartz crystal, glacial ice, optical acrylic), and renders a seamless 360-degree
turntable loop.

Then encodes each specimen with ffmpeg into:
  - <slug>.webp  (256x256 static thumbnail for default UI grid)
  - <slug>.webm  (320x320 VP9, 24fps, 4s seamless loop for Chromium/WebView)
  - <slug>.mp4   (320x320 H.264 yuv420p faststart for Safari/WKWebView/iOS)

Usage (macOS):
  /Applications/Blender.app/Contents/MacOS/Blender --background --python \
    tools/materials/render_materials_blender.py -- \
    --in tools/materials/glb --out tools/materials/out

Options (pass after `--`):
  --in <dir>               Input directory containing .glb files
  --out <dir>              Output directory (default: tools/materials/out)
  --size <px>              Render square resolution in px (default: 512)
  --video-size <px>        Encoded loop video size in px (default: 320)
  --thumb-size <px>        Encoded WebP thumbnail size in px (default: 256)
  --frames <n>             Frames per 360-deg loop (default: 96 = 4.0s @ 24fps)
  --fps <n>                Framerate (default: 24)
  --samples <n>            Cycles samples per frame (default: 48)
  --bg-hex <#rrggbb>       Studio background hex (default: #0d131f)
  --transparent            Render transparent background (alpha WebP / VP9 alpha)
  --no-optical-override    Keep Tripo's original PBR shader on glass/ice/diamond
  --only <slug>            Render only a single matching file stem (for testing)
  --keep-frames            Do not delete temporary PNG frame sequence
"""

from __future__ import annotations

import argparse
import math
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

import bpy
from mathutils import Euler, Vector


OPTICAL_PROFILES: dict[str, dict[str, object]] = {
    "diamond": {
        "base_color": (0.97, 0.99, 1.0, 1.0),
        "ior": 2.417,
        "transmission": 1.0,
        "roughness": 0.02,
        "coat": 1.0,
        "metallic": 0.0,
    },
    "crystal": {
        "base_color": (0.90, 0.97, 1.0, 1.0),
        "ior": 1.544,
        "transmission": 0.96,
        "roughness": 0.05,
        "coat": 0.8,
        "metallic": 0.0,
    },
    "quartz": {
        "base_color": (0.90, 0.97, 1.0, 1.0),
        "ior": 1.544,
        "transmission": 0.96,
        "roughness": 0.05,
        "coat": 0.8,
        "metallic": 0.0,
    },
    "ice": {
        "base_color": (0.76, 0.93, 0.99, 1.0),
        "ior": 1.31,
        "transmission": 0.88,
        "roughness": 0.14,
        "coat": 0.6,
        "metallic": 0.0,
    },
    "acrylic": {
        "base_color": (0.92, 0.97, 1.0, 1.0),
        "ior": 1.49,
        "transmission": 0.98,
        "roughness": 0.02,
        "coat": 0.9,
        "metallic": 0.0,
    },
    "lead-crystal": {
        "base_color": (0.94, 0.98, 1.0, 1.0),
        "ior": 1.70,
        "transmission": 0.98,
        "roughness": 0.02,
        "coat": 1.0,
        "metallic": 0.0,
    },
    "uranium": {
        "base_color": (0.72, 0.96, 0.28, 1.0),
        "ior": 1.52,
        "transmission": 0.92,
        "roughness": 0.04,
        "coat": 0.9,
        "metallic": 0.0,
    },
    "aerogel": {
        "base_color": (0.68, 0.88, 0.98, 1.0),
        "ior": 1.02,
        "transmission": 0.78,
        "roughness": 0.24,
        "coat": 0.1,
        "metallic": 0.0,
    },
}


def hex_to_linear_rgb(hex_color: str) -> tuple[float, float, float]:
    h = hex_color.lstrip("#")
    r = int(h[0:2], 16) / 255.0
    g = int(h[2:4], 16) / 255.0
    b = int(h[4:6], 16) / 255.0

    def srgb_to_linear(c: float) -> float:
        return c / 12.92 if c <= 0.04045 else ((c + 0.055) / 1.055) ** 2.4

    return (srgb_to_linear(r), srgb_to_linear(g), srgb_to_linear(b))


def parse_args() -> argparse.Namespace:
    argv = sys.argv
    if "--" in argv:
        argv = argv[argv.index("--") + 1 :]
    else:
        argv = []

    p = argparse.ArgumentParser(description="Batch render FormantForge material GLBs in Blender Cycles")
    p.add_argument("--in", dest="in_dir", default="tools/materials/glb")
    p.add_argument("--out", dest="out_dir", default="tools/materials/out")
    p.add_argument("--size", type=int, default=512)
    p.add_argument("--video-size", type=int, default=320)
    p.add_argument("--thumb-size", type=int, default=256)
    p.add_argument("--frames", type=int, default=96)
    p.add_argument("--fps", type=int, default=24)
    p.add_argument("--samples", type=int, default=48)
    p.add_argument("--bg-hex", default="#0d131f")
    p.add_argument("--transparent", action="store_true")
    p.add_argument("--no-optical-override", action="store_true")
    p.add_argument("--only", default=None)
    p.add_argument("--keep-frames", action="store_true")
    return p.parse_args(argv)


def configure_cycles(args: argparse.Namespace) -> None:
    scene = bpy.context.scene
    scene.render.engine = "CYCLES"
    scene.cycles.samples = args.samples
    scene.cycles.use_adaptive_sampling = True
    scene.cycles.adaptive_threshold = 0.02
    scene.cycles.use_denoising = True
    scene.cycles.max_bounces = 8
    scene.cycles.diffuse_bounces = 3
    scene.cycles.glossy_bounces = 4
    scene.cycles.transmission_bounces = 8
    scene.cycles.transparent_max_bounces = 8

    # Prefer Apple Silicon Metal GPU if available, otherwise fall back to CPU.
    try:
        prefs = bpy.context.preferences.addons["cycles"].preferences
        for dev_type in ("METAL", "CUDA", "OPTIX"):
            try:
                prefs.compute_device_type = dev_type
                prefs.get_devices()
                gpu_found = False
                for dev in prefs.devices:
                    if dev.type == dev_type:
                        dev.use = True
                        gpu_found = True
                    else:
                        dev.use = False
                if gpu_found:
                    scene.cycles.device = "GPU"
                    print(f"[Cycles] Using GPU backend: {dev_type}", flush=True)
                    break
            except Exception:
                continue
    except Exception:
        scene.cycles.device = "CPU"

    scene.render.resolution_x = args.size
    scene.render.resolution_y = args.size
    scene.render.resolution_percentage = 100
    scene.render.fps = args.fps
    scene.render.image_settings.file_format = "PNG"
    scene.render.image_settings.color_mode = "RGBA" if args.transparent else "RGB"
    scene.render.film_transparent = args.transparent

    # AgX / Filmic tone mapping for crisp specular roll-off on gold/steel/crystal.
    scene.view_settings.view_transform = (
        "AgX" if "AgX" in [i.identifier for i in scene.view_settings.bl_rna.properties["view_transform"].enum_items] else "Filmic"
    )
    scene.view_settings.exposure = 0.15


def build_studio_scene(args: argparse.Namespace) -> tuple[bpy.types.Object, bpy.types.Object]:
    bpy.ops.wm.read_factory_settings(use_empty=True)
    configure_cycles(args)
    scene = bpy.context.scene

    # World background matching FormantForge UI panel surface (#0d131f or #070b11)
    world = bpy.data.worlds.new("AcousticLabWorld")
    scene.world = world
    world.use_nodes = True
    nt = world.node_tree
    nt.nodes.clear()
    bg = nt.nodes.new("ShaderNodeBackground")
    out = nt.nodes.new("ShaderNodeOutputWorld")
    r, g, b = hex_to_linear_rgb(args.bg_hex)
    bg.inputs["Color"].default_value = (r, g, b, 1.0)
    bg.inputs["Strength"].default_value = 0.35 if not args.transparent else 0.25
    nt.links.new(bg.outputs["Background"], out.inputs["Surface"])

    # Camera: 50mm macro product lens, slight 22 deg elevation
    cam_data = bpy.data.cameras.new("StudioCam")
    cam_data.lens = 50.0
    cam_data.sensor_width = 36.0
    cam_obj = bpy.data.objects.new("StudioCam", cam_data)
    scene.collection.objects.link(cam_obj)
    cam_obj.location = Vector((0.0, -3.15, 1.15))
    direction = Vector((0.0, 0.0, 0.0)) - cam_obj.location
    cam_obj.rotation_euler = direction.to_track_quat("-Z", "Y").to_euler()
    scene.camera = cam_obj

    def add_area_light(
        name: str,
        loc: tuple[float, float, float],
        energy: float,
        size: float,
        color: tuple[float, float, float],
        shape: str = "RECTANGLE",
        size_y: float | None = None,
    ) -> None:
        ldata = bpy.data.lights.new(name=name, type="AREA")
        ldata.energy = energy
        ldata.color = color
        ldata.shape = shape
        ldata.size = size
        if shape == "RECTANGLE" and size_y is not None:
            ldata.size_y = size_y
        lobj = bpy.data.objects.new(name=name, object_data=ldata)
        scene.collection.objects.link(lobj)
        lobj.location = Vector(loc)
        d = Vector((0.0, 0.0, 0.0)) - lobj.location
        lobj.rotation_euler = d.to_track_quat("-Z", "Y").to_euler()

    # 1. Softbox key light (neutral-warm white, front-top-left)
    add_area_light("KeySoftbox", (-2.4, -2.2, 2.6), energy=140.0, size=2.4, size_y=1.6, color=(1.0, 0.98, 0.95))
    # 2. Overhead specular strip (defines beveled metal edges during rotation)
    add_area_light("TopStrip", (0.2, -0.4, 3.2), energy=65.0, size=2.8, size_y=0.6, color=(0.95, 0.97, 1.0))
    # 3. Subtle FormantForge Cyan rim (#3df2ff) on back-right silhouette
    add_area_light("CyanRim", (2.6, 1.9, 1.2), energy=55.0, size=1.4, size_y=2.2, color=(0.24, 0.95, 1.0))
    # 4. Subtle Harmonic Amber rim (#f4b860) on back-left low edge
    add_area_light("AmberFill", (-2.3, 1.8, -0.6), energy=32.0, size=1.8, size_y=1.2, color=(0.96, 0.72, 0.38))

    # Turntable root empty
    pivot = bpy.data.objects.new("TurntablePivot", None)
    scene.collection.objects.link(pivot)
    pivot.location = Vector((0.0, 0.0, 0.0))

    return cam_obj, pivot


def match_optical_profile(slug: str) -> dict[str, object] | None:
    low = slug.lower()
    for key, profile in OPTICAL_PROFILES.items():
        if key in low:
            return profile
    return None


def apply_optical_override(mesh_objs: list[bpy.types.Object], profile: dict[str, object]) -> None:
    mat = bpy.data.materials.new(name="AcousticOpticalMaterial")
    mat.use_nodes = True
    nt = mat.node_tree
    bsdf = nt.nodes.get("Principled BSDF")
    if bsdf is None:
        return
    bsdf.inputs["Base Color"].default_value = profile["base_color"]
    bsdf.inputs["Metallic"].default_value = profile["metallic"]
    bsdf.inputs["Roughness"].default_value = profile["roughness"]
    bsdf.inputs["IOR"].default_value = profile["ior"]
    if "Transmission Weight" in bsdf.inputs:
        bsdf.inputs["Transmission Weight"].default_value = profile["transmission"]
    elif "Transmission" in bsdf.inputs:
        bsdf.inputs["Transmission"].default_value = profile["transmission"]
    if "Coat Weight" in bsdf.inputs:
        bsdf.inputs["Coat Weight"].default_value = profile["coat"]

    for obj in mesh_objs:
        obj.data.materials.clear()
        obj.data.materials.append(mat)


def import_and_normalize_glb(glb_path: Path, pivot: bpy.types.Object, optical_override: bool) -> list[bpy.types.Object]:
    before = set(bpy.data.objects)
    bpy.ops.import_scene.gltf(filepath=str(glb_path))
    imported = [o for o in bpy.data.objects if o not in before]
    mesh_objs = [o for o in imported if o.type == "MESH"]
    if not mesh_objs:
        raise RuntimeError(f"No mesh objects found in {glb_path}")

    # Compute combined world bounding box
    bpy.context.view_layer.update()
    min_v = Vector((math.inf, math.inf, math.inf))
    max_v = Vector((-math.inf, -math.inf, -math.inf))
    for obj in mesh_objs:
        for corner in obj.bound_box:
            wc = obj.matrix_world @ Vector(corner)
            min_v.x = min(min_v.x, wc.x)
            min_v.y = min(min_v.y, wc.y)
            min_v.z = min(min_v.z, wc.z)
            max_v.x = max(max_v.x, wc.x)
            max_v.y = max(max_v.y, wc.y)
            max_v.z = max(max_v.z, wc.z)

    center = (min_v + max_v) * 0.5
    dims = max_v - min_v
    max_dim = max(dims.x, dims.y, dims.z, 1e-6)
    target_extent = 1.42
    scale = target_extent / max_dim

    # Parent top-level imported roots to pivot, center & normalize
    roots = [o for o in imported if o.parent is None]
    container = bpy.data.objects.new("SpecimenContainer", None)
    bpy.context.scene.collection.objects.link(container)
    for r in roots:
        r.parent = container
        r.matrix_parent_inverse = container.matrix_world.inverted()

    container.location = -center * scale
    container.scale = Vector((scale, scale, scale))
    container.parent = pivot

    if optical_override:
        profile = match_optical_profile(glb_path.stem)
        if profile is not None:
            print(f"  [Optical Override] Applying physical transmission/IOR to {glb_path.stem}", flush=True)
            apply_optical_override(mesh_objs, profile)

    return imported + [container]


def animate_turntable(pivot: bpy.types.Object, frames: int) -> None:
    scene = bpy.context.scene
    scene.frame_start = 1
    scene.frame_end = frames

    pivot.rotation_mode = "XYZ"
    pivot.rotation_euler = Euler((math.radians(8.0), 0.0, 0.0), "XYZ")
    pivot.keyframe_insert(data_path="rotation_euler", frame=1)

    # Full 360-degree loop ending on frame `frames + 1` so frame 1 and frame N+1 match seamlessly
    pivot.rotation_euler = Euler((math.radians(8.0), 0.0, math.radians(360.0)), "XYZ")
    pivot.keyframe_insert(data_path="rotation_euler", frame=frames + 1)

    if pivot.animation_data and pivot.animation_data.action:
        for fcurve in pivot.animation_data.action.fcurves:
            for kp in fcurve.keyframe_points:
                kp.interpolation = "LINEAR"


def encode_outputs(frames_dir: Path, out_dir: Path, slug: str, args: argparse.Namespace) -> None:
    ffmpeg = shutil.which("ffmpeg")
    if not ffmpeg:
        print("  [Warn] ffmpeg not found; keeping PNG sequence only.", flush=True)
        return

    first_frame = frames_dir / "frame_0001.png"
    pattern = str(frames_dir / "frame_%04d.png")

    # 1. Static WebP thumbnail (default grid icon)
    thumb_webp = out_dir / f"{slug}.webp"
    subprocess.run(
        [
            ffmpeg, "-y", "-v", "error",
            "-i", str(first_frame),
            "-vf", f"scale={args.thumb_size}:{args.thumb_size}:flags=lanczos",
            "-c:v", "libwebp", "-quality", "88", "-compression_level", "6",
            str(thumb_webp),
        ],
        check=True,
    )

    # 2. Lightweight VP9 WebM loop (Chromium / JUCE WebView)
    out_webm = out_dir / f"{slug}.webm"
    pix_fmt_webm = "yuva420p" if args.transparent else "yuv420p"
    subprocess.run(
        [
            ffmpeg, "-y", "-v", "error",
            "-framerate", str(args.fps),
            "-i", pattern,
            "-vf", f"scale={args.video_size}:{args.video_size}:flags=lanczos",
            "-c:v", "libvpx-vp9", "-b:v", "0", "-crf", "28",
            "-pix_fmt", pix_fmt_webm, "-an",
            str(out_webm),
        ],
        check=True,
    )

    # 3. H.264 MP4 loop (Safari / iOS WKWebView / AUv3 fallback)
    out_mp4 = out_dir / f"{slug}.mp4"
    subprocess.run(
        [
            ffmpeg, "-y", "-v", "error",
            "-framerate", str(args.fps),
            "-i", pattern,
            "-vf", f"scale={args.video_size}:{args.video_size}:flags=lanczos",
            "-c:v", "libx264", "-profile:v", "high", "-crf", "20",
            "-pix_fmt", "yuv420p", "-movflags", "+faststart", "-an",
            str(out_mp4),
        ],
        check=True,
    )

    print(
        f"  [Encoded] {thumb_webp.name} ({thumb_webp.stat().st_size // 1024} KB), "
        f"{out_webm.name} ({out_webm.stat().st_size // 1024} KB), "
        f"{out_mp4.name} ({out_mp4.stat().st_size // 1024} KB)",
        flush=True,
    )


def main() -> int:
    args = parse_args()
    in_dir = Path(args.in_dir).resolve()
    out_dir = Path(args.out_dir).resolve()
    out_dir.mkdir(parents=True, exist_ok=True)

    glbs = sorted(in_dir.glob("*.glb"))
    if args.only:
        glbs = [g for g in glbs if g.stem == args.only]

    if not glbs:
        print(f"No .glb files found in {in_dir}", file=sys.stderr)
        return 1

    print(f"[FormantForge Material Renderer] {len(glbs)} GLB(s) -> {out_dir}", flush=True)

    for idx, glb_path in enumerate(glbs, 1):
        slug = glb_path.stem
        print(f"\n[{idx}/{len(glbs)}] Rendering {slug}...", flush=True)
        _, pivot = build_studio_scene(args)
        import_and_normalize_glb(glb_path, pivot, optical_override=not args.no_optical_override)
        animate_turntable(pivot, args.frames)

        tmp_dir = Path(tempfile.mkdtemp(prefix=f"ff-mat-{slug}-"))
        try:
            bpy.context.scene.render.filepath = str(tmp_dir / "frame_")
            bpy.ops.render.render(animation=True)
            encode_outputs(tmp_dir, out_dir, slug, args)
        finally:
            if args.keep_frames:
                keep_dst = out_dir / f"{slug}_frames"
                if keep_dst.exists():
                    shutil.rmtree(keep_dst)
                shutil.move(str(tmp_dir), str(keep_dst))
            else:
                shutil.rmtree(tmp_dir, ignore_errors=True)

    print("\n[FormantForge Material Renderer] All done!", flush=True)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
