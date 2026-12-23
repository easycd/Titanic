"""공장 건물의 외장. 지도에 있는 윤곽을 따라 벽(기둥 칸, 들어간 띠창, 문), 지붕(박공, 톱니, 환기창, 태양광), 옥상 설비를 세운다.

문, 창, 공조기, 집진기 같은 부품은 블렌더에서 만든 SourceArt/Env/plant_kit.npz 를 놓는다 (만드는 스크립트: blender/plant_kit.py).
벽의 u 는 윤곽을 반시계로 돌 때의 진행 방향이고, 바깥은 그 오른쪽이다.
"""
import math
import os

import numpy as np
import shapely
from shapely.geometry import LineString, Polygon, box

import mesh as M
import sitekit as K
from materials import tint as T

HERE = os.path.dirname(os.path.abspath(__file__))
SRC = os.path.abspath(os.path.join(HERE, "..", "..", "SourceArt", "Env"))
_KIT = {}


def kit(name):
    if not _KIT:
        d = {k: v for f in ("plant_kit.npz", "tree_kit.npz") for k, v in np.load(os.path.join(SRC, f)).items()}
        for key in {k.split(".")[0] for k in d}:
            m = M.Mesh()
            m.v, m.n, m.tri = d[key + ".v"].astype(float), d[key + ".n"].astype(float), d[key + ".tri"].astype(int)
            m.col, m.mat = d[key + ".col"].astype(float), [str(x) for x in d[key + ".mat"]]
            m.uv = M._box_uv(m.v, m.n)
            _KIT[key] = m
    return _KIT[name]


def put(buf, name, pos, yaw=0.0, scale=None, col="ffffff", hull=False):
    """부품을 놓는다. pos 는 (N, 3) 이나 한 점. hull 을 켜면 둘러싼 상자를 충돌체로 단다."""
    pos = np.asarray(pos, float).reshape(-1, 3)
    n = len(pos)
    yaw = np.broadcast_to(np.asarray(yaw, float), n)
    s = None if scale is None else np.broadcast_to(np.asarray(scale, float), (n, 3))
    m = kit(name)
    buf.inst(m, pos, yaw, s, np.tile(np.asarray(T(col) if isinstance(col, str) else col, float), (n, 1)))
    if hull:
        lo, hi = m.v.min(axis=0), m.v.max(axis=0)
        for i in range(n):
            k = np.ones(3) if s is None else s[i]
            a = math.radians(yaw[i])
            c = np.array([(x * k[0], y * k[1], z * k[2]) for x in (lo[0], hi[0]) for y in (lo[1], hi[1]) for z in (lo[2], hi[2])])
            r = np.c_[c[:, 0] * math.cos(a) - c[:, 1] * math.sin(a), c[:, 0] * math.sin(a) + c[:, 1] * math.cos(a), c[:, 2]]
            buf.hulls.append(r + pos[i])


def ccw(p):
    p = np.asarray(p, float)
    return p if K._area(p) > 0 else p[::-1]


