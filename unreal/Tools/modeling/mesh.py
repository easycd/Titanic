"""메시 생성 도구. 단위 m, Z 가 위, +X 가 정면.

모든 도형은 다각형 목록으로 만든 뒤 꺾임각 기준으로 법선을 계산한다.
"""
import math

import numpy as np


def rot(axis, deg):
    a = math.radians(deg)
    c, s = math.cos(a), math.sin(a)
    if axis == "x":
        return np.array([[1, 0, 0], [0, c, -s], [0, s, c]], float)
    if axis == "y":
        return np.array([[c, 0, s], [0, 1, 0], [-s, 0, c]], float)
    return np.array([[c, -s, 0], [s, c, 0], [0, 0, 1]], float)


def rpy(roll=0.0, pitch=0.0, yaw=0.0):
    """roll(x) -> pitch(y) -> yaw(z) 순서로 적용하는 회전 행렬."""
    return rot("z", yaw) @ rot("y", pitch) @ rot("x", roll)


def xform(pos=(0, 0, 0), r=None):
    m = np.eye(4)
    if r is not None:
        m[:3, :3] = r
    m[:3, 3] = pos
    return m


class Mesh:
    """삼각형 메시. v: 정점, n: 법선, uv, tri: 인덱스, mat: 삼각형별 재질 이름."""

    def __init__(self):
        self.v = np.zeros((0, 3))
        self.n = np.zeros((0, 3))
        self.uv = np.zeros((0, 2))
        self.tri = np.zeros((0, 3), int)
        self.mat = []
        self.hull_pts = None      # 충돌체를 메시와 다르게 줄 때의 점들 (asset.Part.add 가 쓴다)
        self.col = None           # 정점별 색 배율 (선형 RGB). 없으면 재질 색 그대로

    def copy(self):
        m = Mesh()
        m.v, m.n, m.uv, m.tri, m.mat = self.v.copy(), self.n.copy(), self.uv.copy(), self.tri.copy(), list(self.mat)
        m.col = None if self.col is None else self.col.copy()
        m.hull_pts = None if self.hull_pts is None else self.hull_pts.copy()
        return m

    def add(self, other):
        off = len(self.v)
        if self.col is not None or other.col is not None:
            mine = np.ones((len(self.v), 3)) if self.col is None else self.col
            self.col = np.vstack([mine, np.ones((len(other.v), 3)) if other.col is None else other.col])
        self.v = np.vstack([self.v, other.v])
        self.n = np.vstack([self.n, other.n])
        self.uv = np.vstack([self.uv, other.uv])
        self.tri = np.vstack([self.tri, other.tri + off])
        self.mat += other.mat
        return self

    def transform(self, m4):
        m4 = np.asarray(m4, float)
        r = m4[:3, :3]
        self.v = self.v @ r.T + m4[:3, 3]
        if self.hull_pts is not None:
            self.hull_pts = self.hull_pts @ r.T + m4[:3, 3]
        nm = np.linalg.inv(r).T
        self.n = self.n @ nm.T
        ln = np.linalg.norm(self.n, axis=1, keepdims=True)
        self.n = self.n / np.where(ln > 1e-12, ln, 1.0)
        if np.linalg.det(r) < 0:
            self.tri = self.tri[:, ::-1].copy()
        return self

    def move(self, x=0.0, y=0.0, z=0.0):
        self.v = self.v + np.array([x, y, z], float)
        if self.hull_pts is not None:
            self.hull_pts = self.hull_pts + np.array([x, y, z], float)
        return self

    def turn(self, roll=0.0, pitch=0.0, yaw=0.0):
        return self.transform(xform(r=rpy(roll, pitch, yaw)))

    def scale(self, sx, sy=None, sz=None):
        sy = sx if sy is None else sy
        sz = sx if sz is None else sz
        return self.transform(np.diag([sx, sy, sz, 1.0]))

    def mirrored(self, axis="y"):
        s = [1.0, 1.0, 1.0]
        s["xyz".index(axis)] = -1.0
        return self.copy().scale(*s)

    def paint(self, mat):
        self.mat = [mat] * len(self.tri)
        return self

    def bounds(self):
        return self.v.min(axis=0), self.v.max(axis=0)


