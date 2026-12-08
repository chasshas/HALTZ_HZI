#!/usr/bin/env python3
"""Turns a 3D model into vertex and triangle tables for the HALTZ 3D layer.

The tables have exactly the layout of the GPU_3D_VERTS / GPU_3D_TRIS entries
(docs/gpu-hdmi-3d-v1.md section 6), so a VM program passes them straight to the G3D_VERTS and
G3D_TRIS system calls (docs/vm-v1.md section 6), and C code to gpu3d_load_mesh().

    python3 tools/gen_mesh.py model.obj --label ship              # hzasm source on stdout
    python3 tools/gen_mesh.py model.obj --label ship --c -o ship.h # C arrays
    python3 tools/gen_mesh.py --cube 64 --label cube               # built-in shapes:
    python3 tools/gen_mesh.py --sphere 60 --rings 8 --segments 12 --label ball
    python3 tools/gen_mesh.py --plane 400 --tiles 4 --label floor

Input: Wavefront .obj (v, vn, vt, f with any number of corners, usemtl). Faces are split
into triangle fans. OBJ is right-handed with front faces counter-clockwise; HALTZ is
left-handed (x right, y up, z forward) with front faces clockwise. z is negated (so the model
looks the same, not mirrored, in the left-handed frame) and the corner order is reversed (so
fronts are clockwise). Without vn the vertex normals are the average of the face normals
around each position (smooth shading).

Options:
    --fit N         scale so the largest |coordinate| becomes N model units (default 100)
    --scale K       multiply by K instead (no fitting)
    --material NAME=ID   usemtl NAME -> material ID (repeatable); unnamed materials get
                    0, 1, 2, ... in order of appearance; faces before any usemtl: --default-material
    --tex N         texture size in texels for vt (16, 32 or 64; default 16): u, v in 0..1
                    become texel coordinates 0..N (they wrap on the GPU, so tiling works)
    --label L       names: L_verts, L_tris, L_nv, L_nt
    --c             C (haltz_gpu_3d_vertex_t / haltz_gpu_3d_triangle_t arrays) instead of hzasm

Limits: 2048 vertices and 2048 triangles (the GPU's pools). Standard library only.
"""
import argparse
import math
import pathlib
import sys

POOL = 2048


class MeshError(Exception):
    pass


# ---- built-in shapes (as OBJ text, so they go through the same path as files) --------------

def cube_obj(s):
    """A cube with one material per face pair (x: 0, y: 1, z: 2) and flat normals."""
    lines = []
    faces = [  # (normal, material, four corners counter-clockwise seen from outside)
        ((1, 0, 0), 0, [(1, -1, -1), (1, 1, -1), (1, 1, 1), (1, -1, 1)]),
        ((-1, 0, 0), 0, [(-1, -1, 1), (-1, 1, 1), (-1, 1, -1), (-1, -1, -1)]),
        ((0, 1, 0), 1, [(-1, 1, -1), (-1, 1, 1), (1, 1, 1), (1, 1, -1)]),
        ((0, -1, 0), 1, [(-1, -1, 1), (-1, -1, -1), (1, -1, -1), (1, -1, 1)]),
        ((0, 0, 1), 2, [(-1, -1, 1), (1, -1, 1), (1, 1, 1), (-1, 1, 1)]),
        ((0, 0, -1), 2, [(1, -1, -1), (-1, -1, -1), (-1, 1, -1), (1, 1, -1)]),
    ]
    lines += ["vt 0 0", "vt 1 0", "vt 1 1", "vt 0 1"]
    vi = 1
    for n, mat, corners in faces:
        lines.append(f"usemtl m{mat}")
        lines.append("vn %d %d %d" % n)
        ni = len([ln for ln in lines if ln.startswith("vn")])
        for c in corners:
            lines.append("v %g %g %g" % tuple(s * k for k in c))
        lines.append("f " + " ".join(f"{vi + k}/{k + 1}/{ni}" for k in range(4)))
        vi += 4
    return "\n".join(lines)


def sphere_obj(r, rings, segments):
    """A UV sphere: poles on y, smooth normals."""
    lines = []
    for i in range(rings + 1):
        phi = math.pi * i / rings
        for j in range(segments):
            th = 2 * math.pi * j / segments
            x, y, z = math.sin(phi) * math.cos(th), math.cos(phi), math.sin(phi) * math.sin(th)
            lines.append(f"v {r * x:.4f} {r * y:.4f} {r * z:.4f}")
            lines.append(f"vn {x:.4f} {y:.4f} {z:.4f}")

    def idx(i, j):
        return i * segments + (j % segments) + 1

    for i in range(rings):
        for j in range(segments):
            a, b, c, d = idx(i, j), idx(i, j + 1), idx(i + 1, j + 1), idx(i + 1, j)
            # Counter-clockwise seen from outside (OBJ convention).
            if i != 0:
                lines.append(f"f {a}//{a} {b}//{b} {c}//{c}")
            if i != rings - 1:
                lines.append(f"f {a}//{a} {c}//{c} {d}//{d}")
    return "\n".join(lines)