class Wall:
    """외벽의 한 변. (a, z, d) 를 월드로 옮긴다: a 는 시작점에서 잰 거리, d 는 바깥으로 나온 거리."""

    def __init__(self, buf, p0, p1, run=0.0, z0=0.0):
        self.buf, self.p0, p1 = buf, np.asarray(p0, float), np.asarray(p1, float)
        self.len = float(np.hypot(*(p1 - self.p0)))
        self.u = (p1 - self.p0) / max(self.len, 1e-9)
        self.out = np.array([self.u[1], -self.u[0]])
        self.yaw = math.degrees(math.atan2(self.u[1], self.u[0]))
        self.run, self.z0 = run, z0

    def at(self, a, z, d=0.0):
        q = self.p0 + self.u * a + self.out * d
        return (q[0], q[1], z)

    def quad(self, a0, a1, z0, z1, mat, col, d=0.0, d1=None):
        if a1 - a0 < 1e-3 or z1 - z0 < 1e-3:
            return
        e = d if d1 is None else d1
        r, b = self.run, self.z0
        self.buf.quads([[self.at(a0, z0, d), self.at(a1, z0, d), self.at(a1, z1, e), self.at(a0, z1, e)]], mat, col,
                       [(r + a0, z0 - b), (r + a1, z0 - b), (r + a1, z1 - b), (r + a0, z1 - b)])

    def shelf(self, a0, a1, z, d0, d1, mat, col, up=True):
        q = [self.at(a0, z, d1), self.at(a1, z, d1), self.at(a1, z, d0), self.at(a0, z, d0)]
        self.buf.quads([q if up else q[::-1]], mat, col)

    def cheek(self, a, z0, z1, d0, d1, mat, col, right=True):
        q = [self.at(a, z0, d1), self.at(a, z0, d0), self.at(a, z1, d0), self.at(a, z1, d1)]
        self.buf.quads([q if right else q[::-1]], mat, col)

    def bar(self, a0, a1, z0, z1, d, mat, col, top=True, base=0.0):
        """벽에서 d 만큼 나온 띠나 기둥."""
        self.quad(a0, a1, z0, z1, mat, col, d)
        self.cheek(a0, z0, z1, base, d, mat, col, False)
        self.cheek(a1, z0, z1, base, d, mat, col, True)
        if top:
            self.shelf(a0, a1, z1, base, d, mat, col)
            self.shelf(a0, a1, z0, base, d, mat, col, False)

    def put(self, name, a, z, d=0.0, **kw):
        put(self.buf, name, self.at(a, z, d), self.yaw, **kw)


RECESS = 0.18