def _box_uv(v, n):
    """법선의 주축에 따라 평면 투영한 UV (1m = 1)."""
    ax = np.argmax(np.abs(n), axis=1)
    uv = np.zeros((len(v), 2))
    for a, (i, j) in enumerate(((1, 2), (0, 2), (0, 1))):
        sel = ax == a
        uv[sel, 0] = v[sel, i]
        uv[sel, 1] = v[sel, j]
    return uv


def from_polys(verts, polys, mat="steel", crease=40.0, mats=None):
    """정점과 볼록 다각형 목록으로 메시를 만든다. 이웃 면과의 각이 crease 도보다 작으면 부드럽게 잇는다."""
    verts = np.asarray(verts, float)
    tris, tmat = [], []
    for pi, p in enumerate(polys):
        for k in range(1, len(p) - 1):
            tris.append((p[0], p[k], p[k + 1]))
            tmat.append(mats[pi] if mats is not None else mat)
    tris = np.asarray(tris, int).reshape(-1, 3)
    a, b, c = verts[tris[:, 0]], verts[tris[:, 1]], verts[tris[:, 2]]
    fn = np.cross(b - a, c - a)
    area = np.linalg.norm(fn, axis=1)
    keep = area > 1e-12
    tris, fn, area = tris[keep], fn[keep], area[keep]
    tmat = [m for m, k in zip(tmat, keep) if k]
    fu = fn / area[:, None]

    # 정점마다 붙은 면을 모아 꺾임각 안쪽 면끼리만 법선을 평균한다.
    by_vert = {}
    for ti, t in enumerate(tris):
        for corner in range(3):
            by_vert.setdefault(int(t[corner]), []).append(ti)
    cos_c = math.cos(math.radians(crease))
    out_v, out_n, out_t = [], [], np.zeros_like(tris)
    cache = {}
    for ti, t in enumerate(tris):
        for corner in range(3):
            vi = int(t[corner])
            near = by_vert[vi]
            dots = fu[near] @ fu[ti]
            sel = [near[k] for k in range(len(near)) if dots[k] >= cos_c]
            nrm = fn[sel].sum(axis=0)
            ln = np.linalg.norm(nrm)
            nrm = nrm / ln if ln > 1e-12 else fu[ti]
            key = (vi, round(float(nrm[0]), 3), round(float(nrm[1]), 3), round(float(nrm[2]), 3))
            idx = cache.get(key)
            if idx is None:
                idx = len(out_v)
                cache[key] = idx
                out_v.append(verts[vi])
                out_n.append(nrm)
            out_t[ti, corner] = idx
    m = Mesh()
    m.v = np.asarray(out_v, float).reshape(-1, 3)
    m.n = np.asarray(out_n, float).reshape(-1, 3)
    m.uv = _box_uv(m.v, m.n)
    m.tri = out_t
    m.mat = tmat
    return m


