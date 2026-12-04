#!/usr/bin/env python3
"""Quantize GLB vertex data in place with KHR_mesh_quantization (three.js GLTFLoader reads it natively).

POSITION -> normalized int16 (scale/offset folded into the node), NORMAL -> normalized int8,
TEXCOORD_0 -> normalized uint16 when it lies in [0, 1], indices -> uint16 when they fit.
Only handles single-buffer GLBs with one mesh node, which is what decimate_preview_glbs.py writes.

  python3 tools/materials/quantize_glb.py packages/web-ui/public/models/materials/*.glb
"""
import json
import struct
import sys
from array import array

FLOAT, BYTE, USHORT, SHORT, UINT = 5126, 5120, 5123, 5122, 5125


def read_glb(path):
    b = open(path, "rb").read()
    jl = struct.unpack_from("<I", b, 12)[0]
    j = json.loads(b[20:20 + jl])
    o = 20 + jl
    bl = struct.unpack_from("<I", b, o)[0]
    return j, bytearray(b[o + 8:o + 8 + bl])


def accessor_floats(j, binbuf, ai):
    a = j["accessors"][ai]
    assert a["componentType"] == FLOAT and "sparse" not in a
    bv = j["bufferViews"][a["bufferView"]]
    n = {"SCALAR": 1, "VEC2": 2, "VEC3": 3, "VEC4": 4}[a["type"]]
    stride = bv.get("byteStride", 4 * n)
    start = bv.get("byteOffset", 0) + a.get("byteOffset", 0)
    return [struct.unpack_from("<%df" % n, binbuf, start + i * stride) for i in range(a["count"])], n


def accessor_ints(j, binbuf, ai):
    a = j["accessors"][ai]
    bv = j["bufferViews"][a["bufferView"]]
    fmt = {USHORT: "H", UINT: "I", 5121: "B"}[a["componentType"]]
    start = bv.get("byteOffset", 0) + a.get("byteOffset", 0)
    return list(struct.unpack_from("<%d%s" % (a["count"], fmt), binbuf, start))


def quantize(path):
    j, binbuf = read_glb(path)
    if "KHR_mesh_quantization" in j.get("extensionsUsed", []):
        print(f"skip (already quantized) {path}")
        return
    meshes_nodes = [n for n in j["nodes"] if "mesh" in n]
    assert len(meshes_nodes) == 1 and len(j["meshes"]) == 1, "expects one mesh node"
    node = meshes_nodes[0]

    out = bytearray()
    views, accs = [], []

    def add_view(data, target, stride=None):
        while len(out) % 4:
            out.append(0)
        v = {"buffer": 0, "byteOffset": len(out), "byteLength": len(data)}
        if target:
            v["target"] = target
        if stride:
            v["byteStride"] = stride
        out.extend(data)
        views.append(v)
        return len(views) - 1

    # Images keep their bytes.
    for im in j.get("images", []):
        bv = j["bufferViews"][im["bufferView"]]
        s = bv.get("byteOffset", 0)
        im["bufferView"] = add_view(binbuf[s:s + bv["byteLength"]], None)

    # One box over every primitive, since they share the dequantizing node transform.
    all_pos = [accessor_floats(j, binbuf, pr["attributes"]["POSITION"])[0] for pr in j["meshes"][0]["primitives"]]
    lo = [min(p[k] for pos in all_pos for p in pos) for k in range(3)]
    hi = [max(p[k] for pos in all_pos for p in pos) for k in range(3)]
    ext = [max(hi[k] - lo[k], 1e-9) for k in range(3)]
    for prim, pos in zip(j["meshes"][0]["primitives"], all_pos):
        at = prim["attributes"]
        # Map [lo, hi] to [-1, 1] (normalized int16); the node scale/offset undoes it.
        q = array("h")
        for p in pos:
            for k in range(3):
                t = (p[k] - lo[k]) / ext[k] * 2.0 - 1.0
                q.append(max(-32767, min(32767, round(t * 32767))))
            q.append(0)
        accs.append({"bufferView": add_view(q.tobytes(), 34962, 8), "componentType": SHORT, "normalized": True,
                     "count": len(pos), "type": "VEC3",
                     # glTF: min/max of a normalized accessor are in raw integer units, not [-1, 1].
                     "min": [min(q[k::4]) for k in range(3)], "max": [max(q[k::4]) for k in range(3)]})
        at["POSITION"] = len(accs) - 1

        if "NORMAL" in at:
            nrm, _ = accessor_floats(j, binbuf, at["NORMAL"])
            qn = array("b")
            for nv in nrm:
                for k in range(3):
                    qn.append(max(-127, min(127, round(nv[k] * 127))))
                qn.append(0)
            accs.append({"bufferView": add_view(qn.tobytes(), 34962, 4), "componentType": BYTE, "normalized": True,
                         "count": len(nrm), "type": "VEC3"})
            at["NORMAL"] = len(accs) - 1

        if "TEXCOORD_0" in at:
            uv, _ = accessor_floats(j, binbuf, at["TEXCOORD_0"])
            if all(0.0 <= c <= 1.0 for t in uv for c in t):
                qu = array("H")
                for t in uv:
                    qu.extend(round(c * 65535) for c in t)
                accs.append({"bufferView": add_view(qu.tobytes(), 34962, 4), "componentType": USHORT,
                             "normalized": True, "count": len(uv), "type": "VEC2"})
            else:
                fu = array("f", [c for t in uv for c in t])
                accs.append({"bufferView": add_view(fu.tobytes(), 34962, 8), "componentType": FLOAT,
                             "count": len(uv), "type": "VEC2"})
            at["TEXCOORD_0"] = len(accs) - 1

        for key in list(at):
            if key not in ("POSITION", "NORMAL", "TEXCOORD_0"):
                del at[key]  # tangents/colors are not used by the preview renderer

        if "indices" in prim:
            idx = accessor_ints(j, binbuf, prim["indices"])
            ct = USHORT if max(idx) < 65535 else UINT
            ia = array("H" if ct == USHORT else "I", idx)
            accs.append({"bufferView": add_view(ia.tobytes(), 34963), "componentType": ct,
                         "count": len(idx), "type": "SCALAR"})
            prim["indices"] = len(accs) - 1

    # Fold dequantization into the node: x = lo + (q + 1) / 2 * ext, composed with the node's own TRS.
    s_q = [e / 2.0 for e in ext]
    t_q = [lo[k] + s_q[k] for k in range(3)]
    # Wrap the mesh in a child node so the parent's TRS (rotation included) stays exact.
    child = {"mesh": node.pop("mesh"), "translation": t_q, "scale": s_q}
    j["nodes"].append(child)
    node.setdefault("children", []).append(len(j["nodes"]) - 1)

    j["accessors"] = accs
    j["bufferViews"] = views
    while len(out) % 4:
        out.append(0)
    j["buffers"] = [{"byteLength": len(out)}]
    for key in ("extensionsUsed", "extensionsRequired"):
        j[key] = sorted(set(j.get(key, [])) | {"KHR_mesh_quantization"})

    js = json.dumps(j, separators=(",", ":")).encode()
    js += b" " * ((4 - len(js) % 4) % 4)
    total = 12 + 8 + len(js) + 8 + len(out)
    blob = struct.pack("<III", 0x46546C67, 2, total) + struct.pack("<II", len(js), 0x4E4F534A) + js \
        + struct.pack("<II", len(out), 0x004E4942) + bytes(out)
    open(path, "wb").write(blob)
    print(f"quantized {path}: {total} bytes")


if __name__ == "__main__":
    for p in sys.argv[1:]:
        quantize(p)