def plane_obj(size, tiles):
    """A flat square on y = 0, facing up, split into tiles x tiles quads, texture repeating
    once per tile."""
    lines = ["vn 0 1 0"]
    n = tiles + 1
    for i in range(n):
        for j in range(n):
            x = -size + 2 * size * j / tiles
            z = -size + 2 * size * i / tiles
            lines.append(f"v {x:.4f} 0 {z:.4f}")
            lines.append(f"vt {j} {i}")
    for i in range(tiles):
        for j in range(tiles):
            a = i * n + j + 1
            b, c, d = a + 1, a + n + 1, a + n
            # Seen from above (+y), counter-clockwise in OBJ's right-handed frame.
            lines.append(f"f {a}/{a}/1 {d}/{d}/1 {c}/{c}/1 {b}/{b}/1")
    return "\n".join(lines)


# ---- OBJ -> HALTZ ----------------------------------------------------------------------------

def parse_obj(text, materials, default_material):
    pos, nor, tex = [], [], []
    faces = []  # (material, [(vi, ti, ni), ...]) with 0-based indices, -1 = missing
    mat = default_material
    auto = {}
    for lineno, raw in enumerate(text.splitlines(), 1):
        line = raw.split("#", 1)[0].strip()
        if not line:
            continue
        parts = line.split()
        key, args = parts[0], parts[1:]
        try:
            if key == "v":
                pos.append(tuple(float(a) for a in args[:3]))
            elif key == "vn":
                nor.append(tuple(float(a) for a in args[:3]))
            elif key == "vt":
                tex.append((float(args[0]), float(args[1]) if len(args) > 1 else 0.0))
            elif key == "usemtl":
                name = args[0] if args else ""
                if name in materials:
                    mat = materials[name]
                else:
                    if name not in auto:
                        used = set(materials.values()) | set(auto.values())
                        auto[name] = next(i for i in range(64) if i not in used)
                    mat = auto[name]
            elif key == "f":
                corners = []
                for a in args:
                    f = (a.split("/") + ["", ""])[:3]

                    def ref(s, n):
                        if s == "":
                            return -1
                        i = int(s)
                        return i - 1 if i > 0 else n + i

                    corners.append((ref(f[0], len(pos)), ref(f[1], len(tex)),
                                    ref(f[2], len(nor))))
                if len(corners) < 3:
                    raise MeshError("a face needs 3 corners")
                faces.append((mat, corners))
        except (ValueError, IndexError, StopIteration) as e:
            raise MeshError(f"line {lineno}: {raw.strip()!r}: {e}")
    for _, corners in faces:
        for vi, ti, ni in corners:
            if not 0 <= vi < len(pos) or ti >= len(tex) or ni >= len(nor):
                raise MeshError("a face refers to a vertex, normal or texture coordinate "
                                "that isn't there")
    return pos, nor, tex, faces


def build(pos, nor, tex, faces, scale, fit, tex_size):
    # Right-handed OBJ -> left-handed HALTZ: negate z (the picture stays the same) and
    # reverse the corners (counter-clockwise fronts become clockwise ones).
    pos = [(x, y, -z) for x, y, z in pos]
    nor = [(x, y, -z) for x, y, z in nor]
    tris = []
    for mat, corners in faces:
        for k in range(1, len(corners) - 1):
            tris.append((mat, (corners[0], corners[k + 1], corners[k])))
    if not tris:
        raise MeshError("no faces")

    # Smooth normals per position where the file has none.
    acc = [[0.0, 0.0, 0.0] for _ in pos]
    for _, cs in tris:
        a, b, c = (pos[v] for v, _, _ in cs)
        u = [b[i] - a[i] for i in range(3)]
        w = [c[i] - a[i] for i in range(3)]
        # Left-handed frame, clockwise front: the front normal is u x w (component formula).
        n = (u[1] * w[2] - u[2] * w[1], u[2] * w[0] - u[0] * w[2], u[0] * w[1] - u[1] * w[0])
        for v, _, _ in cs:
            for i in range(3):
                acc[v][i] += n[i]

    if scale is None:
        biggest = max(max(abs(c) for c in p) for p in pos) or 1.0
        scale = fit / biggest

    verts, index = [], {}
    out_tris = []
    for mat, cs in tris:
        ids, uv = [], []
        for vi, ti, ni in cs:
            n = nor[ni] if ni >= 0 else tuple(acc[vi])
            length = math.sqrt(sum(c * c for c in n)) or 1.0
            nq = tuple(max(-127, min(127, round(127 * c / length))) for c in n)
            p = tuple(round(c * scale) for c in pos[vi])
            if any(not -32768 <= c <= 32767 for c in p):
                raise MeshError("a coordinate doesn't fit i16: use a smaller --fit / --scale")
            key = (p, nq)
            if key not in index:
                index[key] = len(verts)
                verts.append(p + nq)
            ids.append(index[key])
            if ti >= 0:
                u, v = tex[ti]
                uv += [round(u * tex_size) & 0xFF, round((1.0 - v) * tex_size) & 0xFF]
            else:
                uv += [0, 0]
        out_tris.append((ids[0], ids[1], ids[2], mat, uv))
    if len(verts) > POOL or len(out_tris) > POOL:
        raise MeshError(f"{len(verts)} vertices, {len(out_tris)} triangles: "
                        f"the GPU holds at most {POOL} of each")
    return verts, out_tris