# ---------------------------------------------------------------- 기본 도형
def box(sx, sy, sz, mat="steel", bevel=0.0, at=(0, 0, 0)):
    """중심이 at 인 직육면체. bevel 을 주면 모서리를 한 번 깎는다."""
    hx, hy, hz = sx / 2, sy / 2, sz / 2
    b = min(bevel, hx * 0.49, hy * 0.49, hz * 0.49)
    if b <= 0:
        v = [(x, y, z) for x in (-hx, hx) for y in (-hy, hy) for z in (-hz, hz)]
        p = [(0, 1, 3, 2), (4, 6, 7, 5), (0, 4, 5, 1), (2, 3, 7, 6), (0, 2, 6, 4), (1, 5, 7, 3)]
        m = from_polys(v, p, mat, crease=1.0)
    else:
        v, idx = [], {}
        for sxn in (-1, 1):
            for syn in (-1, 1):
                for szn in (-1, 1):
                    cx, cy, cz = sxn * hx, syn * hy, szn * hz
                    idx[(sxn, syn, szn, "x")] = len(v); v.append((cx, cy - syn * b, cz - szn * b))
                    idx[(sxn, syn, szn, "y")] = len(v); v.append((cx - sxn * b, cy, cz - szn * b))
                    idx[(sxn, syn, szn, "z")] = len(v); v.append((cx - sxn * b, cy - syn * b, cz))
        p = []

        def face(ax, sgn):
            others = [a for a in "xyz" if a != ax]
            loop = []
            for s1, s2 in ((-1, -1), (1, -1), (1, 1), (-1, 1)):
                key = {ax: sgn, others[0]: s1, others[1]: s2}
                loop.append(idx[(key["x"], key["y"], key["z"], ax)])
            return loop

        def ordered(loop):
            pts = np.array([v[i] for i in loop])
            nrm = np.cross(pts[1] - pts[0], pts[2] - pts[0])
            if nrm @ pts.mean(axis=0) < 0:
                loop = loop[::-1]
            return tuple(loop)

        for ax in "xyz":
            for sgn in (-1, 1):
                p.append(ordered(face(ax, sgn)))
        for a1, a2 in (("x", "y"), ("x", "z"), ("y", "z")):
            a3 = [a for a in "xyz" if a not in (a1, a2)][0]
            for s1 in (-1, 1):
                for s2 in (-1, 1):
                    loop = []
                    for ax, s3 in ((a1, -1), (a1, 1), (a2, 1), (a2, -1)):
                        key = {a1: s1, a2: s2, a3: s3}
                        loop.append(idx[(key["x"], key["y"], key["z"], ax)])
                    p.append(ordered(loop))
        for sxn in (-1, 1):
            for syn in (-1, 1):
                for szn in (-1, 1):
                    p.append(ordered([idx[(sxn, syn, szn, a)] for a in "xyz"]))
        m = from_polys(v, p, mat, crease=1.0)
    return m.move(*at)


def _ring(r, z, seg, phase=0.0):
    return [(r * math.cos(2 * math.pi * (i + phase) / seg), r * math.sin(2 * math.pi * (i + phase) / seg), z)
            for i in range(seg)]


def lathe(profile, seg=24, mat="steel", crease=40.0, cap=True):
    """(반지름, 높이) 목록을 Z 축 둘레로 돌린다. 아래에서 위로 적는다."""
    v, p = [], []
    for r, z in profile:
        v += _ring(max(r, 1e-6), z, seg)
    for k in range(len(profile) - 1):
        for i in range(seg):
            j = (i + 1) % seg
            p.append((k * seg + i, k * seg + j, (k + 1) * seg + j, (k + 1) * seg + i))
    if cap:
        if profile[0][0] > 1e-5:
            p.append(tuple(range(seg - 1, -1, -1)))
        if profile[-1][0] > 1e-5:
            base = (len(profile) - 1) * seg
            p.append(tuple(range(base, base + seg)))
    return from_polys(v, p, mat, crease)


def cyl(r, h, mat="steel", seg=24, axis="z", at=(0, 0, 0), bevel=0.0):
    """중심이 at 인 원기둥."""
    b = min(bevel, r * 0.4, h * 0.4)
    prof = [(r, -h / 2), (r, h / 2)] if b <= 0 else [(r - b, -h / 2), (r, -h / 2 + b), (r, h / 2 - b), (r - b, h / 2)]
    m = lathe(prof, seg, mat)
    if axis == "x":
        m.turn(pitch=90.0)
    elif axis == "y":
        m.turn(roll=-90.0)
    return m.move(*at)


def cone(r0, r1, h, mat="steel", seg=24, axis="z", at=(0, 0, 0)):
    m = lathe([(r0, -h / 2), (r1, h / 2)], seg, mat)
    if axis == "x":
        m.turn(pitch=90.0)
    elif axis == "y":
        m.turn(roll=-90.0)
    return m.move(*at)


