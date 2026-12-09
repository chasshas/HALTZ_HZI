#!/usr/bin/env python3
"""The 3D models of the HZI+ games (RACER, MAZE3D, METEOR), as hzasm tables.

Each model is built here from boxes, pyramids and prisms in HALTZ coordinates (x right, y up,
z forward; the front of a vehicle points along +z), written as Wavefront OBJ text and passed
through tools/gen_mesh.py, so the tables have exactly the GPU_3D_VERTS / GPU_3D_TRIS layout.
Faces are flat (one normal per face); the winding is worked out from the outward normal.

    python3 tools/gen_models.py car            # hzasm tables on stdout
    python3 tools/gen_models.py --list

Material names map to material ids per game (MATERIALS below). Standard library only.
"""
import math
import pathlib
import random
import sys

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))
import gen_mesh  # noqa: E402


class Model:
    def __init__(self):
        self.faces = []  # (material, [corners (x, y, z) HALTZ], centre inside, uv list or None)

    def poly(self, mat, pts, inside, uv=None):
        self.faces.append((mat, pts, inside, uv))

    def box(self, mat, x0, y0, z0, x1, y1, z1):
        c = ((x0 + x1) / 2, (y0 + y1) / 2, (z0 + z1) / 2)
        for axis in range(3):
            for side in (0, 1):
                pts = []
                for a, b in ((0, 0), (1, 0), (1, 1), (0, 1)):
                    p = [0, 0, 0]
                    lo = (x0, y0, z0)
                    hi = (x1, y1, z1)
                    p[axis] = (lo, hi)[side][axis]
                    o1, o2 = [k for k in range(3) if k != axis]
                    p[o1] = (lo, hi)[a][o1]
                    p[o2] = (lo, hi)[b][o2]
                    pts.append(tuple(p))
                self.poly(mat, pts, c)

    def cone(self, mat, cx, cz, y0, r, y1, sides, base_mat=None, rot=0.0):
        """A pyramid / cone: a polygon of `sides` corners at height y0, apex at y1."""
        ring = [(cx + r * math.cos(rot + 2 * math.pi * i / sides), y0,
                 cz + r * math.sin(rot + 2 * math.pi * i / sides)) for i in range(sides)]
        apex = (cx, y1, cz)
        inside = (cx, y0 + (y1 - y0) / 4, cz)
        for i in range(sides):
            self.poly(mat, [ring[i], ring[(i + 1) % sides], apex], inside)
        self.poly(base_mat if base_mat is not None else mat, ring, inside)

    def prism_z(self, mat, cx, cy, r, z0, z1, sides, rot=0.0):
        """A prism along z: a polygon of `sides` corners in the xy plane, from z0 to z1."""
        ring = [(cx + r * math.cos(rot + 2 * math.pi * i / sides),
                 cy + r * math.sin(rot + 2 * math.pi * i / sides)) for i in range(sides)]
        inside = (cx, cy, (z0 + z1) / 2)
        for i in range(sides):
            (xa, ya), (xb, yb) = ring[i], ring[(i + 1) % sides]
            self.poly(mat, [(xa, ya, z0), (xb, yb, z0), (xb, yb, z1), (xa, ya, z1)], inside)
        self.poly(mat, [(x, y, z0) for x, y in ring], inside)
        self.poly(mat, [(x, y, z1) for x, y in ring], inside)

    def rock(self, mat, r, rings, segments, jitter, seed):
        """A lumpy ball: a UV sphere with every vertex pushed in or out at random."""
        rnd = random.Random(seed)
        top, bottom = (0, r * (1 + rnd.uniform(-jitter, jitter)), 0), None
        grid = []
        for i in range(1, rings):
            th = math.pi * i / rings
            row = []
            for j in range(segments):
                ph = 2 * math.pi * j / segments
                k = r * (1 + rnd.uniform(-jitter, jitter))
                row.append((k * math.sin(th) * math.cos(ph), k * math.cos(th),
                            k * math.sin(th) * math.sin(ph)))
            grid.append(row)
        bottom = (0, -r * (1 + rnd.uniform(-jitter, jitter)), 0)
        o = (0, 0, 0)
        for j in range(segments):
            j2 = (j + 1) % segments
            self.poly(mat, [top, grid[0][j], grid[0][j2]], o)
            self.poly(mat, [bottom, grid[-1][j2], grid[-1][j]], o)
            for i in range(len(grid) - 1):
                a, b = grid[i][j], grid[i][j2]
                c, d = grid[i + 1][j2], grid[i + 1][j]
                self.poly(mat, [a, b, c], o)  # triangles: the jitter bends the quads
                self.poly(mat, [a, c, d], o)

    def obj(self):
        """OBJ text (right-handed: z negated), counter-clockwise fronts, one normal a face."""
        lines, nv, nt = [], 0, 0
        cur = None
        for mat, pts, inside, uv in self.faces:
            q = [(x, y, -z) for x, y, z in pts]
            ins = (inside[0], inside[1], -inside[2])
            a, b, c = q[0], q[1], q[2]
            u = [b[i] - a[i] for i in range(3)]
            w = [c[i] - a[i] for i in range(3)]
            n = [u[1] * w[2] - u[2] * w[1], u[2] * w[0] - u[0] * w[2], u[0] * w[1] - u[1] * w[0]]
            cen = [sum(p[i] for p in q) / len(q) for i in range(3)]
            if sum(n[i] * (cen[i] - ins[i]) for i in range(3)) < 0:  # pointing in: turn it
                q = q[::-1]
                uv = uv[::-1] if uv else uv
                n = [-v for v in n]
            length = math.sqrt(sum(v * v for v in n)) or 1.0
            if mat != cur:
                lines.append(f"usemtl {mat}")
                cur = mat
            lines.append("vn {:.5f} {:.5f} {:.5f}".format(*(v / length for v in n)))
            nn = len([1 for line in lines if line.startswith("vn ")])
            refs = []
            for k, p in enumerate(q):
                lines.append("v {:.3f} {:.3f} {:.3f}".format(*p))
                nv += 1
                if uv:
                    lines.append("vt {:.5f} {:.5f}".format(*uv[k]))
                    nt += 1
                    refs.append(f"{nv}/{nt}/{nn}")
                else:
                    refs.append(f"{nv}//{nn}")
            lines.append("f " + " ".join(refs))
        return "\n".join(lines) + "\n"