def facade(buf, poly, z0, zb, h, st, rng, keep=(), plain=(), ground=None, busy=None):
    """벽 전체. ground(x, y) 를 주면 변마다 땅 높이에 맞춰 턱과 문을 낮춘다. 창과 처마의 높이는 건물 전체가 같다. st 는 모양표, keep 은 (x, y, 반지름) 안에 아무것도 내지 않을 자리(완성차 출구), plain 은 창과 문이 없는 변,
    busy(x, y) 는 도로나 야적장이라 앞으로 튀어나온 것(문, 셔터, 하역장)을 달지 않을 자리인지 본다."""
    p = ccw(poly)
    q = np.roll(p, -1, axis=0)
    run = 0.0
    wall, low, trim = T(st["wall"]), T(st.get("low", st["wall"])), T(st["trim"])
    mat = st.get("mat", "b_iso")
    top = z0 + h
    for i in range(len(p)):
        w = Wall(buf, p[i], q[i], run, z0)
        run += w.len
        gz = z0
        if ground is not None:
            s = np.linspace(0.0, 1.0, max(2, int(w.len // 12.0) + 2))[:, None]
            g = ground(*(p[i] * (1 - s) + q[i] * s).T)
            gz, zb = min(float(g.max()), z0), float(g.min()) - 0.6
        w.quad(0.0, w.len, zb, gz + 0.9, "g_slab", T("9a9994"), 0.06)          # 콘크리트 턱
        w.shelf(0.0, w.len, gz + 0.9, 0.0, 0.06, "g_slab", T("9a9994"))
        zl = z0 + st.get("low_h", 4.6)
        n = max(1, int(round(w.len / st["bay"])))
        bay = w.len / n
        small = w.len < 7.0 or i in plain
        for k in range(n):
            a0, a1 = k * bay, (k + 1) * bay
            mid = w.p0 + w.u * (a0 + a1) / 2
            shut = any(np.hypot(mid[0] - x, mid[1] - y) < r + bay / 2 for x, y, r in keep)
            holes = []
            if not small:
                for b, (y0, y1) in enumerate(st["bands"]):
                    if y1 < h - 0.8 and not (shut and y0 < 7.5) and (k + b) % st.get("skip", 99) != st.get("skip", 99) - 1:
                        holes.append((z0 + y0, z0 + y1))
            z = gz + 0.9
            for y0, y1 in holes + [(top, None)]:            # 창 사이의 벽을 아래에서 위로 쌓는다
                for lo, hi, c in ((z, min(y0, zl), low), (max(z, zl), y0, wall)):
                    w.quad(a0, a1, lo, hi, mat, c)
                if y1 is None:
                    break
                b0, b1 = a0 + 0.45, a1 - 0.45
                for lo, hi, c in ((y0, min(y1, zl), low), (max(y0, zl), y1, wall)):
                    w.quad(a0, b0, lo, hi, mat, c)
                    w.quad(b1, a1, lo, hi, mat, c)
                w.shelf(b0, b1, y0, -RECESS, 0.0, "t_metal", trim)
                w.shelf(b0, b1, y1, -RECESS, 0.0, "t_metal", trim, False)
                w.cheek(b0, y0, y1, -RECESS, 0.0, "t_metal", trim, True)
                w.cheek(b1, y0, y1, -RECESS, 0.0, "t_metal", trim, False)
                if st.get("plain_glass"):                   # 둘레 건물은 창살을 재질 무늬로 대신한다
                    w.quad(b0, b1, y0, y1, "b_glass", T("9fb2bd"), -RECESS)
                    z = y1
                    continue
                m = max(1, int(round((b1 - b0) / 3.0)))
                sx = (b1 - b0) / m / 3.0
                pts = [w.at(b0 + (j + 0.5) * (b1 - b0) / m, y0, -0.06) for j in range(m)]
                put(buf, "window", pts, w.yaw, (sx, 1.0, (y1 - y0) / 1.8))
                z = y1
            if small or shut:
                continue
            c = (a0 + a1) / 2
            kind = rng.random()
            if busy is not None and (kind < st.get("shutter", 0.10) + st.get("dock", 0.0) or 0.34 <= kind < 0.42):
                f = np.array([w.at(c + s, 0.0, d)[:2] for s in (-3.4, 0.0, 3.4) for d in (0.5, 1.6, 2.8)])
                if busy(f[:, 0], f[:, 1]).any():
                    continue
            if kind < st.get("shutter", 0.10) and bay > 7.0:
                sz = st.get("door_h", 5.0) / 5.0
                w.put("shutter", c, gz, 0.02, col=st.get("door", "9fa8ad"), scale=(1.0, 1.0, sz), hull=False)
                w.put("door", min(c + 4.0, a1 - 0.8), gz, 0.02, col="5b6469")
                w.shelf(c - 3.4, c + 3.4, gz + 5.95 * sz, 0.0, 2.4, "t_metal", T("a9aeb1"))      # 차양
                w.shelf(c - 3.4, c + 3.4, gz + 5.8 * sz, 0.0, 2.4, "t_metal", T("888d90"), False)
                w.quad(c - 3.4, c + 3.4, gz + 5.8 * sz, gz + 5.95 * sz, "t_metal", trim, 2.4)
                w.cheek(c - 3.4, gz + 5.8 * sz, gz + 5.95 * sz, 0.0, 2.4, "t_metal", trim, False)
                w.cheek(c + 3.4, gz + 5.8 * sz, gz + 5.95 * sz, 0.0, 2.4, "t_metal", trim, True)
            elif kind < st.get("shutter", 0.10) + st.get("dock", 0.0):
                w.put("dock", c, gz, 0.02)
            elif kind < 0.34:
                w.put("louver", c, gz + 1.6, 0.02, col=st.get("louver", "a8adb0"))
            elif kind < 0.42:
                w.put("door", c, gz, 0.02, col="5b6469")
        step = max(1, st.get("pier", 1))
        if w.len > 3.0:
            for k in range(0, n + 1, step):                 # 칸 사이 기둥판과 홈통
                a = k * bay
                near = w.p0 + w.u * a
                if any(np.hypot(near[0] - x, near[1] - y) < r for x, y, r in keep):
                    continue
                lo, hi = max(a - 0.2, 0.0), min(a + 0.2, w.len)
                w.bar(lo, hi, gz + 0.9, top - 0.1, 0.14, mat, trim if st.get("pier_trim") else wall, top=False)
                if 0 < k < n and k % st.get("pipe", 2) == 0:
                    w.put("downpipe", a + 0.42, zb + 0.4, 0.02, scale=(1.0, 1.0, top - 1.0 - zb - 0.4), col=st["trim"])
                    w.put("hopper", a + 0.42, top - 0.95, 0.02, col=st["trim"])
        if st.get("stripe"):                                # 색 띠
            y0, y1, c = st["stripe"]
            w.quad(0.0, w.len, z0 + y0, z0 + y1, mat, T(c), 0.145)
            w.shelf(0.0, w.len, z0 + y1, 0.0, 0.145, "t_metal", T(c))
            w.shelf(0.0, w.len, z0 + y0, 0.0, 0.145, "t_metal", T(c), False)
        e = 0.32                                            # 처마 홈통과 두겁
        w.quad(-e, w.len + e, top - 0.30, top + 0.12, "t_metal", trim, e)
        w.shelf(-e, w.len + e, top - 0.30, 0.0, e, "t_metal", trim, False)
        w.shelf(-e, w.len + e, top + 0.12, -0.3, e, "t_metal", trim)


def _tri(poly):
    """다각형(shapely)을 삼각형 (점, 번호) 으로."""
    out = []
    for g in getattr(poly, "geoms", [poly]):
        if g.geom_type == "Polygon" and g.area > 0.02:
            out += [np.asarray(t.exterior.coords)[:3] for t in shapely.constrained_delaunay_triangles(g).geoms if t.area > 1e-4]
    if not out:
        return np.zeros((0, 3, 2))
    t = np.asarray(out)
    a = np.cross(t[:, 1] - t[:, 0], t[:, 2] - t[:, 0])
    t[a < 0] = t[a < 0][:, ::-1]
    return t


class Roof:
    """윤곽 위에 옆모습 prof [(가로 자리 0~period, 높이)] 를 되풀이해 덮는다. 골과 용마루는 긴 축(along)을 따라 간다."""

    def __init__(self, poly, z, prof, period, along=None, shift=0.0):
        self.poly = Polygon(ccw(poly)).buffer(0)
        cen, u, hu, hw = K.obb(np.asarray(poly, float))
        self.u = np.asarray(u if along is None else along, float)
        self.w = np.array([-self.u[1], self.u[0]])
        p = np.asarray(poly, float)
        self.s0, self.s1 = float((p @ self.u).min()), float((p @ self.u).max())
        t = p @ self.w
        self.t0, self.t1 = float(t.min()), float(t.max())
        n = max(1, int(round((self.t1 - self.t0) / period)))
        self.period = (self.t1 - self.t0) / n
        k = self.period / period
        self.prof = [(a * k, b) for a, b in prof]
        self.n, self.z = n, z

    def world(self, s, t):
        return self.u * s + self.w * t

    def strip(self, t0, t1, s0=None, s1=None):
        s0, s1 = self.s0 - 1 if s0 is None else s0, self.s1 + 1 if s1 is None else s1
        return Polygon([self.world(s0, t0), self.world(s1, t0), self.world(s1, t1), self.world(s0, t1)])

    def height(self, x, y):
        t = np.array([x, y]) @ self.w - self.t0
        f = t % self.period
        return self.z + float(np.interp(f, [a for a, _ in self.prof], [b for _, b in self.prof]))

    def cover(self, buf, mat, col, glass=None, gable=None, gable_col=None, floor=None):
        """면을 깔고, 높이가 튀는 곳은 유리(glass)로 세우고, 윤곽에 닿은 끝은 gable 벽으로 z 까지 막는다."""
        edge = self.poly.boundary
        base = self.z if floor is None else floor
        for i in range(self.n):
            o = self.t0 + i * self.period
            for (a0, z0), (a1, z1) in zip(self.prof[:-1], self.prof[1:]):
                if a1 - a0 < 1e-6:                          # 선 면 (톱니의 유리)
                    line = self.poly.intersection(LineString([self.world(self.s0 - 1, o + a0), self.world(self.s1 + 1, o + a0)]))
                    for g in getattr(line, "geoms", [line]):
                        if g.geom_type != "LineString" or g.length < 0.3:
                            continue
                        c = np.asarray(g.coords)[[0, -1]]
                        c = c if (c[1] - c[0]) @ self.u > 0 else c[::-1]
                        c = c if z1 < z0 else c[::-1]        # 낮은 쪽을 본다
                        lo, hi = self.z + min(z0, z1), self.z + max(z0, z1)
                        w = Wall(buf, c[1], c[0], 0.0, lo)
                        kerb = min(0.5, (hi - lo) * 0.25)
                        w.quad(0, w.len, lo, lo + kerb, gable or "b_iso", gable_col)
                        m = max(1, int(round(w.len / 3.0)))
                        put(buf, "window", [w.at((j + 0.5) * w.len / m, lo + kerb, -0.12) for j in range(m)], w.yaw,
                            (w.len / m / 3.0, 1.0, (hi - lo - kerb) / 1.8))
                    continue
                piece = self.poly.intersection(self.strip(o + a0, o + a1))
                tri = _tri(piece)
                if not len(tri):
                    continue
                t = tri @ self.w - o
                z = self.z + z0 + (t - a0) / (a1 - a0) * (z1 - z0)
                g = (z1 - z0) / (a1 - a0)
                nrm = np.array([-g * self.w[0], -g * self.w[1], 1.0])
                v = np.concatenate([tri, z[..., None]], axis=2).reshape(-1, 3)
                sgn = -1.0 if g > 0 else 1.0
                uv = np.stack([tri @ self.u, sgn * (t - (a1 if g > 0 else a0))], axis=2).reshape(-1, 2)
                buf.add(v, nrm / np.linalg.norm(nrm), uv, np.arange(len(v)).reshape(-1, 3), mat, col)
                if gable is None:
                    continue
                for g2 in getattr(piece, "geoms", [piece]):
                    if g2.geom_type != "Polygon":
                        continue
                    r = np.asarray(shapely.geometry.polygon.orient(g2).exterior.coords)
                    for c0, c1 in zip(r[:-1], r[1:]):
                        if np.hypot(*(c1 - c0)) < 0.05 or edge.distance(shapely.Point((c0 + c1) / 2)) > 0.01:
                            continue
                        h0, h1 = (self.z + z0 + ((c @ self.w - o) - a0) / (a1 - a0) * (z1 - z0) for c in (c0, c1))
                        if max(h0, h1) - base < 0.02:
                            continue
                        ln = float(np.hypot(*(c1 - c0)))
                        buf.quads([[(*c0, base), (*c1, base), (*c1, h1), (*c0, h0)]], gable, gable_col,
                                  [(0, base - self.z), (ln, base - self.z), (ln, h1 - self.z), (0, h0 - self.z)])

    def lines(self, at, inset=5.0):
        """되풀이마다 가로 자리 at 을 지나는 선분들 (윤곽에서 inset 안쪽). (s0, s1, t)"""
        inner = self.poly.buffer(-inset)
        out = []
        for i in range(self.n):
            t = self.t0 + i * self.period + at
            g = inner.intersection(LineString([self.world(self.s0 - 1, t), self.world(self.s1 + 1, t)]))
            for q in getattr(g, "geoms", [g]):
                if q.geom_type == "LineString" and q.length > 6.0:
                    c = np.asarray(q.coords) @ self.u
                    out.append((float(c.min()), float(c.max()), t))
        return out

    @property
    def yaw(self):
        return math.degrees(math.atan2(self.u[1], self.u[0]))

    def monitors(self, buf, ridge, col, every=1, inset=8.0, scale=1.0):
        """용마루 환기창을 6 m 칸으로 잇는다."""
        z = self.z + dict((round(a, 3), b) for a, b in self.prof).get(round(ridge, 3), max(b for _, b in self.prof))
        for i, (s0, s1, t) in enumerate(self.lines(ridge, inset)):
            n = int((s1 - s0) // (6.0 * scale))
            if i % every or n < 2:
                continue
            c = (s0 + s1) / 2
            s = c + (np.arange(n) - (n - 1) / 2) * 6.0 * scale
            pos = [(*self.world(a, t), z + 0.05) for a in s]
            put(buf, "monitor", pos, self.yaw, (scale, scale, scale), col)
            put(buf, "monitor_end", pos[-1], self.yaw, (scale,) * 3, col)
            put(buf, "monitor_end", pos[0], self.yaw + 180.0, (scale,) * 3, col)
            e = self.world(c, t)
            half = n * 3.0 * scale
            q = [self.world(c + a * half, t + b * 1.9 * scale) for a in (-1, 1) for b in (-1, 1)]
            buf.hulls.append(np.array([(x, y, zz) for x, y in q for zz in (z - 0.5, z + 2.1 * scale)]))

    def slab(self, buf, s0, s1, a0, a1, i, lift, mat, col, uv=None):
        """i 번째 되풀이의 경사면 위에 붙는 판 (채광판, 태양광)."""
        o = self.t0 + i * self.period
        xs, zs = [a for a, _ in self.prof], [b for _, b in self.prof]
        za, zb = (self.z + float(np.interp(a, xs, zs)) + lift for a in (a0, a1))
        q = [(*self.world(s0, o + a0), za), (*self.world(s1, o + a0), za), (*self.world(s1, o + a1), zb), (*self.world(s0, o + a1), zb)]
        buf.quads([q], mat, col, uv or [(s0, a0), (s1, a0), (s1, a1), (s0, a1)])

    def skylights(self, buf, spans, pitch=12.0, wide=1.2, inset=3.0, col="cfd9d6"):
        inner = self.poly.buffer(-inset)
        shapely.prepare(inner)
        for i in range(self.n):
            for a0, a1 in spans:
                for s in np.arange(self.s0 + pitch / 2, self.s1, pitch):
                    if inner.contains(self.strip(self.t0 + i * self.period + a0, self.t0 + i * self.period + a1, s, s + wide)):
                        self.slab(buf, s, s + wide, a0, a1, i, 0.05, "t_gloss", T(col))


def solar(buf, poly, z, u, rng, avoid=(), pitch=5.6, size=(11.3, 4.56), tilt=7.0, inset=4.0, aisle=9, fill=0.95):
    """평지붕의 태양광. 남쪽(-Y 쪽)으로 조금 눕힌 판을 줄지어 놓고 점검 통로를 비운다."""
    area = Polygon(poly).buffer(-inset)
    for r in avoid:
        area = area.difference(box(*r))
    shapely.prepare(area)
    u = np.asarray(u, float)
    w = np.array([-u[1], u[0]])
    p = np.asarray(poly, float)
    s, t = p @ u, p @ w
    rise = size[1] * math.sin(math.radians(tilt))
    n = 0
    top, side = [], []
    for j, b in enumerate(np.arange(t.min() + inset, t.max() - inset, pitch)):
        if j % aisle == aisle - 1:
            continue
        for i, a in enumerate(np.arange(s.min() + inset, s.max() - inset, size[0] + 0.35)):
            if i % 6 == 5 or rng.random() > fill:
                continue
            c = [u * (a + dx) + w * (b + dy) for dx, dy in ((0, 0), (size[0], 0), (size[0], size[1]), (0, size[1]))]
            if not area.contains(Polygon(c)):
                continue
            zz = (z + 0.35, z + 0.35, z + 0.35 + rise, z + 0.35 + rise)
            top.append([(*q, h) for q, h in zip(c, zz)])
            for k in range(4):                              # 가장자리와 그 아래 그늘
                m = (k + 1) % 4
                side.append([(*c[k], z), (*c[m], z), (*c[m], zz[m]), (*c[k], zz[k])])
            n += 1
    if top:
        uv = np.tile([(0, 0), (size[0], 0), (size[0], size[1]), (0, size[1])], (len(top), 1))
        buf.quads(top, "b_solar", T("1d2b45"), uv)
        buf.quads(side, "t_matte", T("2b2e32"))
    return n


def scatter(poly, rng, count, inset, gap, avoid=()):
    """윤곽 안에 서로 gap 이상 떨어진 점."""
    inner = Polygon(poly).buffer(-inset)
    for r in avoid:
        inner = inner.difference(box(*r) if not hasattr(r, "geom_type") else r)
    if inner.is_empty:
        return []
    shapely.prepare(inner)
    x0, y0, x1, y1 = inner.bounds
    out = []
    for _ in range(count * 30):
        if len(out) >= count:
            break
        q = np.array([rng.uniform(x0, x1), rng.uniform(y0, y1)])
        if inner.contains(shapely.Point(q)) and all(np.hypot(*(q - r)) > gap for r in out):
            out.append(q)
    return out