def tube(r_out, r_in, h, mat="steel", seg=24, axis="z", at=(0, 0, 0)):
    v = _ring(r_out, -h / 2, seg) + _ring(r_out, h / 2, seg) + _ring(r_in, -h / 2, seg) + _ring(r_in, h / 2, seg)
    p = []
    for i in range(seg):
        j = (i + 1) % seg
        p.append((i, j, seg + j, seg + i))
        p.append((2 * seg + j, 2 * seg + i, 3 * seg + i, 3 * seg + j))
        p.append((seg + i, seg + j, 3 * seg + j, 3 * seg + i))
        p.append((j, i, 2 * seg + i, 2 * seg + j))
    m = from_polys(v, p, mat)
    if axis == "x":
        m.turn(pitch=90.0)
    elif axis == "y":
        m.turn(roll=-90.0)
    return m.move(*at)


def sphere(r, mat="steel", seg=20, rings=12, at=(0, 0, 0), squash=(1, 1, 1)):
    prof = [(r * math.sin(math.pi * k / rings), -r * math.cos(math.pi * k / rings)) for k in range(rings + 1)]
    m = lathe(prof, seg, mat, crease=80.0, cap=False)
    return m.scale(*squash).move(*at)


def _ear_clip(poly):
    """단순 다각형(반시계)을 삼각형으로 나눈다."""
    idx = list(range(len(poly)))
    out = []

    def area2(a, b, c):
        return (b[0] - a[0]) * (c[1] - a[1]) - (b[1] - a[1]) * (c[0] - a[0])

    guard = 0
    while len(idx) > 3 and guard < 10000:
        guard += 1
        n = len(idx)
        for k in range(n):
            i0, i1, i2 = idx[(k - 1) % n], idx[k], idx[(k + 1) % n]
            a, b, c = poly[i0], poly[i1], poly[i2]
            if area2(a, b, c) <= 1e-12:
                continue
            inside = False
            for j in idx:
                if j in (i0, i1, i2):
                    continue
                p = poly[j]
                if area2(a, b, p) > 0 and area2(b, c, p) > 0 and area2(c, a, p) > 0:
                    inside = True
                    break
            if not inside:
                out.append((i0, i1, i2))
                idx.pop(k)
                break
        else:
            break
    if len(idx) == 3:
        out.append(tuple(idx))
    return out


def extrude(poly, h, mat="steel", crease=30.0, z0=0.0):
    """XY 평면의 단순 다각형을 z0 에서 z0+h 까지 밀어 올린다."""
    poly = [tuple(p) for p in poly]
    area = sum(poly[i][0] * poly[(i + 1) % len(poly)][1] - poly[(i + 1) % len(poly)][0] * poly[i][1]
               for i in range(len(poly)))
    if area < 0:
        poly = poly[::-1]
    n = len(poly)
    v = [(x, y, z0) for x, y in poly] + [(x, y, z0 + h) for x, y in poly]
    p = [(i, (i + 1) % n, n + (i + 1) % n, n + i) for i in range(n)]
    for a, b, c in _ear_clip(poly):
        p.append((c, b, a))
        p.append((n + a, n + b, n + c))
    return from_polys(v, p, mat, crease)


def rounded_rect(sx, sy, r, seg=4):
    """모서리를 둥글린 사각형 윤곽 (반시계)."""
    r = min(r, sx / 2 - 1e-4, sy / 2 - 1e-4)
    pts = []
    for cx, cy, a0 in ((sx / 2 - r, sy / 2 - r, 0), (-sx / 2 + r, sy / 2 - r, 90), (-sx / 2 + r, -sy / 2 + r, 180),
                       (sx / 2 - r, -sy / 2 + r, 270)):
        for k in range(seg + 1):
            a = math.radians(a0 + 90.0 * k / seg)
            pts.append((cx + r * math.cos(a), cy + r * math.sin(a)))
    return pts