# ---- the models ------------------------------------------------------------------------

def car():
    m = Model()
    m.box("body", -22, 6, -36, 22, 20, 36)
    m.box("glass", -18, 20, -18, 18, 32, 14)
    for sx in (-1, 1):
        for sz in (-1, 1):
            x0, x1 = (22, 27) if sx > 0 else (-27, -22)
            z0, z1 = (18, 30) if sz > 0 else (-30, -18)
            m.box("tyre", x0, 0, z0, x1, 13, z1)
        m.box("lamp", 9 * sx - 4, 12, 36, 9 * sx + 4, 17, 38)
    return m


def cone():
    m = Model()
    m.box("white", -14, 0, -14, 14, 3, 14)
    m.cone("orange", 0, 0, 3, 11, 36, 6)
    return m


def crate():
    m = Model()
    m.box("wood", -24, 0, -20, 24, 36, 20)
    m.box("dark", -25, 16, -21, 25, 20, 21)  # a band round it
    return m


def tree():
    m = Model()
    m.box("trunk", -4, 0, -4, 4, 22, 4)
    m.cone("leaves", 0, 0, 16, 24, 52, 6)
    m.cone("leaves", 0, 0, 40, 17, 78, 6, rot=0.5)
    return m


def coin():
    m = Model()
    m.prism_z("gold", 0, 0, 12, -2, 2, 8, rot=math.pi / 8)
    return m


def road():
    """A 3-lane road segment, 240 wide and 400 long, on y = 0; the texture (16 texels, a
    dashed line on its left edge) repeats across each lane and four times along."""
    m = Model()
    pts = [(-120, 0, -200), (120, 0, -200), (120, 0, 200), (-120, 0, 200)]
    uv = [(0, 0), (3, 0), (3, 4), (0, 4)]
    m.poly("road", pts, (0, -10, 0), uv)
    return m