def emit_asm(label, verts, tris, source):
    out = [f"; {label}: generated by tools/gen_mesh.py from {source}",
           f"; {len(verts)} vertices (x, y, z, nx, ny, nz), {len(tris)} triangles "
           "(a, b, c, material, ua, va, ub, vb, uc, vc)",
           f"{label}_nv = {len(verts)}",
           f"{label}_nt = {len(tris)}",
           f"{label}_verts:"]
    for x, y, z, nx, ny, nz in verts:
        out.append(f"        .word   {x}, {y}, {z}")
        out.append(f"        .byte   {nx}, {ny}, {nz}")
    out.append(f"{label}_tris:")
    for a, b, c, m, uv in tris:
        out.append(f"        .word   {a}, {b}, {c}")
        out.append("        .byte   " + ", ".join(str(v) for v in [m] + uv))
    return "\n".join(out) + "\n"


def emit_c(label, verts, tris, source):
    out = [f"/* {label}: generated by tools/gen_mesh.py from {source}. */",
           '#include "haltz/gpu_msgs.h"', "",
           f"static const haltz_gpu_3d_vertex_t {label}_verts[{len(verts)}] = {{"]
    for v in verts:
        out.append("    {%d, %d, %d, %d, %d, %d}," % v)
    out.append("};")
    out.append(f"static const haltz_gpu_3d_triangle_t {label}_tris[{len(tris)}] = {{")
    for a, b, c, m, uv in tris:
        out.append(f"    {{{a}, {b}, {c}, {m}, {{{', '.join(map(str, uv))}}}}},")
    out.append("};")
    return "\n".join(out) + "\n"


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    src = ap.add_mutually_exclusive_group(required=True)
    src.add_argument("obj", nargs="?", help="Wavefront .obj file")
    src.add_argument("--cube", type=float, metavar="HALF", help="cube, half side HALF")
    src.add_argument("--sphere", type=float, metavar="R", help="UV sphere of radius R")
    src.add_argument("--plane", type=float, metavar="HALF", help="square floor, half side HALF")
    ap.add_argument("--rings", type=int, default=8)
    ap.add_argument("--segments", type=int, default=12)
    ap.add_argument("--tiles", type=int, default=4)
    ap.add_argument("--fit", type=float, default=100.0)
    ap.add_argument("--scale", type=float)
    ap.add_argument("--material", action="append", default=[], metavar="NAME=ID")
    ap.add_argument("--default-material", type=int, default=0)
    ap.add_argument("--tex", type=int, default=16, choices=(16, 32, 64))
    ap.add_argument("--label", default="mesh")
    ap.add_argument("--c", action="store_true", help="write C instead of hzasm source")
    ap.add_argument("-o", "--output", help="output file (default: stdout)")
    args = ap.parse_args(argv)

    try:
        materials = {}
        for m in args.material:
            name, _, num = m.partition("=")
            materials[name] = int(num, 0)
            if not 0 <= materials[name] < 64:
                raise MeshError(f"material {m}: ids are 0-63")
        if args.obj:
            text, source = pathlib.Path(args.obj).read_text(), pathlib.Path(args.obj).name
        elif args.cube is not None:
            text, source, args.scale = cube_obj(args.cube), f"--cube {args.cube:g}", 1.0
            materials = materials or {"m0": 0, "m1": 1, "m2": 2}
        elif args.sphere is not None:
            text, source = sphere_obj(args.sphere, args.rings, args.segments), \
                f"--sphere {args.sphere:g} --rings {args.rings} --segments {args.segments}"
            args.scale = 1.0
        else:
            text, source = plane_obj(args.plane, args.tiles), \
                f"--plane {args.plane:g} --tiles {args.tiles} --tex {args.tex}"
            args.scale = 1.0
        pos, nor, tex, faces = parse_obj(text, materials, args.default_material)
        verts, tris = build(pos, nor, tex, faces, args.scale, args.fit, args.tex)
    except (OSError, MeshError) as e:
        print(f"gen_mesh: {e}", file=sys.stderr)
        return 1
    result = (emit_c if args.c else emit_asm)(args.label, verts, tris, source)
    if args.output:
        pathlib.Path(args.output).write_text(result)
    else:
        sys.stdout.write(result)
    print(f"gen_mesh: {args.label}: {len(verts)} vertices, {len(tris)} triangles, "
          f"{len(verts) * 9 + len(tris) * 13} bytes", file=sys.stderr)
    return 0


if __name__ == "__main__":
    sys.exit(main())