def slab(sx, sy, sz, r, mat="steel", at=(0, 0, 0), seg=4):
    """윗면에서 봤을 때 모서리가 둥근 판."""
    return extrude(rounded_rect(sx, sy, r, seg), sz, mat, crease=50.0, z0=-sz / 2).move(*at)


def sweep(path, profile, mat="steel", closed=False, crease=40.0, up=(0, 0, 1)):
    """profile(2D, (옆, 위) 좌표)을 path(3D 점 목록)를 따라 민다."""
    path = np.asarray(path, float)
    up = np.asarray(up, float)
    n, k = len(path), len(profile)
    v = []
    for i in range(n):
        if closed:
            d = path[(i + 1) % n] - path[i - 1]
        else:
            d = path[min(i + 1, n - 1)] - path[max(i - 1, 0)]
        d = d / np.linalg.norm(d)
        side = np.cross(up, d)
        ls = np.linalg.norm(side)
        side = side / ls if ls > 1e-9 else np.array([0.0, 1.0, 0.0])
        top = np.cross(d, side)
        # 꺾이는 곳에서 폭이 줄지 않도록 보정
        if 0 < i < n - 1 or closed:
            d0 = path[i] - path[i - 1]
            d0 = d0 / np.linalg.norm(d0)
            cosh = max(0.3, float(d0 @ d))
            miter = 1.0 / cosh
        else:
            miter = 1.0
        for px, pz in profile:
            v.append(path[i] + side * px * miter + top * pz)
    p = []
    rng = n if closed else n - 1
    for i in range(rng):
        i2 = (i + 1) % n
        for j in range(k):
            j2 = (j + 1) % k
            p.append((i * k + j, i2 * k + j, i2 * k + j2, i * k + j2))
    if not closed:
        p.append(tuple(range(k - 1, -1, -1)))
        p.append(tuple(range((n - 1) * k, n * k)))
    m = from_polys(v, p, mat, crease)
    return m


def pipe(path, r, mat="steel", seg=10, closed=False):
    prof = [(r * math.cos(2 * math.pi * i / seg), r * math.sin(2 * math.pi * i / seg)) for i in range(seg)][::-1]
    return sweep(path, prof, mat, closed, crease=60.0)


def loft(sections, mat="steel", crease=50.0, cap=True, closed_loop=True):
    """같은 점 수의 단면 고리들을 차례로 잇는다."""
    k = len(sections[0])
    v = [tuple(p) for s in sections for p in s]
    p = []
    for i in range(len(sections) - 1):
        rng = k if closed_loop else k - 1
        for j in range(rng):
            j2 = (j + 1) % k
            p.append((i * k + j, i * k + j2, (i + 1) * k + j2, (i + 1) * k + j))
    if cap and closed_loop:
        p.append(tuple(range(k - 1, -1, -1)))
        base = (len(sections) - 1) * k
        p.append(tuple(range(base, base + k)))
    return from_polys(v, p, mat, crease)


def ibeam(length, h=0.3, w=0.15, t=0.012, mat="steel", axis="x"):
    """H 형강. 원점은 길이 중앙, 단면 중심."""
    prof = [(-w / 2, -h / 2), (w / 2, -h / 2), (w / 2, -h / 2 + t), (t / 2, -h / 2 + t), (t / 2, h / 2 - t),
            (w / 2, h / 2 - t), (w / 2, h / 2), (-w / 2, h / 2), (-w / 2, h / 2 - t), (-t / 2, h / 2 - t),
            (-t / 2, -h / 2 + t), (-w / 2, -h / 2 + t)]
    m = extrude(prof, length, mat, crease=10.0, z0=-length / 2)     # 단면은 XY, 길이는 Z
    if axis == "x":
        m.turn(roll=90.0).turn(yaw=90.0)                             # 길이 X, 웨브 수직
    elif axis == "y":
        m.turn(roll=90.0)
    else:
        pass
    return m