def ground():
    m = Model()
    m.poly("grass", [(-3000, 0, -400), (3000, 0, -400), (3000, 0, 4000), (-3000, 0, 4000)],
           (0, -10, 0))
    return m


def gem():
    m = Model()
    top, bottom = (0, 26, 0), (0, -26, 0)
    ring = [(16 * math.cos(2 * math.pi * i / 6), 4, 16 * math.sin(2 * math.pi * i / 6))
            for i in range(6)]
    for i in range(6):
        a, b = ring[i], ring[(i + 1) % 6]
        m.poly("gem", [a, b, top], (0, 0, 0))
        m.poly("gem2", [b, a, bottom], (0, 0, 0))
    return m


def floor():
    """The maze's floor: 960 x 960 from (0, 0), the texture once per 64 units (a cell)."""
    m = Model()
    s = 960
    m.poly("floor", [(0, 0, 0), (s, 0, 0), (s, 0, s), (0, 0, s)], (s / 2, -10, s / 2),
           [(0, 0), (15, 0), (15, 15), (0, 15)])
    return m


def ship():
    m = Model()
    m.box("hull", -7, -5, -26, 7, 5, 22)
    # the nose: four triangles to a point at z = 40
    m.poly("hull", [(-7, -5, 22), (7, -5, 22), (0, 0, 40)], (0, 0, 20))
    m.poly("hull", [(7, -5, 22), (7, 5, 22), (0, 0, 40)], (0, 0, 20))
    m.poly("hull", [(7, 5, 22), (-7, 5, 22), (0, 0, 40)], (0, 0, 20))
    m.poly("hull", [(-7, 5, 22), (-7, -5, 22), (0, 0, 40)], (0, 0, 20))
    m.box("glass", -4, 5, -2, 4, 10, 16)
    m.box("wing", -40, -2, -20, -7, 2, 4)
    m.box("wing", 7, -2, -20, 40, 2, 4)
    m.box("trim", -42, -3, -22, -36, 8, 0)
    m.box("trim", 36, -3, -22, 42, 8, 0)
    m.box("flame", -5, -3, -30, 5, 3, -26)
    return m


def rock():
    m = Model()
    m.rock("rock", 30, 5, 8, 0.25, 7)
    return m


def laser():
    m = Model()
    m.box("laser", -2, -2, -14, 2, 2, 14)
    return m


def boom():
    m = Model()
    m.rock("boom", 20, 4, 6, 0.45, 3)
    return m


MODELS = {
    "car": (car, {"body": 0, "glass": 1, "tyre": 2, "lamp": 3}),
    "traffic": (car, {"body": 4, "glass": 1, "tyre": 2, "lamp": 3}),
    "cone": (cone, {"white": 5, "orange": 6}),
    "crate": (crate, {"wood": 7, "dark": 2}),
    "tree": (tree, {"trunk": 8, "leaves": 9}),
    "coin": (coin, {"gold": 10}),
    "road": (road, {"road": 11}),
    "ground": (ground, {"grass": 12}),
    "gem": (gem, {"gem": 2, "gem2": 3}),
    "floor": (floor, {"floor": 1}),
    "ship": (ship, {"hull": 0, "glass": 1, "wing": 2, "trim": 3, "flame": 4}),
    "rock": (rock, {"rock": 5}),
    "laser": (laser, {"laser": 6}),
    "boom": (boom, {"boom": 7}),
}


def tables(name, label=None):
    make, mats = MODELS[name]
    text = make().obj()
    pos, nor, tex, faces = gen_mesh.parse_obj(text, mats, 0)
    verts, tris = gen_mesh.build(pos, nor, tex, faces, 1.0, None, 16)
    return gen_mesh.emit_asm(label or name, verts, tris, f"tools/gen_models.py {name}")


def main(argv):
    if not argv or argv[0] in ("-h", "--help"):
        print(__doc__)
        return 0
    if argv[0] == "--list":
        print(" ".join(MODELS))
        return 0
    for name in argv:
        if name not in MODELS:
            print(f"gen_models: no model {name!r} (--list)", file=sys.stderr)
            return 1
        sys.stdout.write(tables(name))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