def subdivide(verts, quads, levels=1):
    """Catmull-Clark 세분화. 사각형 목록만 받는다. (정점, 사각형) 을 돌려준다."""
    verts = [np.asarray(p, float) for p in verts]
    quads = [tuple(q) for q in quads]
    for _ in range(levels):
        face_pt = [sum(verts[i] for i in q) / len(q) for q in quads]
        edge_faces, vert_faces, vert_edges = {}, {}, {}
        for fi, q in enumerate(quads):
            for k in range(len(q)):
                a, b = q[k], q[(k + 1) % len(q)]
                e = (min(a, b), max(a, b))
                edge_faces.setdefault(e, []).append(fi)
                vert_faces.setdefault(a, []).append(fi)
                vert_edges.setdefault(a, set()).add(e)
                vert_edges.setdefault(b, set()).add(e)
        edge_pt = {}
        for e, fs in edge_faces.items():
            mid = (verts[e[0]] + verts[e[1]]) / 2
            edge_pt[e] = (mid * 2 + face_pt[fs[0]] + face_pt[fs[1]]) / 4 if len(fs) == 2 else mid
        new_v = []
        for i, p in enumerate(verts):
            fs = vert_faces.get(i, [])
            es = vert_edges.get(i, set())
            border = [e for e in es if len(edge_faces[e]) == 1]
            if border:
                q = p * 0.75
                for e in border[:2]:
                    q = q + (verts[e[0]] + verts[e[1]]) / 2 * 0.125
                new_v.append(q)
            elif fs:
                n = len(fs)
                f_avg = sum(face_pt[f] for f in fs) / n
                r_avg = sum((verts[e[0]] + verts[e[1]]) / 2 for e in es) / len(es)
                new_v.append((f_avg + 2 * r_avg + (n - 3) * p) / n)
            else:
                new_v.append(p)
        base_f = len(new_v)
        new_v += face_pt
        e_idx = {}
        for e, pt in edge_pt.items():
            e_idx[e] = len(new_v)
            new_v.append(pt)
        new_q = []
        for fi, q in enumerate(quads):
            n = len(q)
            for k in range(n):
                a, b, c = q[k - 1], q[k], q[(k + 1) % n]
                e1 = e_idx[(min(a, b), max(a, b))]
                e2 = e_idx[(min(b, c), max(b, c))]
                new_q.append((b, e2, base_f + fi, e1))
        verts, quads = new_v, new_q
    return verts, quads


def solidify(verts, polys, thickness, tags=None):
    """열린 면에 안쪽으로 두께를 준다. 테두리는 옆면으로 막는다. (정점, 다각형, 태그) 를 돌려준다.
    안쪽 면과 옆면의 태그는 바깥 면의 태그 뒤에 '#in', '#rim' 을 붙인다."""
    verts = np.asarray(verts, float)
    nrm = np.zeros_like(verts)
    for p in polys:
        a, b, c = verts[p[0]], verts[p[1]], verts[p[2]]
        fn = np.cross(b - a, c - a)
        for i in p:
            nrm[i] += fn
    ln = np.linalg.norm(nrm, axis=1, keepdims=True)
    nrm = nrm / np.where(ln > 1e-12, ln, 1.0)
    used = sorted({i for p in polys for i in p})
    remap = {i: k for k, i in enumerate(used)}
    outer = verts[used]
    inner = outer - nrm[used] * thickness
    n = len(used)
    out_v = np.vstack([outer, inner])
    out_p, out_t = [], []
    edges = {}
    for pi, p in enumerate(polys):
        q = tuple(remap[i] for i in p)
        out_p.append(q)
        out_t.append(tags[pi] if tags else None)
        out_p.append(tuple(n + i for i in reversed(q)))
        out_t.append((tags[pi] + "#in") if tags else None)
        for k in range(len(q)):
            a, b = q[k], q[(k + 1) % len(q)]
            edges[(a, b)] = pi
    for (a, b), pi in edges.items():
        if (b, a) not in edges:
            out_p.append((b, a, n + a, n + b))
            out_t.append((tags[pi] + "#rim") if tags else None)
    return out_v, out_p, out_t


def grid_hulls(points, cell=(0.6, 0.5, 0.5), min_pts=4):
    """점들을 격자 칸으로 나눠 칸마다 점 묶음을 돌려준다. 오목한 형상의 충돌체를 만들 때 쓴다."""
    pts = np.asarray(points, float)
    lo = pts.min(axis=0)
    keys = np.floor((pts - lo) / np.asarray(cell, float)).astype(int)
    groups = {}
    for k, p in zip(map(tuple, keys), pts):
        groups.setdefault(k, []).append(p)
    out = []
    for g in groups.values():
        g = np.asarray(g)
        if len(g) >= min_pts and np.linalg.matrix_rank(g - g.mean(axis=0), tol=1e-4) == 3:
            out.append(g)
        elif len(g) >= 3:                      # 얇은 판은 살짝 부풀려 껍질을 만든다
            c = g.mean(axis=0)
            _, _, vt = np.linalg.svd(g - c)
            out.append(np.vstack([g + vt[-1] * 0.01, g - vt[-1] * 0.01]))
    return out


def poly_hulls(verts, polys, cell=(0.4, 0.45, 0.35), thickness=0.03):
    """판 형상의 충돌체. 면을 격자 칸으로 나누고 칸 안에서 이어진 면끼리 묶어, 두께를 준 점 묶음을 돌려준다.
    개구부 맞은편 테두리가 한 덩어리로 묶여 구멍이 막히는 일을 줄인다."""
    verts = np.asarray(verts, float)
    nrm = np.zeros_like(verts)
    for p in polys:
        fn = np.cross(verts[p[1]] - verts[p[0]], verts[p[2]] - verts[p[0]])
        for i in p:
            nrm[i] += fn
    ln = np.linalg.norm(nrm, axis=1, keepdims=True)
    nrm = nrm / np.where(ln > 1e-12, ln, 1.0)
    lo = verts[sorted({i for p in polys for i in p})].min(axis=0)
    cells = {}
    for p in polys:
        key = tuple(np.floor((verts[list(p)].mean(axis=0) - lo) / np.asarray(cell, float)).astype(int))
        cells.setdefault(key, []).append(p)
    out = []
    for group in cells.values():
        parent = {}

        def find(i):
            while parent.setdefault(i, i) != i:
                parent[i] = parent[parent[i]]
                i = parent[i]
            return i

        for p in group:
            r = find(p[0])
            for i in p[1:]:
                parent[find(i)] = r
        comps = {}
        for p in group:
            comps.setdefault(find(p[0]), set()).update(p)
        for idx in comps.values():
            idx = sorted(idx)
            out.append(np.vstack([verts[idx], verts[idx] - nrm[idx] * thickness]))
    return out


# ---------------------------------------------------------------- 부드러운 형상
def soft_box(sx, sy, sz, r=0.02, mat="steel", at=(0, 0, 0), levels=2, crease=70.0):
    """모서리를 r 만큼 둥글린 상자. 모서리 근처에 받침 선을 넣은 틀을 세분화해서 만든다."""
    hs = [sx / 2, sy / 2, sz / 2]
    axes = []
    for h in hs:
        e = min(r * 1.6, h * 0.6)
        axes.append([-h, -h + e, h - e, h])
    idx, verts, quads = {}, [], []

    def vid(i, j, k):
        if (i, j, k) not in idx:
            idx[(i, j, k)] = len(verts)
            verts.append((axes[0][i], axes[1][j], axes[2][k]))
        return idx[(i, j, k)]

    for a in range(3):
        for b in range(3):
            quads.append((vid(a, b, 0), vid(a, b + 1, 0), vid(a + 1, b + 1, 0), vid(a + 1, b, 0)))
            quads.append((vid(a, b, 3), vid(a + 1, b, 3), vid(a + 1, b + 1, 3), vid(a, b + 1, 3)))
            quads.append((vid(a, 0, b), vid(a + 1, 0, b), vid(a + 1, 0, b + 1), vid(a, 0, b + 1)))
            quads.append((vid(a, 3, b), vid(a, 3, b + 1), vid(a + 1, 3, b + 1), vid(a + 1, 3, b)))
            quads.append((vid(0, a, b), vid(0, a, b + 1), vid(0, a + 1, b + 1), vid(0, a + 1, b)))
            quads.append((vid(3, a, b), vid(3, a + 1, b), vid(3, a + 1, b + 1), vid(3, a, b + 1)))
    v, q = subdivide(verts, quads, levels)
    return from_polys(v, q, mat, crease).move(*at)


def ellipse(rx, ry, seg=16, at=(0.0, 0.0), z=0.0, power=2.0):
    """XY 평면의 타원 고리(반시계). power 를 키우면 둥근 사각형에 가까워진다."""
    pts = []
    for i in range(seg):
        a = 2 * math.pi * i / seg
        c, s = math.cos(a), math.sin(a)
        pts.append((at[0] + rx * math.copysign(abs(c) ** (2.0 / power), c),
                    at[1] + ry * math.copysign(abs(s) ** (2.0 / power), s), z))
    return pts


def limb(stations, mat="steel", seg=14, axis="z", round_ends=True, power=2.0, crease=70.0):
    """(z, 중심x, 중심y, 반폭x, 반폭y) 단면들을 이은 몸통. 끝을 둥글게 닫는다."""
    secs = []
    st = list(stations)
    if round_ends:
        z0, cx, cy, rx, ry = st[0]
        z1 = st[1][0]
        d = min(rx, ry) * 0.55 * (1 if z1 > z0 else -1)
        st = [(z0 - d, cx, cy, rx * 0.45, ry * 0.45), (z0 - d * 0.45, cx, cy, rx * 0.85, ry * 0.85)] + st
        z0, cx, cy, rx, ry = st[-1]
        zp = st[-2][0]
        d = min(rx, ry) * 0.55 * (1 if z0 > zp else -1)
        st = st + [(z0 + d * 0.45, cx, cy, rx * 0.85, ry * 0.85), (z0 + d, cx, cy, rx * 0.45, ry * 0.45)]
    up = st[-1][0] > st[0][0]
    for z, cx, cy, rx, ry in st:
        ring = ellipse(rx, ry, seg, (cx, cy), z, power)
        secs.append(ring if up else ring[::-1])
    m = loft(secs, mat, crease=crease)
    if axis == "x":
        m.turn(pitch=90.0)
    elif axis == "y":
        m.turn(roll=-90.0)
    return m


def strip(path, width, thick, mat="steel", up=(0, 0, 1), closed=False):
    """path 를 따라가는 납작한 띠. up 쪽으로 thick 만큼 솟는다."""
    prof = [(-width / 2, 0.0), (width / 2, 0.0), (width / 2, thick), (-width / 2, thick)][::-1]
    return sweep(path, prof, mat, closed, crease=30.0, up=up)


def bolts(r_circle, n, r=0.008, h=0.006, mat="steel_dark", z=0.0, phase=0.0):
    """원 둘레에 놓은 볼트 머리 (축 Z)."""
    m = Mesh()
    for k in range(n):
        a = 2 * math.pi * (k + phase) / n
        m.add(cyl(r, h, mat, seg=6, at=(r_circle * math.cos(a), r_circle * math.sin(a), z + h / 2)))
    return m


def torus(r_major, r_minor, mat="steel", seg=32, tube_seg=10, arc=360.0):
    n = seg if arc >= 360.0 else seg + 1
    path = [(r_major * math.cos(math.radians(arc * i / seg)), r_major * math.sin(math.radians(arc * i / seg)), 0.0)
            for i in range(n)]
    return pipe(path, r_minor, mat, seg=tube_seg, closed=arc >= 360.0)
