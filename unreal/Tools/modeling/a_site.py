"""부지 밖 주변. 실측 지도와 고도 자료(Tools/geo/ulsan.json.gz)를 공장 좌표로 그대로 옮긴다.

원점은 실제 EV 공장 1동 윤곽의 강 쪽 서쪽 모서리이고 +X 는 강을 따라 하류로 간다.
의장 건물(a_building)은 1동의 그 모서리 180 x 108 m 를 차지한다. 1동의 나머지와 2·3동은 여기서 겉모습만 만든다.
지형, 물가, 도로, 건물 윤곽, 탱크, 송전탑은 지도에 있는 그대로다. 건물 높이와 외장, 나무와 주차 차량 하나하나의
자리는 지도에 없어서 종류와 넓이에 맞춰 정한다. 풀, 물결, 창, 차선 같은 무늬는 재질 셰이더가 그린다.
"""
import json
import math
import os
from collections import defaultdict

import numpy as np
import shapely
from PIL import ImageDraw
from scipy import ndimage
from scipy.interpolate import LinearNDInterpolator
from scipy.spatial import ConvexHull, Delaunay, cKDTree

import mesh as M
import roadkit
import siteland as SL
import sitekit as K
import siteplant
import siteship
from asset import Asset
from materials import tint as T

Z_WATER, Z_LAND, BLD = SL.Z_WATER, SL.Z_LAND, SL.BLD
ROOF_Z, PARAPET = 13.35, 1.25                       # 의장 건물 지붕 윗면, 난간벽 높이

# 1동에서 의장 건물과 둘레 통로(15 m)를 뺀 나머지, 2동, 3동. 지도의 건물 윤곽이다.
HALL_A = [(195.0, 0.0), (560.5, 0.0), (560.5, 148.4), (236.3, 148.4), (236.3, 189.0), (180.5, 189.0), (180.5, 289.6),
          (0.0, 289.6), (0.0, 123.0), (195.0, 123.0)]
HALL_B = [(261.6, 162.8), (631.4, 162.8), (631.4, 281.4), (261.6, 281.4)]
HALL_C = [(670.2, 3.5), (931.5, 3.5), (931.5, 13.0), (943.8, 13.0), (943.8, 33.4), (931.5, 33.4), (931.5, 263.0),
          (712.3, 263.0), (712.3, 286.6), (692.5, 286.6), (692.5, 263.0), (670.2, 263.0)]
RECTS_A = [(195.0, 0.0, 560.5, 148.4), (0.0, 123.0, 195.0, 148.4), (0.0, 148.4, 180.5, 289.6), (180.5, 148.4, 236.3, 189.0)]
RECTS_B = [(261.6, 162.8, 631.4, 281.4)]
RECTS_C = [(670.2, 3.5, 931.5, 263.0), (931.5, 13.0, 943.8, 33.4), (692.5, 263.0, 712.3, 286.6)]
LINKS = [[(560.5, 126.6, 613.3, 148.4), (597.3, 148.4, 613.3, 162.8)], [(631.4, 271.5, 686.2, 281.4), (670.2, 263.0, 686.2, 271.5)]]
HALL_IDS = {1475182543, 1475182544, 1475182586, 1475182587, 1475182588}
HALL_RECTS = RECTS_A + RECTS_B + RECTS_C + [(-0.3, -0.3, 195.0, 123.0)]
LAWN = (-18.0, -45.0, 940.0, -26.0)                 # 구내 도로 사이의 녹지 띠 (추정)

GROUND = {SL.URBAN: ("g_hard", "787874"), SL.GRASS: ("g_soft", "66783f"), SL.WOOD: ("g_canopy", "4a6336"),
          SL.FARM: ("g_farm", "8d8c58"), SL.REED: ("g_reed", "a48a55"), SL.BARE: ("g_bare", "8d7c60"),
          SL.SAND: ("g_bare", "cdbd95"), SL.ROCK: ("g_rock", "85837d"), SL.YARD: ("g_plant", "56585a"),
          SL.TOWN: ("g_hard", "7b7a75")}
BANDS = [(0.0, 600.0, 12.0), (600.0, 2400.0, 30.0), (2400.0, 6000.0, 80.0), (6000.0, 1e9, 220.0)]


def site_dist(x, y):
    """EV 공장 부지에서 떨어진 거리."""
    x, y = np.asarray(x, float), np.asarray(y, float)
    return np.hypot(np.maximum(np.maximum(-100.0 - x, x - 1050.0), 0), np.maximum(np.maximum(-150.0 - y, y - 320.0), 0))


def in_rect(r, x, y, pad=0.0):
    return (x > r[0] - pad) & (x < r[2] + pad) & (y > r[1] - pad) & (y < r[3] + pad)


def in_halls(x, y, pad=0.0):
    out = np.zeros(np.shape(x), bool)
    for r in HALL_RECTS + [BLD]:
        out |= in_rect(r, x, y, pad)
    return out


def smooth(t):
    t = np.clip(t, 0.0, 1.0)
    return t * t * (3 - 2 * t)


def pick(rng, table):
    """(값, 비중) 목록에서 하나."""
    w = np.array([t[1] for t in table], float)
    return table[int(rng.choice(len(table), p=w / w.sum()))][0]


def ring_of(pts):
    """닫힌 윤곽에서 겹친 점을 뺀다."""
    p = np.asarray(pts, float)
    keep = np.concatenate([[True], np.hypot(*np.diff(p, axis=0).T) > 0.05])
    p = p[keep]
    if len(p) > 2 and np.hypot(*(p[0] - p[-1])) < 0.05:
        p = p[:-1]
    return p


def corners(x0, y0, x1, y1, z0, z1):
    return np.array([(x, y, z) for x in (x0, x1) for y in (y0, y1) for z in (z0, z1)])


def strut(buf, p0, p1, r, mat, col):
    """두 점을 잇는 네모 막대."""
    p0, p1 = np.asarray(p0, float), np.asarray(p1, float)
    ax = (p1 - p0) / np.linalg.norm(p1 - p0)
    u = np.cross(ax, (0, 0, 1) if abs(ax[2]) < 0.9 else (1, 0, 0))
    u /= np.linalg.norm(u)
    w = np.cross(ax, u)
    ring = [u * r + w * r, -u * r + w * r, -u * r - w * r, u * r - w * r]
    buf.quads([[p0 + ring[k], p0 + ring[(k + 1) % 4], p1 + ring[(k + 1) % 4], p1 + ring[k]] for k in range(4)], mat, col)


def obox(buf, cx, cy, yaw, lx, ly, z0, z1, mat, col=None, hull=False, roof=None, roof_col=None, base=None):
    """yaw(도) 만큼 돌린 상자."""
    a = math.radians(yaw)
    u, w = np.array([math.cos(a), math.sin(a)]), np.array([-math.sin(a), math.cos(a)])
    o = np.array([cx, cy])
    c = [o + u * sx * lx / 2 + w * sy * ly / 2 for sx, sy in ((-1, -1), (1, -1), (1, 1), (-1, 1))]
    buf.prism(c, z0, z1, mat, roof or mat, col, col if roof_col is None else roof_col, base=z0 if base is None else base)
    if hull:
        buf.hulls.append(np.array([(x, y, z) for x, y in c for z in (z0, z1)]))


# ---------------------------------------------------------------- 지면
class Ground:
    """삼각형으로 나눈 지면. z() 는 그 메시 표면의 높이라서 도로와 건물이 지면에 정확히 앉는다."""

    def __init__(self, L):
        self.L = L
        rng = np.random.default_rng(11)
        fx0, fy0, fx1, fy1, _ = SL.FAR
        pts = []
        for lo, hi, step in BANDS:
            x0, x1 = max(fx0, -100.0 - hi), min(fx1, 1050.0 + hi)
            y0, y1 = max(fy0, -150.0 - hi), min(fy1, 320.0 + hi)
            xs, ys = np.arange(x0, x1 + step, step), np.arange(y0, y1 + step, step * 0.866)
            gx, gy = np.meshgrid(xs, ys)
            gx = gx + (np.arange(len(ys)) % 2)[:, None] * step / 2 + (rng.random(gx.shape) - 0.5) * step * 0.3
            gy = gy + (rng.random(gy.shape) - 0.5) * step * 0.3
            d = site_dist(gx, gy)
            m = (d >= lo) & (d < hi) & (gx >= fx0) & (gx <= fx1) & (gy >= fy0) & (gy <= fy1)
            pts.append(np.c_[gx[m], gy[m]])
        for g, sd, levels in ((L.near, L.sd_near, (-3.0, 0.7, 5.2, 10.0)), (L.far, L.sd_far, (-4.0, 2.0, 9.0))):
            cx, cy = g.centers()
            for level in levels:                                    # 물가를 따라 촘촘히
                iy, ix = np.nonzero(np.abs(sd - level) < g.step * 0.6)
                pts.append(self._thin(cx[ix], cy[iy], g is L.far, (5.0, 18.0, 50.0, 120.0)))
        cls = L.cls_near                                            # 지면 종류가 바뀌는 경계도 촘촘히
        edge = np.zeros(cls.shape, bool)
        edge[:, 1:] |= cls[:, 1:] != cls[:, :-1]
        edge[:, :-1] |= cls[:, 1:] != cls[:, :-1]
        edge[1:, :] |= cls[1:, :] != cls[:-1, :]
        edge[:-1, :] |= cls[1:, :] != cls[:-1, :]
        cx, cy = L.near.centers()
        iy, ix = np.nonzero(edge)
        x, y = cx[ix], cy[iy]
        m = site_dist(x, y) < 1200.0
        pts.append(self._thin(x[m], y[m], False, (2.5, 2.5, 2.5, 2.5)))
        p = np.vstack(pts)
        p = p[~in_rect(BLD, p[:, 0], p[:, 1], 3.0)]
        bx0, by0, bx1, by1 = BLD                                    # 건물 자리는 비운다
        xs, ys = np.arange(bx0, bx1 + 0.1, 4.0), np.arange(by0, by1 + 0.1, 4.0)
        ring = [np.c_[xs, np.full(len(xs), by0)], np.c_[xs, np.full(len(xs), by1)],
                np.c_[np.full(len(ys) - 2, bx0), ys[1:-1]], np.c_[np.full(len(ys) - 2, bx1), ys[1:-1]]]
        p = np.unique(np.round(np.vstack([p] + ring), 2), axis=0)
        self.p = p
        self.zv = L.height(p[:, 0], p[:, 1])
        self.tri = Delaunay(p)
        self._interp = LinearNDInterpolator(self.tri, self.zv)

    def _thin(self, x, y, far, spacing):
        d = site_dist(x, y)
        keep = ~self.L.near.inside(x, y) if far else np.ones(len(x), bool)
        sp = np.select([d < 600.0, d < 2400.0, d < 6000.0], spacing[:3], spacing[3])
        key = np.c_[np.floor(x / sp), np.floor(y / sp), sp]
        _, idx = np.unique(key[keep], axis=0, return_index=True)
        return np.c_[x[keep][idx], y[keep][idx]]

    def z(self, x, y):
        x, y = np.asarray(x, float), np.asarray(y, float)
        v = self._interp(x, y)
        bad = np.isnan(v)
        if np.any(bad):
            v = np.where(bad, self.L.height(x, y), v)
        return v

    def build(self, a):
        L, p, z = self.L, self.p, self.zv
        t = self.tri.simplices.copy()
        c = p[t].mean(axis=1)
        sd = L.shore(p[:, 0], p[:, 1])
        keep = ~in_rect(BLD, c[:, 0], c[:, 1]) & ~np.all(sd[t] < -12.0, axis=1)
        t, c = t[keep], c[keep]
        v = np.c_[p, z]
        fn = np.cross(v[t[:, 1]] - v[t[:, 0]], v[t[:, 2]] - v[t[:, 0]])
        flip = fn[:, 2] < 0
        t[flip] = t[flip][:, ::-1]
        fn[flip] *= -1
        n = np.zeros_like(v)
        for k in range(3):
            np.add.at(n, t[:, k], fn)
        n /= np.maximum(np.linalg.norm(n, axis=1, keepdims=True), 1e-9)
        kv, kc = L.kind(p[:, 0], p[:, 1]), L.kind(c[:, 0], c[:, 1])
        col = np.array([T(GROUND[k][1]) for k in range(10)])[kv]
        col[sd < 0.4] = T("5a5346")                                 # 물 밑 뻘
        mats = np.array([GROUND[k][0] for k in range(10)])[kc]
        mats[L.shore(c[:, 0], c[:, 1]) < 0.3] = "g_bare"
        buf = K.Buf()
        buf.add(v, n, p, t, mats.tolist(), col)
        self._skirt(buf)
        self._hulls(buf)
        buf.into(a.part("land"))

    def _skirt(self, buf):
        """자료가 끝나는 곳에서 지평선까지. 물이면 물로, 땅이면 숲으로 잇는다."""
        fx0, fy0, fx1, fy1, _ = SL.FAR
        n = 48
        edge = [(fx0 + (fx1 - fx0) * i / n, fy0) for i in range(n)] + [(fx1, fy0 + (fy1 - fy0) * i / n) for i in range(n)] + \
               [(fx1 - (fx1 - fx0) * i / n, fy1) for i in range(n)] + [(fx0, fy1 - (fy1 - fy0) * i / n) for i in range(n)]
        e = np.asarray(edge)
        mid = np.array([(fx0 + fx1) / 2, (fy0 + fy1) / 2])
        out = mid + (e - mid) * 6.0
        z = self.z(e[:, 0], e[:, 1])
        wet = self.L.shore(e[:, 0], e[:, 1]) < 0
        self.far_water = K.Buf()
        for i in range(len(e)):
            j = (i + 1) % len(e)
            if wet[i] and wet[j]:
                q = [(*e[i], Z_WATER), (*out[i], Z_WATER), (*out[j], Z_WATER), (*e[j], Z_WATER)]
                self.far_water.quads([q], "g_water", col=T("1e3f52"))
            else:
                q = [(*e[i], z[i]), (*out[i], max(z[i], 40.0)), (*out[j], max(z[j], 40.0)), (*e[j], z[j])]
                buf.quads([q], "g_canopy", col=T("4a6336"))

    def _hulls(self, buf):
        """충돌체. 평평한 곳은 큰 칸 하나로, 굴곡진 곳은 잘게 나눈 기둥으로 덮는다."""
        L = self.L
        fx0, fy0, fx1, fy1, _ = SL.FAR

        def emit(x0, y0, x1, y1, f):
            pieces = [(x0, y0, x1, y1)]
            if x0 < BLD[2] and x1 > BLD[0] and y0 < BLD[3] and y1 > BLD[1]:
                pieces = [(x0, y0, x1, min(y1, BLD[1])), (x0, max(y0, BLD[3]), x1, y1),
                          (x0, max(y0, BLD[1]), min(x1, BLD[0]), min(y1, BLD[3])),
                          (max(x0, BLD[2]), max(y0, BLD[1]), x1, min(y1, BLD[3]))]
            for a0, b0, a1, b1 in pieces:
                if a1 - a0 < 0.05 or b1 - b0 < 0.05:
                    continue
                xy = [(a0, b0), (a1, b0), (a1, b1), (a0, b1)]
                zc = [f(x, y) for x, y in xy]
                lo = min(zc) - 2.0
                buf.hulls.append(np.array([(x, y, zz) for (x, y), zz in zip(xy, zc)] + [(x, y, lo) for x, y in xy]))

        def rec(x0, y0, s):
            d = float(site_dist(x0 + s / 2, y0 + s / 2))
            tol, smin = (0.25, 16.0) if d < 300.0 + s else (1.5, 64.0) if d < 2500.0 else (1e9, 256.0)
            gx, gy = np.meshgrid(np.linspace(x0, x0 + s, 5), np.linspace(y0, y0 + s, 5))
            z = L.height(gx, gy)
            u, w = np.meshgrid(np.linspace(0, 1, 5), np.linspace(0, 1, 5))
            flat = z[0, 0] * (1 - u) * (1 - w) + z[0, 4] * u * (1 - w) + z[4, 0] * (1 - u) * w + z[4, 4] * u * w
            if s > smin and float(np.abs(z - flat).max()) > tol:
                h = s / 2
                for dx in (0, h):
                    for dy in (0, h):
                        rec(x0 + dx, y0 + dy, h)
                return

            def f(x, y):
                a, b = (x - x0) / s, (y - y0) / s
                return float(z[0, 0] * (1 - a) * (1 - b) + z[0, 4] * a * (1 - b) + z[4, 0] * (1 - a) * b + z[4, 4] * a * b)
            emit(x0, y0, min(x0 + s, fx1), min(y0 + s, fy1), f)

        for x0 in np.arange(fx0, fx1, 256.0):
            for y0 in np.arange(fy0, fy1, 256.0):
                rec(float(x0), float(y0), 256.0)


def build_water(a, G):
    L = G.L
    fx0, fy0, fx1, fy1, _ = SL.FAR
    step = 250.0
    xs, ys = np.arange(fx0, fx1 + 1, step), np.arange(fy0, fy1 + 1, step)
    gx, gy = np.meshgrid(xs, ys)
    wet = L.shore(gx, gy) < step * 1.5
    cell = wet[:-1, :-1] | wet[1:, :-1] | wet[:-1, 1:] | wet[1:, 1:]
    iy, ix = np.nonzero(cell)
    idx = np.arange(gx.size).reshape(gx.shape)
    tri = np.concatenate([np.c_[idx[iy, ix], idx[iy, ix + 1], idx[iy + 1, ix + 1]], np.c_[idx[iy, ix], idx[iy + 1, ix + 1], idx[iy + 1, ix]]])
    sea = smooth((gx.ravel() - 2500.0) / 4000.0)[:, None]          # 강은 짙은 녹색, 바다로 갈수록 푸르다
    col = np.asarray(T("2a403d")) * (1 - sea) + np.asarray(T("1f3c4c")) * sea
    buf = G.far_water
    buf.add(np.c_[gx.ravel(), gy.ravel(), np.full(gx.size, Z_WATER)], (0, 0, 1), None, tri, "g_water", col)
    buf.hulls.append(corners(fx0, fy0, fx1, fy1, Z_WATER - 6.0, Z_WATER - 0.4))     # 수면 바로 아래에서 걸린다
    buf.into(a.part("water"))


# ---------------------------------------------------------------- 도로
LANES = dict(trunk=(4, 3), primary=(4, 3), secondary=(4, 2), tertiary=(2, 1), unclassified=(2, 1), motorway=(4, 2))
PLAIN = dict(residential=6.0, living_street=5.0, service=4.5, road=6.0)
PATHS = dict(footway=2.2, path=1.8, cycleway=3.0, pedestrian=5.0, steps=2.0, track=3.0)
PRIORITY = dict(trunk=6, primary=5, secondary=4, tertiary=3, unclassified=2, residential=1, living_street=1, road=1, service=0)
REACH = dict(trunk=1e9, primary=1e9, secondary=1e9, motorway=1e9, tertiary=6000.0, unclassified=6000.0, residential=4000.0,
             living_street=4000.0, road=4000.0, service=2500.0)


CROSSINGS = [(3300.0, -300.0, 3600.0, -180.0), (2900.0, -230.0, 3020.0, -130.0)]     # 선적 길이 지도의 도로를 건너는 곳 (x0, y0, x1, y1)


def road_spec(r):
    """(재질, 폭, 우선순위, 닿는 거리). 그리지 않는 길이면 None."""
    c = r["c"]
    if c == "transfer":
        return ("road_2", float(r.get("w") or 7.6), 1, 1e9) if r["l"] == 2 else ("road_1", 4.2, 1, 1e9)
    base = c.replace("_link", "")
    one = bool(r.get("o"))
    n = int(r["l"]) if r.get("l") else 0
    if base in LANES or (c == "service" and n >= 2):
        if c.endswith("_link"):
            n = n or (1 if one else 2)
        n = n or LANES.get(base, (2, 1))[1 if one else 0]
        n = min(n, 4) if one else min(max(n, 2), 8)
        return (f"road_o{n}" if one else f"road_{n}"), n * 3.3 + 1.0, PRIORITY.get(base, 0), REACH.get(base, 2500.0)
    if c in PLAIN:
        return "road_0", float(r.get("w") or PLAIN[c]), PRIORITY[c], REACH[c]
    return None


def road_lift(x, y):
    """노면을 지면에서 띄우는 높이. 먼 곳은 지면이 거칠어서 더 띄운다. 자리로 정하므로 이어지는 길끼리 높이가 맞는다."""
    return np.interp(site_dist(x, y), [800.0, 1100.0, 2500.0, 3200.0], [0.08, 0.25, 0.25, 0.9])


def ease(s, z, span=30.0, grade=0.20, most=4.0):
    """땅을 따라간 노면 높이를 다듬는다. span 보다 좁은 도랑은 메우고, 땅이 계단처럼 꺼진 자리는 grade 기울기의 둑으로 잇는다 (낮은 쪽을 돋운다).
    산비탈처럼 길게 가파른 곳에서 한없이 뜨지 않게 돋우는 높이는 most 까지."""
    z0 = z.copy()
    fine = np.arange(s[0], s[-1] + 1.5, 3.0)
    n = max(int(span / 3.0) | 1, 3)
    zf = np.interp(fine, s, z)
    closed = ndimage.minimum_filter1d(ndimage.maximum_filter1d(zf, n, mode="nearest"), n, mode="nearest")
    z = np.maximum(z, np.interp(s, fine, closed))
    for i in range(1, len(z)):
        z[i] = max(z[i], z[i - 1] - grade * (s[i] - s[i - 1]))
    for i in range(len(z) - 2, -1, -1):
        z[i] = max(z[i], z[i + 1] - grade * (s[i + 1] - s[i]))
    return np.minimum(z, z0 + most)


def runs(ok):
    """참이 이어지는 구간들 (점 둘 이상)."""
    out, start = [], None
    for i, v in enumerate(ok):
        if v and start is None:
            start = i
        if not v and start is not None:
            if i - start >= 2:
                out.append(slice(start, i))
            start = None
    if start is not None and len(ok) - start >= 2:
        out.append(slice(start, len(ok)))
    return out


def cliffs(s, z, steep=0.6, rise=3.0):
    """길을 따라 벼랑처럼 선 구간의 점들 (기울기 steep 초과로 rise 넘게 오르내린다). 지도의 길은 굴이나 깎은 비탈로 들어가는데
    지면 자료에는 산만 있는 자리다. 거기는 길을 그리지 않는다."""
    out = np.zeros(len(z), bool)
    g = np.abs(np.diff(z)) > steep * np.maximum(np.diff(s), 1e-6)
    for run in runs(np.r_[g, False] | np.r_[False, g]):
        if np.ptp(z[run]) > rise:
            out[run] = True
    return out


def unfold(c, p, width):
    """굽이 안쪽에서 뒤집히는(가장자리가 거꾸로 가는) 점을 뺀 번호. 보도처럼 길 옆으로 밀어 낸 선에 쓴다."""
    keep = np.arange(len(c))
    for _ in range(12):
        if len(keep) < 3:
            break
        q = c[keep]
        nl, _ = K.normals(q)
        d = np.diff(p[keep], axis=0)
        bad = np.zeros(len(keep) - 1, bool)
        for e in (q, q + nl * width / 2, q - nl * width / 2):
            bad |= (np.diff(e, axis=0) * d).sum(axis=1) <= 0.05 * (d * d).sum(axis=1)
        if not bad.any():
            break
        drop = np.flatnonzero(bad) + 1                              # 뒤집힌 마디의 뒤쪽 점. 마지막 점이면 앞쪽 점
        drop = np.where(drop == len(keep) - 1, drop - 1, drop)
        drop = drop[(drop > 0) & (drop < len(keep) - 1)]
        if not len(drop):
            break
        keep = np.delete(keep, drop)
    return keep


class Roads:
    def __init__(self, G, data):
        import yard as Y
        self.G, self.L, self.data = G, G.L, data
        self.ways = []
        ends = {}
        for i, r in enumerate(data["roads"]):
            p = np.asarray(r["p"], float)
            if r.get("t") or len(p) < 2:
                continue
            if r["c"] == "service":                                 # 지도의 구내 도로가 건물 에이프런에 걸친다. 그 밖으로 옮긴다
                m = (p[:, 1] > -17.0) & (p[:, 1] < -9.0) & (p[:, 0] > 0.0) & (p[:, 0] < 945.0)
                p[m, 1] = -19.5
            w = dict(r, p=p, i=i)
            spec = road_spec(w)
            if spec is not None and float(site_dist(*p.T).min()) < spec[3]:        # 지도의 꺾인 선을 곡선으로 편다. 끝점은 그대로라 이어진 길과 맞는다
                w["p"] = p = Y.smooth_line(p, floor=max(6.0, spec[1] / 2 + 1.0))
            w["length"] = float(np.hypot(*np.diff(p, axis=0).T).sum())
            self.ways.append(w)
            for q in (r["p"][0], r["p"][-1]):
                ends.setdefault((round(q[0], 1), round(q[1], 1)), []).append(bool(r.get("b")))
            w["ends"] = [(round(q[0], 1), round(q[1], 1)) for q in (r["p"][0], r["p"][-1])]
        yard = _yard_layout()                                       # 완성차가 야적장까지 달리는 길과 셔틀 회차로. 끝까지 그린다
        route = np.asarray(yard["route"], float)
        route = route[int(np.argmax(route[:, 0] < BLD[0] - 0.5)):]     # 에이프런 위는 건물 모델이 맡는다
        for k, e in enumerate([dict(p=route, l=2)] + yard["flow"]["ways"]):
            p = np.asarray(e["p"], float)
            self.ways.append(dict(p=p, c="transfer", l=e["l"], w=e.get("w"), i=len(data["roads"]) + k, ends=[],
                                  length=float(np.hypot(*np.diff(p, axis=0).T).sum())))
        self.surf = []                                              # 그 길들의 노면 (점, 높이, 폭)
        self.other = []                                             # 선적 도로가 건너는 지도 도로의 노면
        self.marks = []                                             # 디지털 보기에서 선으로 그릴 길 (점, 높이, 폭, 차로 수)
        for w in self.ways:                                         # 다리끼리 이어진 끝은 공중에 떠 있다
            w["up"] = [bool(w.get("b")) and len(ends[e]) > 1 and all(ends[e]) for e in w["ends"]] or [False, False]

    def profile(self, w, p, s, width, off):
        """길을 따라가는 노면 높이. 다리는 양 끝 땅을 잇는 선 위로 띄운다. (높이, 땅에서 뜬 높이 또는 None)"""
        nl, _ = K.normals(p)
        zg = np.maximum(self.G.z(*p.T), np.maximum(self.G.z(*(p + nl * width / 2).T), self.G.z(*(p - nl * width / 2).T))) + off
        zg = np.maximum(zg, Z_WATER + 0.3)                          # 물가로 내려가는 길은 수면 위에서 멈춘다
        if not w.get("b"):
            return zg, None
        total = max(s[-1], 1.0)

        def bank(i, j):
            """다리 끝의 높이. 지도의 다리가 물길보다 짧으면 끝이 둑 아래에 있다. 끝 바깥 16 m 까지의 땅 가운데 높은 곳으로."""
            u = (p[i] - p[j]) / max(float(np.hypot(*(p[i] - p[j]))), 1e-9)
            o = float(np.ravel(off)[i]) if np.ndim(off) else float(off)
            return max(float(zg[i]), *(float(self.G.z(*(p[i] + u * t))) + o for t in (8.0, 16.0)))
        e0, e1 = (bank(0, 1), bank(-1, -2)) if len(p) > 1 else (zg[0], zg[-1])
        base = e0 + (e1 - e0) * s / total
        wet = bool((self.L.shore(*p.T) < 0).any())
        layer = max(float(w.get("ly") or 1), 1.0)
        rise = 4.0 + 5.0 * (layer - 1) if wet else 6.5 * layer
        ramp = min(80.0, total / 2)
        fa = 1.0 if w["up"][0] else smooth(s / ramp)
        fb = 1.0 if w["up"][1] else smooth((total - s) / ramp)
        z = np.maximum(base + rise * np.minimum(fa, fb), zg)
        return z, z - zg

    def build(self, a):
        buf = K.Buf()
        def floor(q, width):
            nl, _ = K.normals(q)
            return np.maximum(self.G.z(*q.T), np.maximum(self.G.z(*(q + nl * width / 2).T), self.G.z(*(q - nl * width / 2).T)))
        top = self.top = roadkit.Surface(floor, self.G.z)           # 노면은 모았다가 겹친 곳을 자르고 넣는다
        for b in self.data["buildings"]:                            # 그려지는 건물(build_town 과 같은 조건)은 길을 끊는다
            if b["k"] != "roof" and len(b["p"]) >= 3:
                q = shapely.Polygon(b["p"])
                q = q if q.is_valid else q.buffer(0)
                if q.area >= 12.0:
                    top.blocks.append(q)
        samples, tangent, near = [], [], []                         # 가까운 길의 (x, y, 반폭, 길 번호): 보도와 나무 배치에 쓴다
        drawn, joins, pads = [], defaultdict(list), set()
        self.pads = pads
        own = shapely.union_all([shapely.LineString(w["p"]).buffer(road_spec(w)[1] / 2) for w in self.ways if w["c"] == "transfer"])
        for w in self.ways:
            spec = road_spec(w)
            if spec is None or (w["length"] > 2500.0 and w.get("b")):
                continue
            if w["c"] != "transfer" and shapely.LineString(w["p"]).intersection(own).length > 0.6 * w["length"]:
                continue                                            # 완성차 도로가 그대로 덮는 지도 길은 그리지 않는다
            mat, width, pri, reach = spec
            d = float(site_dist(*w["p"].T).min())
            if d > reach:
                continue
            step = 6.0 if d < 800.0 or w["c"] == "transfer" else 15.0 if d < 2500.0 else 40.0
            tiny = pri * 0.012 + (w["i"] % 7) * 0.0015

            def height(q, sq):
                return self.profile(w, q, sq, width, (0.08 if w["c"] == "transfer" else road_lift(*q.T)) + tiny)
            p, s = K.resample(w["p"], step)
            c = w["p"].mean(axis=0)
            r = float(np.hypot(*(w["p"] - c).T).max())
            pad = np.hypot(*(w["p"][0] - w["p"][-1])) < 1.5 and len(w["p"]) > 3 and r < width * 0.75
            if pad:                                                 # 길 폭보다 작은 회차로: 띠로 돌리면 안쪽이 접힌다. 네모 바닥 하나로 깐다
                size = 2 * r + width
                p, s = np.array([c - (size / 2, 0.0), c + (size / 2, 0.0)]), np.array([0.0, size])
                spec = ("road_0", size, pri, reach)
                pads.add(w["i"])
            z, lift = height(p, s)
            for _ in range(0 if w["c"] == "transfer" or w.get("b") or pad else 6):       # 점 사이에서 땅이 노면 위로 솟거나 노면이 뜨면 점을 더 찍는다
                pm, sm = (p[:-1] + p[1:]) / 2, (s[:-1] + s[1:]) / 2
                if len(pm) < 2:
                    break
                zm = height(pm, sm)[0]
                lin = (z[:-1] + z[1:]) / 2
                bad = ((zm > lin + 0.02) | (zm < lin - 0.30)) & (np.diff(s) > 1.5)
                if not bad.any():
                    break
                k = np.flatnonzero(bad) + 1
                p, s = np.insert(p, k, pm[bad], axis=0), np.insert(s, k, sm[bad])
                z, lift = height(p, s)
            if lift is None and w["c"] != "transfer" and not pad and len(z) > 2:
                z = ease(s, z)
            if w["c"] == "transfer":                                # 도랑은 메운다 (기울기 6% 까지)
                for i in range(1, len(z)):
                    z[i] = max(z[i], z[i - 1] - 0.06 * (s[i] - s[i - 1]))
                for i in range(len(z) - 2, -1, -1):
                    z[i] = max(z[i], z[i + 1] - 0.06 * (s[i + 1] - s[i]))
                self.surf.append((p, z, width))
                self.marks.append((p, z, width, w["l"]))
            elif lift is None and any(bool(in_rect(r, p[:, 0], p[:, 1]).any()) for r in CROSSINGS):
                self.other.append((p, z, width))
            drawn.append((w, spec, d, p, s, z, lift))
            _, tg = K.normals(p)
            for k, e in enumerate(() if pad else w["ends"]):        # 끝에서 길 밖을 보는 방향
                joins[e].append((w["i"], k, -tg[0] if k == 0 else tg[-1]))
        caps, reach_out, mates = {}, {}, []                        # 둘이 이어지는 끝은 꺾인 각의 절반으로 비스듬히 잘라 맞물린다
        widths = {w["i"]: spec[1] for w, spec, *_ in drawn}
        pris = {w["i"]: spec[2] for w, spec, *_ in drawn}
        spans = {w["i"]: s[-1] - s[0] for w, spec, d, p, s, *_ in drawn}
        for ends in joins.values():
            if len(ends) < 2:
                continue
            top_pri = sorted((pris[i] for i, _, _ in ends), reverse=True)[1]       # 가장 큰 두 길이 곧게 이어지면 그 둘을 맞물린다
            pairs = [(float(a[2] @ b[2]), a, b) for n, a in enumerate(ends) for b in ends[n + 1:] if min(pris[a[0]], pris[b[0]]) >= top_pri]
            dot, a, b = min(pairs, key=lambda t: t[0])
            through = ()
            if dot < -0.5 and min(spans[a[0]] / widths[a[0]], spans[b[0]] / widths[b[0]]) > 2.0:     # 짧은 길은 비스듬히 자르면 뒤틀린다
                (ia, ka, ta), (ib, kb, tb) = a, b
                t = (ta - tb) / np.linalg.norm(ta - tb)             # a 에서 b 로 넘어가는 방향
                caps[ia, ka] = np.array([-t[1], t[0]]) * (-1 if ka == 0 else 1)
                caps[ib, kb] = np.array([-t[1], t[0]]) * (1 if kb == 0 else -1)
                through = ((ia, ka), (ib, kb))
                mates.append(through)
            for i, k, _ in ends:                                    # 나머지 끝은 상대 폭의 절반만큼 더 내밀어 모퉁이를 메운다
                if (i, k) not in through:
                    reach_out[i, k] = min(max(widths[j] for j, kj, _ in ends if (j, kj) != (i, k)) / 2, 15.0)
        for n, (w, spec, d, p, s, z, lift) in enumerate(drawn):
            for k in (0, 1):
                e = reach_out.get((w["i"], k))
                if e and len(p) >= 2:
                    a, b = (p[0], p[1]) if k == 0 else (p[-1], p[-2])
                    q = a + (a - b) / max(np.hypot(*(a - b)), 1e-9) * e
                    p = np.vstack([q, p]) if k == 0 else np.vstack([p, q])
                    s = np.r_[s[0] - e, s] if k == 0 else np.r_[s, s[-1] + e]
                    z = np.r_[z[0], z] if k == 0 else np.r_[z, z[-1]]
                    if lift is not None:
                        lift = np.r_[lift[0], lift] if k == 0 else np.r_[lift, lift[-1]]
            drawn[n] = (w, spec, d, p, s, z, lift)
        at = {w["i"]: n for n, (w, *_) in enumerate(drawn)}
        for (ia, ka), (ib, kb) in mates:                            # 맞물린 두 끝은 높이를 가운데로 모으고 20 m 에 걸쳐 푼다
            za, zb = drawn[at[ia]][5], drawn[at[ib]][5]
            mid = (za[0 if ka == 0 else -1] + zb[0 if kb == 0 else -1]) / 2
            for i, k in ((ia, ka), (ib, kb)):
                w, spec, d, p, s, z, lift = drawn[at[i]]
                far = s - s[0] if k == 0 else s[-1] - s
                z = z + (mid - z[0 if k == 0 else -1]) * np.clip(1.0 - far / 20.0, 0.0, 1.0)
                drawn[at[i]] = (w, spec, d, p, s, z, lift)
        touch = self._touch(joins)
        for n, (w, spec, d, p, s, z, lift) in enumerate(drawn):     # 다른 길의 중간에 닿는 끝: 그 길의 (다듬은) 중심선까지 잇는다
            for k, e in enumerate(() if w["i"] in pads else w["ends"]):    # 회차로 바닥은 늘이지 않는다
                if (w["i"], k) in caps:
                    continue
                shared = (w["i"], k) in reach_out or len(joins.get(e, ())) != 1     # 여러 길의 끝이 모인 자리: 굽이를 펴느라 이 점에서 물러난 길만 본다
                best = beside = None
                seated = False
                a, b = (p[0], p[1]) if k == 0 else (p[-1], p[-2])
                u = (a - b) / max(float(np.hypot(*(a - b))), 1e-9)
                ray = shapely.LineString([a, a + u * 25.0])         # 가던 방향으로 곧게 내밀어 만나는 점
                for j, _ in touch.get(e, ()):
                    if j != w["i"] and j in at and j not in pads:
                        line = shapely.LineString(drawn[at[j]][3])
                        seated |= line.distance(shapely.Point(a)) < 1.0     # 이미 어느 길의 중심선에 닿아 있다
                        if shared and line.distance(shapely.Point(e)) < 1.0:
                            continue
                        hit = ray.intersection(line)
                        cs = shapely.get_coordinates(hit)
                        if not len(cs):                             # 곧게 가서는 못 만나면, 거의 앞에 있는 가장 가까운 점
                            far = line.project(shapely.Point(a))
                            c = line.interpolate(far)
                            c = np.array([c.x, c.y])
                            off = float(np.hypot(*(c - a)))
                            if float((c - a) @ u) > 0.3 * off:
                                cs = c[None]
                            elif off > 1.0 and abs(float((np.array(line.interpolate(far + 0.5).coords[0]) - np.array(line.interpolate(max(far - 0.5, 0.0)).coords[0])) @ u)) > 0.8:
                                # 옆에 나란히 붙어 끝난 길: 그 길의 중심선으로 비스듬히 들어간다
                                for sgn in (1.0, -1.0):
                                    c = line.interpolate(far + sgn * max(off * 3.0, 6.0))
                                    c = np.array([c.x, c.y])
                                    if float((c - a) @ u) > 0.8 * float(np.hypot(*(c - a))):
                                        beside = beside or (float(np.hypot(*(c - a))), c)
                                        break
                        for c in cs:
                            gap = float(np.hypot(*(c - a)))
                            if best is None or gap < best[0]:
                                best = (gap, c)
                best = best or (None if seated else beside)         # 비스듬히 들어가는 것은 달리 닿을 길이 없을 때만
                if best and 0.2 < best[0] < 25.0:
                    gap, c = best
                    p = np.vstack([c, p]) if k == 0 else np.vstack([p, c])
                    s = np.r_[s[0] - gap, s] if k == 0 else np.r_[s, s[-1] + gap]
                    z = np.r_[z[0], z] if k == 0 else np.r_[z, z[-1]]
                    if lift is not None:
                        lift = np.r_[lift[0], lift] if k == 0 else np.r_[lift, lift[-1]]
            drawn[n] = (w, spec, d, p, s, z, lift)
        for n, (w, spec, d, p, s, z, lift) in enumerate(drawn):     # 띠 안에서 솟은 땅이 노면을 뚫지 않게 그 네모의 양 끝을 올린다
            if lift is not None or w["c"] == "transfer" or len(p) < 2:
                continue
            nl, _ = K.normals(p)
            m = np.maximum(np.ceil(np.diff(s) / 3.0).astype(int), 1)
            seg = np.repeat(np.arange(len(p) - 1), m + 1)
            t = np.concatenate([np.linspace(0.0, 1.0, k + 1) for k in m])
            c = p[seg] + (p[seg + 1] - p[seg]) * t[:, None]
            nn = nl[seg] + (nl[seg + 1] - nl[seg]) * t[:, None]
            zr = z[seg] + (z[seg + 1] - z[seg]) * t
            need = np.zeros(len(seg))
            for f in (-0.5, -0.25, 0.0, 0.25, 0.5):
                q = c + nn * (spec[1] * f)
                need = np.maximum(need, self.G.z(q[:, 0], q[:, 1]) + 0.04 - zr)
            up = np.zeros(len(p))
            np.maximum.at(up, seg, need)
            np.maximum.at(up, seg + 1, need)
            if up.max() > 0:
                drawn[n] = (w, spec, d, p, s, z + up, lift)
        halves = self._abreast(drawn, touch)
        tips = {w["i"]: set(w["ends"]) for w, *_ in drawn}

        def tee(w):
            """길 w 의 끝이 중간에 붙는 길 가운데, 그 자리에서 둘 중 하나가 15% 넘게 기운 길. 붙는 길의 끝이 지나가는 길을 덮으면
            지나가는 길이 그 기울기에 맞춰 비틀린다. 붙는 쪽이 따르고 잘린다."""
            out = set()
            _, _, _, pw, sw, zw, _ = drawn[at[w["i"]]]
            own = np.abs(np.gradient(zw, sw)) if len(pw) > 2 else np.zeros(len(pw))
            for k, e in enumerate(w["ends"]):
                for j, _ in touch.get(e, ()):
                    if j != w["i"] and j in at and e not in tips[j] and j not in pads:
                        _, _, _, pj, sj, zj, lj = drawn[at[j]]
                        if lj is None and len(pj) > 2 and max(abs(np.gradient(zj, sj)[int(np.argmin(np.hypot(*(pj - e).T)))]), own[:3].max() if k == 0 else own[-3:].max()) > 0.15:
                            out.add(j)
            return out
        for n, half in enumerate(halves):
            w, spec, d, p, s, z, lift = drawn[n]                    # _abreast 가 점을 더 찍었을 수 있다
            mat, width, pri, reach = spec
            keep = ~in_rect(BLD, p[:, 0], p[:, 1], 0.0 if w["c"] == "transfer" else width / 2 + 0.3)
            keep &= in_rect(SL.FAR, p[:, 0], p[:, 1], -(width / 2 + 60.0))    # 자료 밖은 지평선까지 숲으로 덮는다. 가장자리에서는 땅이 꺼져 길이 뜬다
            gone = cliffs(s, z) if lift is None and w["c"] != "transfer" else np.zeros(len(p), bool)
            keep &= ~gone
            for run in runs(keep):
                if s[run][-1] - s[run][0] < 30.0 and ((run.start > 0 and gone[run.start - 1]) or (run.stop < len(p) and gone[run.stop])):
                    continue                                        # 벼랑 사이에 남은 토막
                top.add(p[run], z[run], s[run], width, mat, (1, pri, round(width * 10) * 100000 + w["i"]), way=w["i"],     # 같은 등급이면 넓은 길이 좁은 길(연결로)을 자른다
                        info=dict(c=w["c"], lift=lift is not None, d=d, joins={j for e in w["ends"] for j, _ in touch.get(e, ())},
                                  tee=tee(w) if lift is None else set(), bank=float(road_lift(*p[run].T).max()) + 0.25, ends=(run.start == 0, run.stop == len(p)), nodes=w["ends"],
                                  out=((w["i"], 0) in reach_out, (w["i"], 1) in reach_out)),
                        n0=caps.get((w["i"], 0)) if run.start == 0 else None, n1=caps.get((w["i"], 1)) if run.stop == len(p) else None,
                        half=half[run])
            if d < 1500.0:
                q, _ = K.resample(w["p"], 3.0)
                samples.append(np.c_[q, np.full(len(q), width / 2), np.full(len(q), w["i"])])
                tangent.append(K.normals(q)[1])
                if d < 1200.0 and lift is None and w["i"] not in pads and w["c"] in ("primary", "secondary", "tertiary", "unclassified", "residential"):
                    near.append((w, spec))
        self.samples, self.tangent = np.vstack(samples), np.vstack(tangent)
        self.tree = cKDTree(self.samples[:, :2])
        self.walks = []
        self.grade = {w["i"]: (s, z) for w, spec, d, p, s, z, lift in drawn}     # 길을 따라간 노면 높이. 보도가 이것을 따른다
        for w, spec in near:
            self._sidewalk(w, spec)
        top.emit(buf)
        for st in top.strips:                                       # 다리의 옆면과 밑면. 노면의 높이를 다 맞춘 뒤에 단다
            if st["info"].get("lift"):
                self._deck(buf, st)
                self._piers(buf, st["p"], np.minimum(st["zl"], st["zr"]), st["z"] - self.G.z(*st["p"].T), st["s"] - st["s"][0], st["width"], st["info"]["d"])
        top.save(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "Intermediate", "modeling", "roads.pkl"),
                 dict(touch=touch, drawn=sorted(w["i"] for w, *_ in drawn)))
        for w in self.ways:
            if w["c"] in PATHS and not w.get("b") and float(site_dist(*w["p"].T).min()) < 1200.0:
                p, s = K.resample(w["p"], 5.0)
                ok = ~self.on_road(p[:, 0], p[:, 1], 0.5) & ~in_halls(p[:, 0], p[:, 1], 1.5) & ~top.covered(p, PATHS[w["c"]] / 2 + 0.2)
                z = self.G.z(*p.T) + 0.06
                mat, col = ("g_asphalt", T("7d4f45")) if w["c"] == "cycleway" else ("g_bare", T("8d7c60")) if w["c"] in ("track", "path") \
                    else ("g_hard", T("b3ada0"))
                for run in runs(ok):
                    K.ribbon(buf, p[run], z[run], s[run], PATHS[w["c"]], mat, col)
        return buf

    def _abreast(self, drawn, touch):
        """나란히 달리는 길(상·하행을 따로 그린 도로, 합류하는 연결로)이 겹치는 곳에서 길마다 그쪽 반폭을 줄인다.
        같은 등급이면 사이를 폭에 비례해 나눠 갖고, 등급이 다르면 낮은 쪽이 물러난다. 점마다 (왼쪽, 오른쪽) 반폭.
        끝이 상대 길에 붙는 길(합류하는 연결로)은 등급이 같아도 혼자 물러난다. 둘이 나눠 가지면 붙는 자리에 쐐기꼴 구멍이 난다.
        줄인 구간에는 4 m 마다 점을 더 찍어(drawn 을 고친다) 두 길의 가장자리가 어긋나지 않게 한다."""
        pts, tan, who, wid, pri, high, air = [], [], [], [], [], [], []
        for n, (w, spec, d, p, s, z, lift) in enumerate(drawn):
            q, sq = K.resample(p, 2.0)
            pts.append(q)
            tan.append(K.normals(q)[1])
            who.append(np.full(len(q), n))
            wid.append(np.full(len(q), spec[1]))
            pri.append(np.full(len(q), spec[2] if w["i"] not in self.pads else -1))    # 회차로 바닥은 건드리지 않는다
            high.append(np.interp(sq + s[0], s, z))
            air.append(np.full(len(q), lift is not None))
        pts, tan, who, wid, pri, high = np.vstack(pts), np.vstack(tan), np.concatenate(who), np.concatenate(wid), np.concatenate(pri), np.concatenate(high)
        air = np.concatenate(air)
        tree = cKDTree(pts)
        ids = np.array([w["i"] for w, *_ in drawn])
        link = {w["i"]: {j for e in w["ends"] for j, _ in touch.get(e, ())} for w, *_ in drawn}     # 이 길의 끝이 닿는 길
        out = []
        for n, (w, spec, d, p, s, z, lift) in enumerate(drawn):
            width = spec[1]
            if len(p) < 2 or w["i"] in self.pads:
                out.append(np.full((len(p), 2), width / 2))
                continue
            q, sq = K.resample(p, 4.0)
            sq = sq + s[0]
            zq = np.interp(sq, s, z)
            half = np.full((len(q), 2), width / 2)
            grow = np.zeros((len(q), 2))
            nl, tg = K.normals(q)
            for i, near in enumerate(tree.query_ball_point(q, width / 2 + 15.0)):
                near = np.asarray(near, int)
                near = near[(who[near] != n) & (pri[near] >= 0) & (air[near] == (lift is not None))]    # 다리는 같은 높이의 다리끼리만
                if lift is not None:
                    near = near[np.abs(high[near] - zq[i]) < 2.0]
                if not len(near):
                    continue
                rel = pts[near] - q[i]
                along, side = rel @ tg[i], rel @ nl[i]
                m = (np.abs(tan[near] @ tg[i]) > 0.94) & (np.abs(along) < 1.2) & (np.abs(side) < (width + wid[near]) / 2 + 1.2)   # 1.2 m 안으로 벌어진 길은 넓혀서 붙인다
                other = ids[who[near]]
                mine = np.array([o in link[w["i"]] for o in other], bool)         # 내 끝이 상대에 붙는다
                theirs = np.array([w["i"] in link[o] for o in other], bool)
                lose = mine & ~theirs                               # 끝끼리 만나는 두 길(갈라지는 상·하행)은 나눠 갖는다
                win = theirs & ~mine                                # 지나가는 길은 제게 붙는 길에 등급과 상관없이 폭을 내주지 않는다
                level = np.abs(high[near] - zq[i]) < 2.0
                m &= (np.abs(side) > 0.5) | (pri[near] > spec[2]) | lose    # 더 큰 길과 거의 포개진 길은 그 밑으로 들어간다
                for j, sd, lo, wn, lv in zip(near[m], side[m], lose[m], win[m], level[m]):
                    if wn or abs(sd) < 0.125 * (width + wid[j]):    # 거의 포개진 두 길은 나란한 길이 아니다. 폭을 번갈아 내주면 띠가 꼬인다. 순서 높은 길이 자르게 둔다
                        continue
                    if pri[j] > spec[2] or lo:
                        room = abs(sd) - wid[j] / 2
                        if room < 0:                                # 내 중심선이 상대 길 안에 있다
                            continue
                    elif pri[j] == spec[2]:
                        room = abs(sd) * width / (width + wid[j])
                    else:
                        continue
                    k = 0 if sd > 0 else 1
                    want = max(room, 0.0) + 0.5                     # 조금 겹치게 두면 순서 높은 길이 잘라서 틈 없이 맞닿는다
                    if want < width / 2:
                        half[i, k] = min(half[i, k], want)
                    elif lv:                                        # 높이가 다른 상·하행 사이(옹벽)는 붙이지 않는다
                        grow[i, k] = max(grow[i, k], want - 0.35)   # 넓혀 붙이는 쪽은 조금만 겹친다
            half = np.where((half > width / 2 - 1e-6) & (grow > 0), np.minimum(grow, width / 2 + 1.1), half)
            cut = (half.min(axis=1) < width / 2 - 1e-6) | (half.max(axis=1) > width / 2 + 1e-6)
            if not cut.any():
                out.append(np.full((len(p), 2), width / 2))
                continue
            cut = cut | np.r_[cut[1:], False] | np.r_[False, cut[:-1]]
            add = [x for x in sq[cut] if np.abs(s - x).min() > 0.5]
            sn = np.sort(np.r_[s, add])
            drawn[n] = (w, spec, d, np.c_[np.interp(sn, s, p[:, 0]), np.interp(sn, s, p[:, 1])], sn, np.interp(sn, s, z), lift if lift is None else np.interp(sn, s, lift))
            out.append(np.c_[np.interp(sn, sq, half[:, 0]), np.interp(sn, sq, half[:, 1])])
        return out

    def _touch(self, joins):
        """그린 길의 끝마다, 지도에서 그 점을 지나는 길 (번호, 종류). 끝을 상대 길까지 잇고, 나란한 길의 폭을 나누고, 검사에서 끊긴 곳을 가릴 때 쓴다."""
        at = defaultdict(list)
        for i, r in enumerate(self.data["roads"]):
            if not r.get("t"):
                for q in r["p"]:
                    at[round(q[0], 1), round(q[1], 1)].append((i, r["c"]))
        return {e: at.get(e, []) for e in joins}

    def outline(self):
        """완성차 도로의 가장자리와 중앙선. 디지털 보기는 이 길을 면 없이 선으로만 그린다."""
        out = []
        for p, z, width, lanes in self.marks:
            d = np.gradient(p, axis=0)
            n = np.c_[-d[:, 1], d[:, 0]] / np.maximum(np.hypot(d[:, 0], d[:, 1]), 1e-9)[:, None]
            for off, dash in [(-width / 2, 0), (width / 2, 0)] + ([(0.0, 1)] if lanes >= 2 else []):
                q = p + n * off
                out.append(dict(dash=dash, p=[[round(float(x), 2), round(float(y), 2), round(float(h), 3)] for (x, y), h in zip(q, z)]))
        return out

    def surface(self, x, y, surf=None):
        """완성차 도로(또는 넘겨준 길들)의 노면 높이. 그 도로 위가 아니면 nan."""
        out = np.full(len(x), np.nan)
        for p, z, width in (self.surf if surf is None else surf):
            a, d = p[:-1], np.diff(p, axis=0)
            ln = np.maximum((d * d).sum(axis=1), 1e-9)
            for i in range(len(x)):
                q = np.array([x[i], y[i]])
                t = np.clip(((q - a) * d).sum(axis=1) / ln, 0.0, 1.0)
                dist = np.hypot(*(a + d * t[:, None] - q).T)
                k = int(np.argmin(dist))
                if dist[k] < width / 2:
                    h = z[k] + (z[k + 1] - z[k]) * t[k]
                    out[i] = h if surf is None or np.isnan(out[i]) else max(out[i], h)
        return out

    def on_road(self, x, y, pad=0.0, skip=None):
        """가까운 길의 노면 위인가."""
        x, y = np.atleast_1d(x), np.atleast_1d(y)
        out = np.zeros(len(x), bool)
        for i, near in enumerate(self.tree.query_ball_point(np.c_[x, y], 16.0)):
            if near:
                s = self.samples[near]
                m = np.hypot(s[:, 0] - x[i], s[:, 1] - y[i]) < s[:, 2] + pad
                if skip is not None:
                    m &= s[:, 3] != skip
                out[i] = bool(m.any())
        return out

    def _sidewalk(self, w, spec):
        """보도. 찻길 쪽 가장자리가 연석이다. 다른 길과 겹치는 곳은 roadkit 이 잘라 낸다."""
        width = spec[1]
        p, s = K.resample(w["p"], 4.0)
        nl, _ = K.normals(p)
        z0 = np.interp(s, *self.grade[w["i"]]) + 0.13               # 찻길보다 0.13 m 높다. 찻길이 꺼진 땅을 메우며 올라간 곳에서도 같다
        for side in ((-1,) if w.get("o") else (1, -1)):             # 일방통행은 진행 방향 오른쪽에만
            c = p + nl * side * (width / 2 + 0.05 + roadkit.WALK_WIDTH / 2)
            out = c + nl * side * roadkit.WALK_WIDTH / 2              # 비탈에서는 바깥쪽 땅이 더 높을 수 있다
            inn = c - nl * side * roadkit.WALK_WIDTH / 2
            z = np.maximum(z0, np.maximum(self.G.z(*c.T), np.maximum(self.G.z(*out.T), self.G.z(*inn.T))) + 0.05)
            for e in (c, out, inn):                                 # 점 사이에서 솟은 땅도 넘는다
                m = self.G.z(*((e[:-1] + e[1:]) / 2).T) + 0.05 - (z[:-1] + z[1:]) / 2
                up = np.zeros(len(z))
                up[:-1] = np.maximum(m, 0)
                up[1:] = np.maximum(up[1:], np.maximum(m, 0))
                z = z + up
            land = ~in_halls(c[:, 0], c[:, 1], 1.5) & (self.L.shore(c[:, 0], c[:, 1]) > 3.0)
            land &= z - z0 < 0.5                                    # 비탈을 깎고 지나는 자리: 옆의 땅이 찻길보다 높아 보도가 턱 위로 올라간다. 두지 않는다
            for run in runs(land):
                run = np.arange(len(c))[run]
                run = run[unfold(c[run], p[run], roadkit.WALK_WIDTH)]
                if len(run) < 2:
                    continue
                self.top.add(c[run], z[run], s[run], roadkit.WALK_WIDTH, "walk_r" if side > 0 else "walk_l", (0, spec[2], w["i"] * 2 + (side > 0)),
                             way=w["i"], kind="walk", skirt=0.35)
            for run in runs(land & ~self.on_road(c[:, 0], c[:, 1], 1.4, skip=w["i"])):      # 가로수와 가로등을 둘 자리
                self.walks.append((c[run], nl[run] * side, w["c"]))

    @staticmethod
    def _deck(buf, st, depth=1.2):
        """다리 상판의 옆면과 밑면. 띠의 실제 가장자리(끝을 비스듬히 자르거나 폭을 나눈 곳 포함)와 맞춘 높이에서 내린다."""
        l, r = np.c_[st["left"], st["zl"]], np.c_[st["right"], st["zr"]]
        lo, ro = l - (0.0, 0.0, depth), r - (0.0, 0.0, depth)
        buf.quads(np.stack([lo[1:], lo[:-1], l[:-1], l[1:]], axis=1), "g_hard", col=(0.35, 0.35, 0.34))
        buf.quads(np.stack([ro[:-1], ro[1:], r[1:], r[:-1]], axis=1), "g_hard", col=(0.35, 0.35, 0.34))
        buf.quads(np.stack([lo[:-1], lo[1:], ro[1:], ro[:-1]], axis=1), "g_hard", col=(0.28, 0.28, 0.27))

    def _piers(self, buf, p, z, lift, s, width, d):
        """교각과 상판 충돌체."""
        every = 32.0
        for k in range(1, int(s[-1] / every) + 1):
            i = int(np.searchsorted(s, k * every - every / 2))
            if i >= len(p) or lift[i] < 3.0:
                continue
            x, y = p[i]
            if self.top.covers(x, y, 1.0):                          # 아래로 지나는 길 위에는 교각을 세우지 않는다
                continue
            g = float(self.G.z(x, y))
            buf.box(x - 0.9, y - 0.9, min(g, Z_WATER) - 1.0, x + 0.9, y + 0.9, z[i] - 1.2, "g_hard", T("8b8a85"), hull=d < 3000.0)
        if d >= 3000.0:
            return
        nl, _ = K.normals(p)
        i = 0
        while i < len(p) - 1:
            j = max(min(int(np.searchsorted(s, s[i] + 30.0)), len(p) - 1), i + 1)
            if max(lift[i], lift[j]) > 0.5:
                c = [p[i] + nl[i] * width / 2, p[i] - nl[i] * width / 2, p[j] + nl[j] * width / 2, p[j] - nl[j] * width / 2]
                zz = [z[i], z[i], z[j], z[j]]
                buf.hulls.append(np.array([(x, y, q) for (x, y), q in zip(c, zz)] + [(x, y, q - 1.2) for (x, y), q in zip(c, zz)]))
            i = j


def build_rails(G, R, data, buf):
    for r in data["rails"]:
        p0 = np.asarray(r["p"], float)
        if r.get("t") or len(p0) < 2:
            continue
        d = float(site_dist(*p0.T).min())
        for piece in R.top.outside(p0, 2.1):                        # 땅의 길을 건너는 자리에서는 자갈과 레일을 끊는다 (노면이 덮는다)
            p, s = K.resample(piece, 8.0 if d < 1500.0 else 30.0)
            if len(p) < 2:
                continue
            z = G.z(*p.T) + (0.12 if d < 1500.0 else 0.6)
            if r.get("b"):
                z = np.maximum(z, z[0] + (z[-1] - z[0]) * s / max(s[-1], 1.0) + 0.5)
            K.ribbon(buf, p, z, s, 3.6, "g_rock", T("6f6860"), skirt=1.0 if r.get("b") else 0.0)
            if d < 1500.0:
                for off in (-0.7175, 0.7175):
                    K.ribbon(buf, p, z + 0.17, s, 0.09, "t_metal", T("5a514a"), offset=off)


def build_big_bridge(G, ways, buf):
    """울산대교. 주탑 사이 1,150 m 의 현수교이고 주탑은 203 m 다. 지도에는 두 방향의 차로가 따로 그려져 있다."""
    L = G.L

    def even(p, n):
        p = np.asarray(p, float)
        s = np.concatenate([[0.0], np.cumsum(np.hypot(*np.diff(p, axis=0).T))])
        t = np.linspace(0, s[-1], n)
        return np.c_[np.interp(t, s, p[:, 0]), np.interp(t, s, p[:, 1])]
    n = 241
    c = (even(ways[0]["p"], n) + even(ways[1]["p"][::-1], n)) / 2
    s = np.concatenate([[0.0], np.cumsum(np.hypot(*np.diff(c, axis=0).T))])
    wet = L.shore(*c.T) < 0
    if not wet.any():
        return
    mid = (s[wet][0] + s[wet][-1]) / 2
    ta, tb = mid - 575.0, mid + 575.0
    g = G.z(*c.T)
    deck = Z_WATER + 64.0
    f = np.minimum(smooth(s / max(ta - 60.0, 1.0)), smooth((s[-1] - s) / max(s[-1] - tb - 60.0, 1.0)))
    base = g[0] + (g[-1] - g[0]) * s / s[-1] + 0.3
    z = np.maximum(base + (deck - base) * f, g + 0.3)
    nl, tg = K.normals(c)
    K.ribbon(buf, c, z - 0.05, s, 25.0, "g_hard", T("8b8a85"), skirt=3.0)
    grey, cable = T("b9bcbd"), T("d8d9d6")
    for side in (1, -1):
        K.ribbon(buf, c, z + 0.02, s, 7.6, "road_o2", offset=side * 5.6)
        rail = c + nl * side * 12.3
        q = np.zeros((len(c) - 1, 4, 3))
        q[:, 0, :2], q[:, 1, :2], q[:, 2, :2], q[:, 3, :2] = rail[:-1], rail[1:], rail[1:], rail[:-1]
        q[:, 0, 2], q[:, 1, 2], q[:, 2, 2], q[:, 3, 2] = z[:-1], z[1:], z[1:] + 1.2, z[:-1] + 1.2
        buf.quads(q, "t_matte", T("9aa0a4"))
        buf.quads(q[:, ::-1], "t_matte", T("9aa0a4"))
    top = Z_WATER + 203.0

    def at(sv):
        i = int(np.clip(np.searchsorted(s, sv), 1, len(s) - 1))
        u = (sv - s[i - 1]) / max(s[i] - s[i - 1], 1e-6)
        return c[i - 1] + (c[i] - c[i - 1]) * u, nl[i], tg[i], z[i - 1] + (z[i] - z[i - 1]) * u

    for ts, back in ((ta, -1), (tb, 1)):
        o, nrm, tan, zd = at(ts)
        yaw = math.degrees(math.atan2(tan[1], tan[0]))
        for side in (1, -1):                                        # 주탑 다리 둘
            leg = o + nrm * side * 14.5
            for z0, z1, sx, sy in ((Z_WATER - 6.0, zd + 8.0, 7.0, 6.0), (zd + 8.0, top - 60.0, 6.0, 5.0), (top - 60.0, top, 5.0, 4.5)):
                obox(buf, leg[0], leg[1], yaw, sx, sy, z0, z1, "g_hard", grey, hull=True)
        for zc, h in ((zd - 7.0, 6.0), (zd + (top - zd) * 0.55, 5.0), (top - 5.0, 5.0)):
            obox(buf, o[0], o[1], yaw, 4.5, 29.0, zc, zc + h, "g_hard", grey, hull=True)
        anchor, _, _, za = at(ts + back * 330.0)                    # 뒷줄은 앵커리지로 곧게 내려간다
        obox(buf, anchor[0], anchor[1], yaw, 40.0, 30.0, float(G.z(*anchor)) - 2.0, za + 2.0, "g_hard", grey, hull=True)
        for side in (1, -1):
            strut(buf, (*(o + nrm * side * 13.0), top), (*(anchor + nrm * side * 13.0), za + 1.5), 0.45, "t_matte", cable)
    low = at(mid)[3] + 5.0
    for side in (1, -1):                                            # 주 케이블과 행어
        pts = []
        for sv in np.linspace(ta, tb, 59):
            o, nrm, _, zd = at(sv)
            sag = ((sv - mid) / 575.0) ** 2
            pts.append((*(o + nrm * side * 13.0), low * (1 - sag) + top * sag, zd))
        for q0, q1 in zip(pts[:-1], pts[1:]):
            strut(buf, q0[:3], q1[:3], 0.45, "t_matte", cable)
        for q in pts[1:-1]:
            strut(buf, (q[0], q[1], q[3] + 0.5), q[:3], 0.12, "t_matte", cable)
    i = 0
    while i < len(c) - 1:                                           # 상판 충돌체와 접속교 교각
        j = min(i + 4, len(c) - 1)
        cr = [c[i] + nl[i] * 12.5, c[i] - nl[i] * 12.5, c[j] + nl[j] * 12.5, c[j] - nl[j] * 12.5]
        zz = [z[i], z[i], z[j], z[j]]
        if max(z[i] - g[i], z[j] - g[j]) > 1.0:
            buf.hulls.append(np.array([(x, y, q) for (x, y), q in zip(cr, zz)] + [(x, y, q - 3.0) for (x, y), q in zip(cr, zz)]))
        if z[i] - g[i] > 5.0 and not (ta - 20.0 < s[i] < tb + 20.0):
            yaw = math.degrees(math.atan2(tg[i][1], tg[i][0]))
            obox(buf, c[i][0], c[i][1], yaw, 3.0, 14.0, min(g[i], Z_WATER) - 2.0, z[i] - 3.0, "g_hard", grey, hull=True)
        i = j


# ---------------------------------------------------------------- 건물
WALL_FACTORY = [("e9e9e6", 3), ("dfe3e6", 3), ("d6dbe0", 2), ("c9d3dc", 2), ("ece6d6", 2), ("bfc7cc", 1), ("d8d2c2", 1)]
ROOF_FACTORY = [("93bbd6", 45), ("7fabcd", 22), ("c9d5dd", 10), ("6f9fc6", 9), ("5fa898", 7), ("9aa0a6", 6), ("b65a48", 1)]
WALL_FLATS = [("efece4", 3), ("e6e2d8", 3), ("dcdad4", 2), ("e9e4d2", 2), ("d9dde0", 2), ("d7cfc0", 1)]
WALL_TOWN = [("d9d2c4", 3), ("c9c3b6", 3), ("e4e0d6", 3), ("b9b2a6", 2), ("cfc7bb", 2), ("a9a39a", 1), ("d8cdbf", 2), ("c2b8a8", 2),
             ("a8705c", 2), ("8f5f4e", 1)]
ROOF_TOWN = [("5d8a5b", 40), ("8f8f8a", 30), ("b9b8b2", 15), ("6c8fb5", 8), ("a35f4a", 7)]
TALL = dict(school=14.0, university=16.0, college=16.0, kindergarten=8.0, hospital=28.0, hotel=36.0, church=14.0, cathedral=18.0,
            public=13.0, train_station=12.0, transportation=10.0, retail=9.0)


def building_style(b, area, yard, rng):
    """(높이, 벽 재질, 벽 색, 지붕 재질, 지붕 색). 지도에 높이나 층수가 있으면 그대로 쓴다."""
    k = b["k"]
    factory = k in ("industrial", "warehouse", "hangar", "service") or (k == "yes" and (yard and area > 250.0 or area > 2500.0))
    if k == "greenhouse":
        return 3.5, "t_gloss", T("dfe6e3"), "t_gloss", T("e6ecea")
    if k == "roof":
        return 5.0, "t_metal", T("9aa0a6"), "b_roof", T("c2c6cf")
    if b.get("h"):
        h = float(b["h"])
    elif b.get("lv"):
        h = float(b["lv"]) * (2.9 if k == "apartments" else 3.3) + 1.0
    elif k == "apartments":
        h = (rng.integers(12, 26) if area > 250.0 else rng.integers(4, 7)) * 2.9 + 1.0
    elif factory:
        h = (6.0 if area < 300.0 else 9.0 if area < 2000.0 else 12.0 if area < 10000.0 else 15.0) * rng.uniform(0.9, 1.2)
    elif k in TALL:
        h = TALL[k] * rng.uniform(0.9, 1.15)
    elif k in ("house", "detached", "terrace"):
        h = rng.uniform(5.5, 7.5)
    elif k == "commercial":
        h = rng.uniform(9.0, 20.0)
    else:
        h = rng.uniform(4.0, 7.0) if area < 80.0 else rng.uniform(6.0, 13.0) if area < 300.0 else rng.uniform(8.0, 16.0)
    if factory:
        big = area > 600.0
        return h, "b_panel", T(pick(rng, WALL_FACTORY)), "b_roof" if big else "b_flat", T(pick(rng, ROOF_FACTORY) if big else "9a9a96")
    if k == "apartments":
        return h, "b_wall", T(pick(rng, WALL_FLATS)), "b_flat", T("9a9a96")
    if k == "commercial" and area > 400.0 and rng.random() < 0.35:
        return h, "b_glass", T("9fb2bd"), "b_flat", T("8f8f8a")
    return h, "b_wall", T(pick(rng, WALL_TOWN)), "b_flat", T(pick(rng, ROOF_TOWN))


def _lane_points():
    """완성차와 셔틀이 달리는 길의 점 (layout.json 의 yard.flow)."""
    flow = _yard_layout()["flow"]
    out = []

    def walk(v):
        if isinstance(v, dict):
            for q in v.values():
                walk(q)
        elif isinstance(v, list) and v and isinstance(v[0], list):
            if len(v) > 1 and all(len(q) in (2, 3) and not isinstance(q[0], list) for q in v):
                out.append(K.resample(np.asarray(v, float)[:, :2], 2.0)[0])
            else:
                for q in v:
                    walk(q)
    walk([s.get("drive") for s in flow["sources"]])
    walk(flow["shuttle"]["path"])
    walk([w["p"] for w in flow["ways"]])
    return np.vstack(out)


def _building_hull(p, z0, z1, lanes):
    """건물의 충돌체. 보통은 둘러싼 사각형이고, 차가 달리는 길이 그 사각형 안을 지나면 윤곽의 볼록 껍질로 좁힌다."""
    cen, u, hu, hw = K.obb(p)
    near = lanes.query_ball_point(cen, math.hypot(hu, hw) + 5.0)
    if near:
        r = lanes.data[near] - cen
        if ((np.abs(r @ u) < hu + 3.2) & (np.abs(r @ np.array([-u[1], u[0]])) < hw + 3.2)).any():
            ring = p[ConvexHull(p).vertices]
            return np.array([(x, y, z) for x, y in ring for z in (z0, z1)])
    return K.obb_hull(p, z0, z1)


PLANT_AREA = (-400.0, -400.0, 3200.0, 1300.0)       # 공장 지대. 맨홀과 가로수를 자세히 놓는 범위
BUILDING_AREA = (-400.0, -1800.0, 5500.0, 1300.0)   # 이 안의 공장 건물은 siteplant 가 벽과 지붕을 세운다. 야적장과 부두에서 보이는 데까지


def build_town(a, G, data, R):
    """건물. siteplant 로 넘길 공장 건물의 (건물, 윤곽, 바닥, 밑, 높이) 를 돌려준다."""
    L = G.L
    plants = []
    tiles = defaultdict(K.Buf)                                      # 3 km 칸마다 메시 하나
    lanes = cKDTree(_lane_points())

    def at(x, y):
        return tiles[(int(x // 3000.0), int(y // 3000.0))]
    rng = np.random.default_rng(5)
    for b in data["buildings"]:
        if b["id"] in HALL_IDS:
            continue
        p = ring_of(b["p"])
        area = K.area(p) if len(p) >= 3 else 0.0
        if area < 12.0:
            continue
        c = p.mean(axis=0)
        if float(L.shore(c[0], c[1])) < 0 and b["k"] != "roof":
            continue
        d = float(site_dist(c[0], c[1]))
        buf = at(c[0], c[1])
        zs = G.z(p[:, 0], p[:, 1])
        z0, zb = float(zs.max()), float(zs.min()) - 0.6
        h, wall, wc, roof, rc = building_style(b, area, int(L.kind(c[0], c[1])) == SL.YARD, rng)
        deck = R.top.deck(shapely.Polygon(p).buffer(0)) if b["k"] != "roof" else None
        if deck is not None and z0 + h > deck - 1.6:                # 고가 상판이 뚫고 지나가는 건물은 그리지 않는다 (지도의 건물과 고가가 겹친 자리)
            continue
        if b["id"] in siteplant.FACTORY or (wall == "b_panel" and area > 200.0 and in_rect(BUILDING_AREA, *c)):
            plants.append((b, p, z0, zb, h))
            continue
        cen, u, hu, hw = K.obb(p)
        across = np.array([-u[1], u[0]])

        def roof_uv(q, u=u, across=across):
            return np.c_[q @ u, q @ across]                         # 지붕 골은 긴 변을 따라 되풀이된다
        if b["k"] == "roof":                                        # 기둥 위의 지붕만 있는 구조물
            buf.prism(p, z0 + h - 0.4, z0 + h, wall, roof, wc, rc, floor=True, roof_uv=roof_uv)
            buf.hulls.append(_building_hull(p, z0 + h - 0.4, z0 + h, lanes))
            continue
        buf.prism(p, zb, z0 + h, wall, roof, wc, rc, base=z0, roof_uv=roof_uv)
        buf.hulls.append(_building_hull(p, zb, z0 + h, lanes))
        if b["k"] == "apartments" and h > 25.0 and d < 4000.0:      # 옥탑 (승강기 기계실)
            obox(buf, cen[0], cen[1], math.degrees(math.atan2(u[1], u[0])), min(hu, 6.0), min(hw * 1.2, 5.0), z0 + h, z0 + h + 3.2,
                 "t_matte", wc)
    build_infill(G, data, at, R)
    for t in data["tanks"]:                                         # 저장 탱크
        x, y, r = t[0], t[1], max(t[2], 1.5)
        h = t[3] if len(t) > 3 and t[3] else (8.0 if r < 4.0 else 12.0 if r < 10.0 else 16.0 if r < 25.0 else 20.0)
        d = float(site_dist(x, y))
        buf = at(x, y)
        seg = 24 if r > 15.0 else 16 if d < 4000.0 else 10
        ang = np.arange(seg) * 2 * math.pi / seg
        ring = np.c_[x + r * np.cos(ang), y + r * np.sin(ang)]
        z0 = float(G.z(x, y))
        col = np.asarray(T(pick(rng, [("e8e8e4", 6), ("c5c9cb", 2), ("b9cdbf", 1), ("cfd6de", 1)])))
        buf.prism(ring, z0 - 0.5, z0 + h, "t_gloss", None, col, base=z0)
        top = np.vstack([np.c_[ring, np.full(seg, z0 + h)], [(x, y, z0 + h + r * 0.12)]])
        tri = np.c_[np.arange(seg), (np.arange(seg) + 1) % seg, np.full(seg, seg)]
        nrm = np.vstack([np.c_[np.cos(ang) * 0.12, np.sin(ang) * 0.12, np.ones(seg)], [(0, 0, 1)]])
        buf.add(top, nrm / np.linalg.norm(nrm, axis=1, keepdims=True), None, tri, "t_gloss", col * 0.92)
        sub = ang[::max(seg // 8, 1)]
        buf.hulls.append(np.array([(x + r * math.cos(q), y + r * math.sin(q), zz) for q in sub for zz in (z0 - 0.5, z0 + h)]))
    for pr in data["piers"]:                                        # 부두
        p = ring_of(pr["p"])
        if pr.get("closed") and len(p) > 3:
            at(*p[0]).prism(p, Z_WATER - 4.0, Z_WATER + 2.6, "g_hard", "g_hard", T("8b8a85"), T("9a9994"))
    for (i, j), buf in sorted(tiles.items()):
        buf.into(a.part(f"town_{i + 4}{j + 4}"))
    return plants


def build_infill(G, data, at, R):
    """지도에 건물이 그려지지 않은 주택가를 채운다. 골목을 따라 저층 주택을 놓는다. 집 하나하나의 자리와 크기는 추정이다."""
    L = G.L
    g = L.far
    rng = np.random.default_rng(31)
    img, lanes, roads = g.image(), g.image(), g.image()
    dr, dl, dw = ImageDraw.Draw(img), ImageDraw.Draw(lanes), ImageDraw.Draw(roads)
    for b in data["buildings"]:
        dr.polygon(g.px(b["p"]), fill=1, outline=1)
    pts, tan = [], []
    for r in data["roads"]:
        if r.get("t") or road_spec(r) is None:
            continue
        dw.line(g.px(r["p"]), fill=1, width=2)
        if r["c"] in ("residential", "living_street"):
            dl.line(g.px(r["p"]), fill=1, width=1)
            q, _ = K.resample(r["p"], 10.0)
            if len(q) > 1:
                pts.append(q)
                tan.append(K.normals(q)[1])
    built = ndimage.binary_dilation(np.asarray(img) > 0, iterations=2)
    alley = ndimage.distance_transform_edt(np.asarray(lanes) == 0) * g.step < 28.0
    zone = ((L.cls_far == SL.TOWN) | ((L.cls_far == SL.URBAN) & alley)) & ~built & (np.asarray(roads) == 0) & (L.sd_far > 15.0)
    tree, tan = cKDTree(np.vstack(pts)), np.vstack(tan)
    gx, gy = np.meshgrid(np.arange(g.x0, g.x1, 19.0), np.arange(g.y0, g.y1, 17.0))
    gx = gx + rng.uniform(-2.0, 2.0, gx.shape)
    gy = gy + rng.uniform(-2.0, 2.0, gy.shape)
    ok = g.pick(zone, gx, gy)
    x, y = gx[ok], gy[ok]
    d = site_dist(x, y)
    keep = (d > 80.0) & (rng.random(len(x)) < 0.9)
    x, y, d = x[keep], y[keep], d[keep]
    _, idx = tree.query(np.c_[x, y])
    yaw = np.degrees(np.arctan2(tan[idx, 1], tan[idx, 0]))
    z = G.z(x, y)
    skipped = 0
    for i in range(len(x)):
        floors = pick(rng, [(2, 4), (3, 4), (4, 3), (5, 1)])
        w, h, wall, roof = rng.uniform(8.0, 12.0), rng.uniform(7.0, 10.0), T(pick(rng, WALL_TOWN)), T(pick(rng, ROOF_TOWN))
        a = math.radians(yaw[i])
        u, v = np.array([math.cos(a), math.sin(a)]) * (w / 2 + 0.3), np.array([-math.sin(a), math.cos(a)]) * (h / 2 + 0.3)
        o = np.array([x[i], y[i]])
        box = shapely.Polygon([o - u - v, o + u - v, o + u + v, o - u + v])
        if R.top.touches(box) or R.top.deck(box) is not None:       # 그린 노면에 걸치는 집은 놓지 않는다
            skipped += 1
            continue
        obox(at(x[i], y[i]), x[i], y[i], yaw[i], w, h, z[i] - 0.8,
             z[i] + floors * 3.1 + 0.8, "b_wall", wall, hull=True, roof="b_flat", roof_col=roof, base=z[i])
    print("    주택가 채움", len(x), "가운데 노면에 걸쳐 뺀 집", skipped)
    return len(x)


# ---------------------------------------------------------------- EV 공장
PANEL, PANEL_LOW, ROOF = "e4e6e3", "c6cacc", "e2e4e6"           # 지붕 색은 a_building 의 지붕과 같다


def _doors():
    """완성차 출구의 자리 (x, y, 비워 둘 반지름)."""
    return [(src["wall"][0][0], src["wall"][0][1], 14.0) for src in _yard_layout()["flow"]["sources"] if src.get("wall")]


def _drop(mesh, q):
    """점 (n, 2) 바로 아래 메시 면의 높이 (겹치면 위쪽). 면이 없거나 비탈이면 nan."""
    v = mesh.v[mesh.tri]
    lo, hi = v[:, :, :2].min(axis=1), v[:, :, :2].max(axis=1)
    keep = np.flatnonzero((hi > q.min(axis=0)).all(axis=1) & (lo < q.max(axis=0)).all(axis=1) & (np.ptp(v[:, :, 2], axis=1) < 0.6))
    v = v[keep]
    tree = shapely.STRtree(shapely.polygons(np.concatenate([v[:, :, :2], v[:, :1, :2]], axis=1)))
    i, k = tree.query(shapely.points(q), predicate="intersects")
    n = np.cross(v[k, 1] - v[k, 0], v[k, 2] - v[k, 0])
    ok = np.abs(n[:, 2]) > 1e-6
    i, k, n = i[ok], k[ok], n[ok]
    z = v[k, 0, 2] - ((q[i] - v[k, 0, :2]) * n[:, :2]).sum(axis=1) / n[:, 2]
    out = np.full(len(q), -np.inf)
    np.maximum.at(out, i, z)
    return np.where(np.isfinite(out), out, np.nan)


def build_plants(a, G, R, data, plants, roads=None):
    """EV 공장과 1~5공장, 둘레의 공장 건물, 구내 바닥판과 시설."""
    lanes = _lane_points()
    space = siteplant.Space(G, R, data, HALL_RECTS, lanes, yard_area, road_spec)
    with open(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "Content", "Data", "layout.json"), encoding="utf-8") as f:
        bld = json.load(f)["building"]
    buf = K.Buf()
    siteplant.ev(buf, dict(A=HALL_A, B=HALL_B, C=HALL_C, RA=RECTS_A, RB=RECTS_B, RC=RECTS_C, roof=ROOF_Z, parapet=PARAPET, plainA=(8, 9)),
                 np.random.default_rng(3), bld["skylights"], bld["openings"])
    # 의장 건물과 1동 나머지 사이의 통로를 덮는 지붕. 밖에서는 1동 전체가 한 지붕으로 보인다.
    white, panel = T(siteplant.EV_ROOF), T(siteplant.EV_WALL)
    for x0, y0, x1, y1 in ((180.5, 0.0, 195.0, 123.0), (0.0, 108.5, 180.5, 123.0)):
        buf.prism([(x0, y0), (x1, y0), (x1, y1), (x0, y1)], ROOF_Z - 0.15, ROOF_Z, "t_matte", "b_flat", panel, white, floor=True)
        buf.hulls.append(corners(x0, y0, x1, y1, ROOF_Z - 0.15, ROOF_Z))
    top = ROOF_Z + PARAPET
    for x0, y0, x1, y1, z0 in ((180.5, 0.0, 195.0, 0.4, 9.0), (0.0, 108.5, 0.4, 123.0, 9.0),     # 통로 입구의 윗벽
                               (-0.3, -0.3, 180.5, 0.1, ROOF_Z + 0.02), (-0.3, 0.1, 0.1, 108.5, ROOF_Z + 0.02)):  # 의장 건물 위 난간벽
        buf.box(x0, y0, z0, x1, y1, top, "b_iso", panel, hull=True)
    for y in np.arange(6.0, 120.0, 12.0):                           # 통로 조명
        buf.box(187.2, y - 0.6, ROOF_Z - 0.22, 188.0, y + 0.6, ROOF_Z - 0.15, "lamp_white")
    for x in np.arange(6.0, 178.0, 12.0):
        buf.box(x - 0.6, 115.4, ROOF_Z - 0.22, x + 0.6, 116.2, ROOF_Z - 0.15, "lamp_white")
    for rects in LINKS:                                             # 동과 동을 잇는 공중 통로
        for x0, y0, x1, y1 in rects:
            buf.prism([(x0, y0), (x1, y0), (x1, y1), (x0, y1)], 7.5, 12.5, "b_iso", "b_flat", panel, white, base=0.0, floor=True)
            buf.hulls.append(corners(x0, y0, x1, y1, 7.5, 12.5))
            for cx, cy in ((x0 + 1.2, y0 + 1.2), (x1 - 1.2, y0 + 1.2), (x1 - 1.2, y1 - 1.2), (x0 + 1.2, y1 - 1.2)):
                buf.box(cx - 0.4, cy - 0.4, Z_LAND - 0.3, cx + 0.4, cy + 0.4, 7.5, "t_metal", T("9aa0a6"), hull=True)
    buf.into(a.part("plant"))

    keep, tree = _doors(), cKDTree(lanes)

    def busy(x, y):
        return R.on_road(x, y, 0.4) | yard_area(x, y, 0.5)

    rng = np.random.default_rng(17)
    near = defaultdict(K.Buf)                                       # 800 m 칸마다 메시 하나. 화면 밖의 칸은 그리지 않는다
    for b, p, z0, zb, h in plants:
        st = siteplant.FACTORY.get(b["id"])
        if st:
            buf = K.Buf()
            siteplant.building(buf, p, z0, zb, h, st, np.random.default_rng(b["id"] % 9973), keep, st["zones"], G.z, busy)
            buf.hulls.append(_building_hull(p, zb, z0 + h, tree))
            buf.into(a.part(st["id"].lower()))
            continue
        st = siteplant.OTHERS[b["id"] % len(siteplant.OTHERS)]
        if h < 9.0:
            st = dict(st, bands=[(3.4, 4.6)], low_h=1.2, door_h=4.0)
        st = dict(st, plain_glass=True, pier=2, pipe=4)
        buf = near[tuple(int(v // 800.0) for v in p.mean(axis=0))]
        siteplant.building(buf, p, z0, zb, h, st, rng, keep, [((0.0, 0.0, 1.0, 1.0), st["kind"], "u" if b["id"] % 2 else "v")], G.z, busy, detail=False)
        buf.hulls.append(_building_hull(p, zb, z0 + h, tree))
    for (i, j), buf in sorted(near.items()):
        buf.into(a.part(f"factories_{i + 1}{'s' if j < -1 else ''}{abs(j + 1)}"))

    polys = [shapely.Polygon(p).buffer(0) for _, p, _, _, _ in plants]
    polys = [q for q in polys if q.geom_type == "Polygon"]
    halls = [shapely.Polygon(q) for q in (HALL_A, HALL_B, HALL_C)]
    clip = shapely.box(-15.0, -15.0, 197.0, 125.0).union(shapely.box(*LAWN))
    ground = K.Buf()
    space.trees = siteplant.grounds(ground, G, space, rng)
    siteplant.yard_works(ground, G, space, halls, rng)
    siteplant.bays(ground, G, space, halls, rng)
    ground.into(a.part("yardworks_ev"))
    ground = K.Buf()
    siteplant.aprons(ground, G, space, polys + halls, clip, [shapely.box(*LAWN).buffer(3.0, join_style="mitre")],
                     halls + [q for q, (b, *_) in zip(polys, plants) if b["id"] in siteplant.FACTORY], drop=lambda q: _drop(a.get("land").mesh, q))
    main = {b["id"]: shapely.Polygon(p) for b, p, *_ in plants if b["id"] in siteplant.FACTORY}
    siteplant.yard_works(ground, G, space, list(main.values()), rng)
    siteplant.bays(ground, G, space, list(main.values()), rng)
    ids = [q.wkb for q in main.values()]
    siteplant.yard_works(ground, G, space, [q for q in polys if q.area > 6000.0 and q.wkb not in ids], rng, rich=False)
    lids = K.Buf()                                                  # 노면에 놓는 뚜껑. 도로 검사가 따로 보도록 파트를 나눈다
    man, drain, yaws = siteplant.covers(ground, G, R, road_spec, PLANT_AREA, rng)
    for name, pts, yaw in () if roads is None else (("manhole", man, 0.0), ("drain", drain, yaws)):
        q = np.asarray(pts)
        z = _drop(roads, q)
        for d in ((0.5, 0.0), (-0.5, 0.0), (0.0, 0.5), (0.0, -0.5)):    # 뚜껑은 평평하다. 비탈이나 이음매 위에는 놓지 않는다
            z = np.where(np.abs(_drop(roads, q + d) - z) < 0.012, z, np.nan)
        ok = ~np.isnan(z)
        siteplant.P.put(lids, name, np.c_[q, z - 0.004][ok], np.broadcast_to(np.asarray(yaw, float), len(q))[ok])
    ground.into(a.part("yardworks"))
    if roads is not None:
        x, y, z = np.r_[q[ok][0], z[ok][0]]                         # 파트마다 충돌체가 하나는 있어야 해서 첫 뚜껑 밑에 묻는다
        lids.hulls.append(corners(x - 0.3, y - 0.3, x + 0.3, y + 0.3, z - 0.25, z - 0.03))
        lids.into(a.part("covers"))
    return space


# ---------------------------------------------------------------- 나무
def _clump(rng, c, r, seg, rings, z0, z1):
    """잎 뭉치 하나. 구를 들쭉날쭉하게 부풀리고, 아래쪽과 수관 안쪽은 어둡게 칠한다."""
    m = M.sphere(1.0, "t_leaf", seg=seg, rings=rings)
    d = m.v / np.maximum(np.linalg.norm(m.v, axis=1, keepdims=True), 1e-9)
    k = np.ones(len(d))
    for f, amp in ((2.6, 0.20), (4.7, 0.14), (7.9, 0.08)):         # 위치로만 정해야 이음매가 벌어지지 않는다
        k += amp * np.sin(d @ (rng.normal(size=3) * f) + rng.uniform(0, 6.28))
    m.v = d * k[:, None] * r * np.array([1.0, 1.0, 0.78]) + np.asarray(c, float)
    m.n = d
    h = np.clip((m.v[:, 2] - z0) / (z1 - z0), 0.0, 1.0)
    m.col = np.repeat(-(0.50 + 0.38 * h + 0.14 * np.clip(d[:, 2], -1.0, 1.0))[:, None], 3, axis=1)
    return m


def _tree_far(rng):
    """900 m 밖의 활엽수. 줄기와 수관 덩어리 하나."""
    m = M.cone(0.22, 0.12, 3.6, "t_matte", seg=5, at=(0, 0, 1.6))
    m.col = np.tile(T("4a3d30"), (len(m.v), 1))
    m.add(_clump(rng, (0, 0, 5.3), 2.9, 6, 4, 2.6, 8.0))
    return m


def _tree_pine():
    m = M.cone(0.20, 0.10, 4.0, "t_matte", seg=5, at=(0, 0, 2.0))
    m.col = np.tile(T("3f3227"), (len(m.v), 1))
    for z, r0, h in ((3.2, 2.0, 2.6), (4.9, 1.5, 2.4), (6.4, 1.0, 2.2)):
        c = M.cone(r0, 0.05, h, "t_leaf", seg=7, at=(0, 0, z + h / 2))
        c.col = np.full((len(c.v), 3), -1.0)
        m.add(c)
    return m


LEAF = [("4f6b34", 3), ("5b7a3a", 3), ("466232", 2), ("6a8040", 2), ("3f5a30", 2), ("7a8a45", 1)]

TREE_TINT = ["4f6b34", "5b7a3a", "466232", "6a8040"]        # 인스턴스로 놓는 나무의 잎 색
TREE_CSV = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "SourceArt", "Env", "trees.csv")


def build_green(a, G, R, data, built, beds=()):
    L = G.L
    rng = np.random.default_rng(9)
    spots = [(t[0], t[1], 0) for t in data["trees"]]                # (x, y, 종류) 종류: 0 가로수, 1 숲, 2 공원

    def row(p, step):
        spots.extend((x, y, 0) for x, y in K.resample(p, step)[0])

    for line in data["tree_rows"]:
        row(line, 8.0)
    for c, nrm, cls in R.walks:                                     # 큰길 보도의 가로수
        if cls in ("primary", "secondary", "tertiary") and len(c) > 6:
            spots.extend((x, y, 0) for x, y in (c[::3] + nrm[::3] * 0.6)[1:-1])
    row([(LAWN[0] + 6.0, -35.5), (LAWN[2] - 6.0, -35.5)], 9.0)      # 부지 남쪽 녹지 띠 (추정)
    g = L.near
    cx, cy = g.centers()
    gx, gy = np.meshgrid(cx[::8], cy[::8])
    gx = gx + (rng.random(gx.shape) - 0.5) * 6.0
    gy = gy + (rng.random(gy.shape) - 0.5) * 6.0
    kind, d = L.kind(gx, gy), site_dist(gx, gy)
    wood = (kind == SL.WOOD) & (d < 1500.0) & (rng.random(gx.shape) < np.where(d < 700.0, 0.8, 0.3))
    park = (kind == SL.GRASS) & (d < 1300.0) & (rng.random(gx.shape) < 0.06)
    spots.extend((x, y, 1) for x, y in zip(gx[wood], gy[wood]))
    spots.extend((x, y, 2) for x, y in zip(gx[park], gy[park]))
    s = np.asarray(spots, float)
    ok = (L.shore(s[:, 0], s[:, 1]) > 4.0) & ~in_halls(s[:, 0], s[:, 1], 2.0) & (site_dist(s[:, 0], s[:, 1]) < 3000.0)
    ok &= ~yard_area(s[:, 0], s[:, 1])
    ok &= ~g.pick(built, s[:, 0], s[:, 1]) | ~g.inside(s[:, 0], s[:, 1])
    s = s[ok]
    s = s[~R.on_road(s[:, 0], s[:, 1], 0.8)]
    _, idx = np.unique(np.floor(s[:, :2] / 3.5).astype(int), axis=0, return_index=True)       # 너무 붙은 나무는 하나만
    s = s[np.sort(idx)]
    if len(beds):                                                   # 공장 마당 화단의 나무
        s = np.vstack([s, np.c_[np.asarray(beds, float), np.zeros(len(beds))]])
    n = len(s)
    z = G.z(s[:, 0], s[:, 1]) - 0.1
    d = site_dist(s[:, 0], s[:, 1])
    pine = (rng.random(n) < 0.3) & (s[:, 2] == 1)
    scale = np.where(s[:, 2] == 0, rng.uniform(0.75, 1.05, n), rng.uniform(0.9, 1.6, n))
    cols = np.array([T(pick(rng, LEAF)) for _ in range(n)])
    cols[pine] *= np.array([0.75, 0.85, 0.8])
    yaw = rng.uniform(0, 360, n)
    # 가까운 나무는 잎 뭉치를 여러 개 쓰고 모양도 몇 가지를 섞는다. 멀수록 단순하다.
    shape = rng.integers(0, 3, n)
    lod = np.where(d < 260.0, 0, np.where(d < 900.0, 1, 2))
    x0, y0, x1, y1 = PLANT_AREA                                     # 1~5공장 둘레의 가로수는 멀어도 가까이에서 볼 수 있다
    lod[(lod == 2) & (s[:, 2] == 0) & (s[:, 0] > x0) & (s[:, 0] < x1) & (s[:, 1] > y0) & (s[:, 1] < y1)] = 1
    lod[(s[:, 2] == 0) & (s[:, 0] > 1450.0) & (s[:, 0] < 2750.0) & (s[:, 1] > -260.0) & (s[:, 1] < 0.0)] = 0       # 야적장 앞 큰길
    lod[pine] = 3
    kit = [siteplant.P.kit("broad_" + k) for k in "abc"]            # 블렌더에서 빚은 나무 (blender/tree_kit.py)
    tmpl = {0: kit, 1: [siteplant.P.kit(f"broad_{k}_far") for k in "abc"], 2: [_tree_far(rng)] * 3, 3: [_tree_pine()] * 3}
    girth = scale * rng.uniform(0.85, 1.15, n)
    wide = np.c_[girth, girth, scale * rng.uniform(0.9, 1.2, n)]
    # 잎이 많은 나무(0, 1단계)는 메시를 몇 가지만 두고 레벨에 인스턴스로 놓는다. 한 메시로 합치면 레이트레이싱 메모리가 그루 수만큼 든다.
    trees = Asset("surroundings__tree")
    rows, tint = [], rng.choice(len(TREE_TINT), n)
    for level in (0, 1):
        for k in range(3):
            for c, col in enumerate(TREE_TINT):
                part = trees.part(f"{'near' if level == 0 else 'far'}_{'abc'[k]}{c + 1}")
                one = K.Buf()
                one.inst(tmpl[level][k], [(0.0, 0.0, 0.0)], [0.0], [1.0], np.array([T(col)]))
                one.hulls.append(corners(-0.22, -0.22, 0.22, 0.22, 0.0, 3.4))
                one.into(part)
                for i in np.nonzero((lod == level) & (shape == k) & (tint == c))[0]:
                    rows.append(f"SM_{trees.name}__{part.name},{s[i, 0]:.3f},{s[i, 1]:.3f},{z[i]:.3f},{yaw[i]:.1f},{wide[i, 0]:.3f},{wide[i, 1]:.3f},{wide[i, 2]:.3f}")
    with open(TREE_CSV, "w", encoding="utf-8", newline="\n") as f:
        f.write("mesh,x,y,z,yaw,sx,sy,sz\n" + "\n".join(rows) + "\n")
    buf = K.Buf()
    for level in (2, 3):
        for k in range(3):
            m = (lod == level) & (shape == k)
            buf.inst(tmpl[level][k], np.c_[s[m, 0], s[m, 1], z[m]], yaw[m], wide[m], cols[m])
    print("    나무", [int((lod == i).sum()) for i in range(4)])
    for i in np.nonzero(d < 800.0)[0]:                               # 줄기 충돌체
        buf.hulls.append(corners(s[i, 0] - 0.22, s[i, 1] - 0.22, s[i, 0] + 0.22, s[i, 1] + 0.22, z[i], z[i] + 3.4 * scale[i]))
    buf.into(a.part("green"))
    return trees


# ---------------------------------------------------------------- 차량
CAR_COLORS = [("f2f2f0", 30), ("c8cacc", 18), ("8e9296", 14), ("1b1c1e", 16), ("3a3f48", 8), ("27406b", 6), ("7a1f22", 4), ("5a6a58", 2),
              ("b9b2a0", 2)]


def _car_low():
    """먼 주차장의 차. 차체와 유리 두 덩어리."""
    b = K.Buf()
    for lo, hi, z0, z1, col in ((((-2.3, -0.9), (2.3, 0.9)), ((-2.3, -0.9), (2.2, 0.9)), 0.12, 1.0, (-1.0, -1.0, -1.0)),
                                (((-1.9, -0.86), (0.95, 0.86)), ((-1.35, -0.72), (0.3, 0.72)), 1.0, 1.46, (0.035, 0.05, 0.065))):
        (ax, ay), (bx, by) = lo
        (cx, cy), (dx, dy) = hi
        base = [(ax, ay), (bx, ay), (bx, by), (ax, by)]
        top = [(cx, cy), (dx, cy), (dx, dy), (cx, dy)]
        for i in range(4):
            j = (i + 1) % 4
            b.quads([[(*base[i], z0), (*base[j], z0), (*top[j], z1), (*top[i], z1)]], "t_gloss", col)
        b.quads([[(*top[0], z1), (*top[1], z1), (*top[2], z1), (*top[3], z1)]], "t_gloss", (-1.0, -1.0, -1.0))
    return b.mesh()


def _car(wheels):
    b = K.Buf()
    side = [(-2.35, 0.34), (2.35, 0.34), (2.35, 0.74), (2.15, 0.90), (1.0, 1.0), (-1.95, 1.05), (-2.35, 0.98)]   # 차체 옆모습 (x, z)
    w, paint, glass, dark = 0.92, (-1.0, -1.0, -1.0), (0.035, 0.05, 0.065), (0.02, 0.02, 0.022)
    k = len(side)
    for i in range(k):
        (xa, za), (xb, zb) = side[i], side[(i + 1) % k]
        b.quads([[(xa, w, za), (xa, -w, za), (xb, -w, zb), (xb, w, zb)]], "t_gloss", paint)
    for sgn in (1, -1):
        v = [(x, sgn * w, z) for x, z in side]
        tri = [(0, i, i + 1) if sgn < 0 else (0, i + 1, i) for i in range(1, k - 1)]
        b.add(v, (0, sgn, 0), np.zeros((k, 2)), tri, "t_gloss", paint)
    lo = [(-1.9, -0.88), (0.95, -0.88), (0.95, 0.88), (-1.9, 0.88)]                                              # 유리와 지붕
    hi = [(-1.35, -0.74), (0.3, -0.74), (0.3, 0.74), (-1.35, 0.74)]
    for i in range(4):
        j = (i + 1) % 4
        b.quads([[(*lo[i], 1.0), (*lo[j], 1.0), (*hi[j], 1.46), (*hi[i], 1.46)]], "t_gloss", glass)
    b.quads([[(*hi[0], 1.46), (*hi[1], 1.46), (*hi[2], 1.46), (*hi[3], 1.46)]], "t_gloss", paint)
    if not wheels:                                                  # 멀리서는 바퀴 대신 어두운 아랫단
        for s in (1, -1):
            q = [(-2.3, s * 0.9, 0.0), (2.3, s * 0.9, 0.0), (2.3, s * 0.9, 0.34), (-2.3, s * 0.9, 0.34)]
            b.quads([q[::-s]], "t_matte", dark)
        return b.mesh()
    m = b.mesh()
    for x in (-1.45, 1.45):
        for y in (-0.84, 0.84):
            c = M.cyl(0.36, 0.24, "t_matte", seg=7, axis="y", at=(x, y, 0.36))
            c.col = np.tile(dark, (len(c.v), 1))
            m.add(c)
    return m


def build_cars(a, G, R, data, built):
    L = G.L
    rng = np.random.default_rng(21)
    pos = []                                                        # (x, y, yaw)
    for line in data["aisles"]:                                     # 주차장 통로 양옆에 줄지어 선 차
        p0 = np.asarray(line, float)
        if len(p0) < 2 or float(site_dist(*p0.T).min()) > 2000.0:
            continue
        p, _ = K.resample(p0, 2.6)
        if len(p) < 3:
            continue
        nl, _ = K.normals(p)
        yaw = np.degrees(np.arctan2(nl[:, 1], nl[:, 0]))
        for side in (1, -1):
            c = p + nl * side * 5.6
            keep = rng.random(len(c)) < 0.86
            pos.extend((x, y, w + (0 if side > 0 else 180)) for (x, y), w in zip(c[keep], yaw[keep]))
    for w in R.ways:                                                # 달리는 차
        spec = road_spec(w)
        if spec is None or w["c"] not in ("primary", "secondary", "tertiary", "trunk") or float(site_dist(*w["p"].T).min()) > 1500.0:
            continue
        p, _ = K.resample(w["p"], 5.0)
        nl, tg = K.normals(p)
        lanes = int(round((spec[1] - 1.0) / 3.3))
        for i in range(2, len(p) - 2):
            if rng.random() < 0.035 * lanes:
                if w.get("o"):
                    off, flip = (rng.integers(0, lanes) + 0.5 - lanes / 2) * 3.3, 0.0
                else:
                    sgn = int(rng.choice((-1, 1)))
                    off, flip = sgn * (rng.integers(0, max(lanes // 2, 1)) + 0.5) * 3.3, 0.0 if sgn < 0 else 180.0
                c = p[i] + nl[i] * off
                pos.append((c[0], c[1], math.degrees(math.atan2(tg[i][1], tg[i][0])) + flip))
    q = np.asarray(pos, float)
    g = L.near
    ok = (L.shore(q[:, 0], q[:, 1]) > 3.0) & ~in_halls(q[:, 0], q[:, 1], 3.0) & ~yard_area(q[:, 0], q[:, 1])
    ok &= ~g.pick(built, q[:, 0], q[:, 1]) | ~g.inside(q[:, 0], q[:, 1])
    q = q[ok]
    _, idx = np.unique(np.floor(q[:, :2] / 2.45).astype(int), axis=0, return_index=True)
    q = q[np.sort(idx)]
    n = len(q)
    z = G.z(q[:, 0], q[:, 1]) + 0.1
    d = site_dist(q[:, 0], q[:, 1])
    cols = np.array([T(pick(rng, CAR_COLORS)) for _ in range(n)])
    scale = np.c_[rng.uniform(0.92, 1.06, n), np.ones(n), rng.uniform(0.95, 1.18, n)]
    buf = K.Buf()
    for tmpl, m in ((_car(True), d < 200.0), (_car(False), (d >= 200.0) & (d < 600.0)), (_car_low(), d >= 600.0)):
        buf.inst(tmpl, np.c_[q[m, 0], q[m, 1], z[m]], q[m, 2], scale[m], cols[m])
    for i in np.nonzero(d < 800.0)[0]:
        ang = math.radians(q[i, 2])
        u, w = np.array([math.cos(ang), math.sin(ang)]), np.array([-math.sin(ang), math.cos(ang)])
        c = [q[i, :2] + u * sx * 2.3 + w * sy * 0.9 for sx in (-1, 1) for sy in (-1, 1)]
        buf.hulls.append(np.array([(x, y, zz) for x, y in c for zz in (z[i] + 0.3, z[i] + 1.45)]))
    buf.into(a.part("cars"))
    return n


# ---------------------------------------------------------------- 송전탑
def _pylon():
    b = K.Buf()
    col = T("9da2a5")
    levels = [(0.0, 4.0), (12.0, 2.6), (24.0, 1.5), (34.0, 0.9), (46.0, 0.6)]
    quad = ((1, 1), (-1, 1), (-1, -1), (1, -1))
    for (z0, h0), (z1, h1) in zip(levels[:-1], levels[1:]):
        for sx, sy in quad:
            strut(b, (sx * h0, sy * h0, z0), (sx * h1, sy * h1, z1), 0.16, "t_metal", col)
            strut(b, (sx * h0, sy * h0, z0), (-sy * h1, sx * h1, z1), 0.09, "t_metal", col)      # 가새
            strut(b, (sx * h1, sy * h1, z1), (-sy * h1, sx * h1, z1), 0.09, "t_metal", col)
    for z, half in ((30.0, 8.0), (36.0, 7.0), (42.0, 6.0)):         # 완금
        strut(b, (0, -half, z), (0, half, z), 0.14, "t_metal", col)
        strut(b, (0, -half, z), (0, 0, z + 2.0), 0.08, "t_metal", col)
        strut(b, (0, half, z), (0, 0, z + 2.0), 0.08, "t_metal", col)
    return b.mesh()


def build_power(G, data, buf):
    tw = np.asarray([t[:2] for t in data["towers"]], float)
    tw = tw[site_dist(tw[:, 0], tw[:, 1]) < 6000.0]
    tree = cKDTree(tw)
    yaw = np.zeros(len(tw))
    t = np.linspace(0, 1, 6)
    for line in data["lines"]:
        p = np.asarray(line, float)
        if len(p) < 2 or float(site_dist(*p.T).min()) > 6000.0:
            continue
        dist, idx = tree.query(p)
        nl, tg = K.normals(p)
        on = dist < 12.0
        yaw[idx[on]] = np.degrees(np.arctan2(tg[on, 1], tg[on, 0]))
        if float(site_dist(*p.T).min()) > 4000.0:
            continue
        z = G.z(*p.T)
        for off, h in ((-8.0, 30.0), (8.0, 30.0), (-7.0, 36.0), (7.0, 36.0), (-6.0, 42.0), (6.0, 42.0)):      # 전선
            for i in range(len(p) - 1):
                span = float(np.hypot(*(p[i + 1] - p[i])))
                q = p[i] + (p[i + 1] - p[i]) * t[:, None]
                zz = z[i] + (z[i + 1] - z[i]) * t + h - 1.0 - 4.0 * t * (1 - t) * span * 0.03
                nrm = nl[i] * (1 - t[:, None]) + nl[i + 1] * t[:, None]
                K.ribbon(buf, q + nrm * off, zz, t * span, 0.22, "t_matte", T("3a3d40"))
    z = G.z(tw[:, 0], tw[:, 1])
    buf.inst(_pylon(), np.c_[tw, z - 0.3], yaw)
    for (x, y), zz in zip(tw, z):
        buf.hulls.append(np.array([(x + dx * s, y + dy * s, zz + h) for h, s in ((0.0, 4.0), (46.0, 0.8)) for dx in (-1, 1) for dy in (-1, 1)]))


# ---------------------------------------------------------------- 조립
def build_street(G, R, buf):
    """큰길 보도의 가로등과 부지 남쪽 울타리. 자리와 모양은 추정이다."""
    grey = T("9a9ea2")
    for c, nrm, cls in R.walks:
        if cls not in ("trunk", "primary", "secondary") or len(c) < 12:
            continue
        for i in range(5, len(c) - 2, 9):
            x, y = c[i] + nrm[i] * 0.5
            d = float(site_dist(x, y))
            if d > 1400.0:
                continue
            z = float(G.z(x, y))
            buf.box(x - 0.09, y - 0.09, z - 0.2, x + 0.09, y + 0.09, z + 9.0, "t_metal", grey, hull=d < 700.0)
            tip = np.array([x, y]) - nrm[i] * 2.2
            strut(buf, (x, y, z + 8.9), (*tip, z + 9.3), 0.05, "t_metal", grey)
            yaw = math.degrees(math.atan2(nrm[i][1], nrm[i][0]))
            obox(buf, tip[0], tip[1], yaw, 0.75, 0.28, z + 9.22, z + 9.36, "t_metal", T("c9ccce"))
    y = LAWN[1] - 1.2                                               # 울타리: 기둥과 위아래 가로대, 세로 살
    z = Z_LAND
    x = LAWN[0]
    dark = T("3c4144")
    while x < LAWN[2]:
        x1 = min(x + 3.0, LAWN[2])
        if not R.on_road(np.array([x, x1]), np.array([y, y]), 1.5).any():
            buf.box(x - 0.04, y - 0.04, z - 0.2, x + 0.04, y + 0.04, z + 2.1, "t_matte", dark)
            for zz in (0.25, 1.9):
                buf.box(x, y - 0.02, z + zz, x1, y + 0.02, z + zz + 0.05, "t_matte", dark)
            for k in range(1, 20):
                xx = x + (x1 - x) * k / 20.0
                buf.quads([[(xx - 0.012, y, z + 0.3), (xx + 0.012, y, z + 0.3), (xx + 0.012, y, z + 1.9), (xx - 0.012, y, z + 1.9)],
                           [(xx + 0.012, y, z + 0.3), (xx - 0.012, y, z + 0.3), (xx - 0.012, y, z + 1.9), (xx + 0.012, y, z + 1.9)]],
                          "t_matte", dark)
            buf.hulls.append(corners(x, y - 0.05, x1, y + 0.05, z - 0.2, z + 2.1))
        x = x1


# ---------------------------------------------------------------- 수출 선적부두
def _yard_layout():
    root = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
    with open(os.path.join(root, "Content", "Data", "layout.json"), encoding="utf-8") as f:
        return json.load(f)["yard"]


_YARD = {}


def yard_area(x, y, pad=4.0):
    """야적장의 주차장, 인계 구역, 완성차 도로 위인가. 나무와 길가의 차를 여기에는 두지 않는다."""
    import yard as Y
    if not _YARD:
        yard = _yard_layout()
        _YARD.update(zones=[np.asarray(z["polygon"], float) for z in yard["zones"]], pads=[r for h in yard["flow"]["hubs"] for r in h["pad"]],
                     tree=cKDTree(np.vstack([Y._dense(np.asarray(w["p"], float), 3.0) for w in yard["flow"]["ways"]])))
    x, y = np.asarray(x, float), np.asarray(y, float)
    out = np.zeros(x.shape, bool)
    for poly in _YARD["zones"]:
        m = in_rect((poly[:, 0].min() - pad, poly[:, 1].min() - pad, poly[:, 0].max() + pad, poly[:, 1].max() + pad), x, y)
        if m.any():
            out[m] |= Y._inside(poly, x[m], y[m])
    for r in _YARD["pads"]:
        out |= in_rect(r, x, y, pad)
    d, _ = _YARD["tree"].query(np.c_[x, y])
    return out | (d < 4.5 + pad)


# 바닥과 표지에 쓰는 글자. 4 x 6 칸에 그은 획이다
GLYPHS = {
    "0": [[(0, 0), (4, 0), (4, 6), (0, 6), (0, 0)]], "1": [[(2, 0), (2, 6)], [(1, 5), (2, 6)]],
    "2": [[(0, 6), (4, 6), (4, 3), (0, 3), (0, 0), (4, 0)]], "3": [[(0, 6), (4, 6), (4, 0), (0, 0)], [(1, 3), (4, 3)]],
    "4": [[(0, 6), (0, 3), (4, 3)], [(4, 6), (4, 0)]], "5": [[(4, 6), (0, 6), (0, 3), (4, 3), (4, 0), (0, 0)]],
    "6": [[(4, 6), (0, 6), (0, 0), (4, 0), (4, 3), (0, 3)]], "7": [[(0, 6), (4, 6), (4, 0)]],
    "8": [[(0, 0), (4, 0), (4, 6), (0, 6), (0, 0)], [(0, 3), (4, 3)]], "9": [[(4, 3), (0, 3), (0, 6), (4, 6), (4, 0), (0, 0)]],
    "A": [[(0, 0), (0, 6), (4, 6), (4, 0)], [(0, 3), (4, 3)]], "C": [[(4, 6), (0, 6), (0, 0), (4, 0)]],
    "B": [[(0, 0), (0, 6), (3, 6), (4, 5), (4, 4), (3, 3), (0, 3)], [(3, 3), (4, 2), (4, 1), (3, 0), (0, 0)]],
    "-": [[(1, 3), (3, 3)]],
}
ADVANCE = 5.6 / 6.0                                                 # 글자 높이에 대한 글자 간격


class Paint:
    """획으로 쓴 글자와 선을 모아 한 번에 면으로 만든다. 높이가 nan 인 점은 바닥에 쓰는 것이고, 지면에서 lift 만큼 띄운다."""

    def __init__(self, normal=(0.0, 0.0, 1.0)):
        self.q = defaultdict(list)                                  # (재질, 색) -> 사각형의 네 점
        self.normal = np.asarray(normal, float)

    def line(self, key, a, b, width):
        a, b = np.asarray(a, float), np.asarray(b, float)
        ground = bool(np.isnan(a[2]))
        if ground:
            a, b = np.array([a[0], a[1], 0.0]), np.array([b[0], b[1], 0.0])
        t = (b - a) / max(float(np.linalg.norm(b - a)), 1e-9)
        n = np.cross(self.normal, t) * width / 2
        c = np.array([a - t * width / 2 - n, b + t * width / 2 - n, b + t * width / 2 + n, a - t * width / 2 + n])
        if ground:
            c[:, 2] = np.nan
        self.q[key].append(c)

    def text(self, key, text, center, right, up, height):
        """center 를 가운데로 right 쪽으로 쓴다."""
        right, up, k = np.asarray(right, float), np.asarray(up, float), height / 6.0
        o = np.asarray(center, float) - right * ((len(text) - 1) * ADVANCE * height + 4 * k) / 2 - up * height / 2
        for i, ch in enumerate(text):
            base = o + right * i * ADVANCE * height
            for stroke in GLYPHS[ch]:
                for (x0, y0), (x1, y1) in zip(stroke[:-1], stroke[1:]):
                    self.line(key, base + right * x0 * k + up * y0 * k, base + right * x1 * k + up * y1 * k, height * 0.13)

    def into(self, buf, G, lift):
        for (mat, col), quads in self.q.items():
            v = np.asarray(quads, float).reshape(-1, 3)
            ground = np.isnan(v[:, 2])
            if ground.any():
                c = v.reshape(-1, 4, 3)[:, :, :2].mean(axis=1)      # 사각형마다 가운데 높이 하나로
                v[:, 2] = np.where(ground, np.repeat(G.z(c[:, 0], c[:, 1]) + lift, 4), v[:, 2])
            base = np.arange(len(quads))[:, None] * 4
            buf.add(v, tuple(self.normal), np.zeros((len(v), 2)), np.concatenate([base + (0, 1, 2), base + (0, 2, 3)]), mat, T(col))


def flat(p):
    return (p[0], p[1], np.nan)


def build_yard(a, G, R, data):
    """선적부두: 안벽, 자동차 운반선, 야적장 주차 칸과 번호, 인계 구역, 공장 출구. 칸 자리는 layout.json 의 yard."""
    import yard as Y
    yard = _yard_layout()
    q0, q1 = (np.asarray(q, float) for q in yard["quay"]["line"])
    u = (q1 - q0) / np.linalg.norm(q1 - q0)
    out = np.array([u[1], -u[0]])
    n = int(np.linalg.norm(q1 - q0) // 6.0)
    inner = q0 + np.outer(np.linspace(0.0, 1.0, n), q1 - q0) - out * yard["quay"]["strip"]
    top = float(G.z(inner[:, 0], inner[:, 1]).max()) + 0.08

    port = K.Buf()                                                  # 안벽과 배
    poly = [q0 + out * 1.2, q1 + out * 1.2, q1 - out * yard["quay"]["strip"], q0 - out * yard["quay"]["strip"]]
    port.prism(poly, Z_WATER - 5.0, top, "g_hard", "g_hard", T("8b8a85"), T("90908b"), base=Z_WATER)
    port.hulls.append(np.array([(*p, z) for p in poly for z in (Z_WATER - 5.0, top)]))
    yaw = math.degrees(math.atan2(u[1], u[0]))
    for d in np.arange(6.0, np.linalg.norm(q1 - q0) - 3.0, 12.0):
        c = q0 + u * d + out * 1.45                                 # 방충재
        obox(port, c[0], c[1], yaw, 1.2, 0.5, Z_WATER + 0.4, top - 0.3, "t_matte", T("17191b"))
        if int(d) % 24 == 6:                                        # 계선주
            c = q0 + u * d - out * 0.9
            obox(port, c[0], c[1], yaw, 0.55, 0.55, top, top + 0.6, "t_matte", T("2b2f33"), hull=True)
    for s in yard["ships"]:
        left = np.array([-math.sin(math.radians(s["yaw"])), math.cos(math.radians(s["yaw"]))])
        shell = K.Buf()                                             # 배의 겉은 따로 둔다. 이름이 __port 로 끝나야 디지털 보기에 남는다
        siteship.build(port, shell, s, Z_WATER, top, Y.SHIP["gap"], -1 if float(left @ out) > 0 else 1)
        shell.into(a.part(s["id"].lower() + "__port"))
    port.into(a.part("port"))

    rows = list(Y.slots(yard))
    xy = np.array([(r[5], r[6]) for r in rows])
    ang = np.radians([r[7] for r in rows])
    fw, sd = np.c_[np.cos(ang), np.sin(ang)], np.c_[-np.sin(ang), np.cos(ang)]
    w, p = yard["slot"]["width"] / 2, yard["slot"]["pitch"] / 2
    corner = np.stack([xy - sd * w - fw * p, xy + sd * w - fw * p, xy + sd * w + fw * p, xy - sd * w + fw * p], axis=1)
    cz = G.z(corner[..., 0].ravel(), corner[..., 1].ravel()).reshape(-1, 4) + 0.06
    k = np.array([r[4] for r in rows], float)
    uv = np.stack([np.c_[np.ones(len(k)), k - 1], np.c_[np.zeros(len(k)), k - 1], np.c_[np.zeros(len(k)), k], np.c_[np.ones(len(k)), k]], axis=1)
    lot = K.Buf()                                                   # 주차선이 그려진 바닥
    base = np.arange(len(rows))[:, None] * 4
    lot.add(np.dstack([corner, cz[..., None]]).reshape(-1, 3), (0, 0, 1), uv.reshape(-1, 2),
            np.concatenate([base + (0, 2, 1), base + (0, 3, 2)]), "g_park", T("6c6c6a"))
    _numbers(lot, G, yard)
    _handover(lot, G, R, yard, top)
    for s in yard["flow"]["sources"]:
        if "wall" in s:
            _exit_door(lot, G, data, s)
    lot.into(a.part("yard"))
    print("    야적장 칸", len(rows))


WHITE, YELLOW, GREY = ("t_matte", "e8e8e4"), ("t_matte", "f2c230"), ("t_matte", "a9aaa6")


def _numbers(buf, G, yard):
    """칸 번호. 열마다 통로 쪽 끝에 "구역-열" 을, 칸마다 가운데에 번호의 끝자리를 쓰고, 통로에는 구역 이름을 크게 쓴다.
    구역이 바뀌는 자리에는 노란 선을 긋는다."""
    pitch, depth, width = yard["slot"]["pitch"], yard["slot"]["depth"], yard["slot"]["width"]
    ink = Paint()
    for z in yard["zones"]:
        a = math.radians(z["yaw"])
        u, v = np.array([math.cos(a), math.sin(a)]), np.array([-math.sin(a), math.cos(a)])
        for b in z["bands"]:
            cols = sorted(b["cols"], key=lambda c: c[0] * u[0] + c[1] * u[1])
            sides = [(sgn, edge) for sgn, edge, at in ((1.0, b["v0"], b["south"]), (-1.0, b["v1"], b["north"])) if at is not None]
            seen = {}
            for i, (x, y, n, part, col) in enumerate(cols):
                c0 = np.array([x, y])
                cu, k0 = float(c0 @ u), int(round((float(c0 @ v) - b["v0"] - pitch / 2) / pitch))
                for sgn, edge in sides:                             # 통로에서 볼 때 바로 읽히게 쓴다
                    if (sgn > 0 and k0 == 0) or (sgn < 0 and k0 + n == depth):
                        ink.text(WHITE, f"{z['id']}{part}-{col:03d}", flat(u * cu + v * (edge - sgn * 0.55)), (*(u * sgn), 0.0), (*(v * sgn), 0.0), 0.45)
                        if cu - seen.get((part, sgn), -1e9) > 45.0:
                            seen[(part, sgn)] = cu
                            ink.text(YELLOW, f"{z['id']}{part}", flat(u * (cu + width * 1.5) + v * (edge - sgn * 2.0)), (*(u * sgn), 0.0), (*(v * sgn), 0.0), 1.5)
                sgn = 1.0 if k0 == 0 and b["south"] is not None else -1.0
                for j in range(n):                                  # 칸 번호의 끝자리. 남쪽 칸이 1
                    ink.text(GREY, str(j + 1), flat(c0 + v * pitch * j), (*(u * sgn), 0.0), (*(v * sgn), 0.0), 0.8)
                if i + 1 < len(cols) and cols[i + 1][3] != part:
                    m = (cu + float(np.array(cols[i + 1][:2]) @ u)) / 2
                    ink.line(YELLOW, flat(u * m + v * b["v0"]), flat(u * m + v * b["v1"]), 0.3)
    ink.into(buf, G, 0.105)


def _exit_door(buf, G, data, src):
    """다른 공장의 완성차 출구. 건물 벽에 문틀과 번호판을 붙이고 도로까지 바닥을 깐다. 모양은 정한 것이다 (추정)"""
    (dx, dy), yaw = src["wall"]
    t = np.array([math.cos(math.radians(yaw)), math.sin(math.radians(yaw))])
    door, best = np.array([dx, dy]), None
    for b in data["buildings"]:                                     # 출구 뒤쪽으로 가장 가까운 벽
        poly = np.asarray(b["p"], float)[:, :2]
        if np.hypot(*(poly - door).T).min() > 400.0:
            continue
        for p0, p1 in zip(poly, np.roll(poly, -1, axis=0)):
            e = p1 - p0
            den = -t[0] * e[1] + t[1] * e[0]
            if abs(den) < 1e-9:
                continue
            s = ((p0[0] - door[0]) * e[1] - (p0[1] - door[1]) * e[0]) / den
            f = ((p0[0] - door[0]) * -t[1] - (p0[1] - door[1]) * -t[0]) / den
            if 0.0 < s < 20.0 and 0.0 <= f <= 1.0 and (best is None or s < best[0]):
                best = (s, e / np.linalg.norm(e))
    if best is None:
        return
    s, e = best
    n = np.array([-e[1], e[0]])
    n = n if float(n @ t) > 0 else -n                               # 벽에서 바깥쪽
    wall = door - t * s
    z = float(G.z(wall[0], wall[1]))
    along = math.degrees(math.atan2(e[1], e[0]))
    dark, frame = T("15171a"), T("d7d9d6")
    for off in (-3.3, 3.3):
        c = wall + e * off + n * 0.35
        obox(buf, c[0], c[1], along, 0.5, 0.7, z - 0.3, z + 5.0, "t_matte", frame, hull=True)
    c = wall + n * 0.35
    obox(buf, c[0], c[1], along, 7.1, 0.7, z + 4.4, z + 5.0, "t_matte", frame, hull=True)
    c = wall + n * 0.06
    obox(buf, c[0], c[1], along, 6.1, 0.1, z, z + 4.4, "t_matte", dark)
    obox(buf, c[0], c[1], along, 3.2, 0.16, z + 5.2, z + 6.8, "t_matte", T("1c3d73"))
    ink = Paint((*n, 0.0))
    right = np.cross((0.0, 0.0, 1.0), (*n, 0.0))                    # 밖에서 볼 때 오른쪽
    ink.text(("t_lit", "f4f4f0"), src["name"][0], (*(wall + n * 0.16), z + 6.0), right, (0.0, 0.0, 1.0), 1.1)
    ink.into(buf, G, 0.0)
    reach = s + 4.0                                                 # 벽에서 도로가 시작되는 곳까지의 바닥
    q = [wall - e * 3.0, wall + e * 3.0, wall + e * 3.0 + n * reach, wall - e * 3.0 + n * reach]
    zz = G.z(np.array([p[0] for p in q]), np.array([p[1] for p in q])) + 0.07
    buf.quads([[(*p, h) for p, h in zip(q, zz)]], "g_asphalt", T("5a5b5d"))


YARD_LIFT = 0.06                                                    # 야적장 포장면의 높이 (지면에서)


BAY_SIZE, HOME_SIZE = (6.0, 2.9), (4.7, 2.1)                      # 임시 주차 자리와 로봇 대기 자리의 테두리 (길이, 폭)
RISE = 20.0                                                         # 선적 도로가 안벽 윗면으로 올라서는 비탈의 길이


def _handover(buf, G, R, yard, quay_top):
    """인계 구역의 바닥과 표시. 차와 로봇이 다닐 높이는 yard_ground.json 에 적는다."""
    import yard as Y
    flow = yard["flow"]
    for hub in flow["hubs"]:
        for x0, y0, x1, y1 in hub["pad"]:
            xs = np.linspace(x0, x1, int(math.ceil((x1 - x0) / 4.0)) + 1)
            ys = np.linspace(y0, y1, int(math.ceil((y1 - y0) / 4.0)) + 1)
            gx, gy = np.meshgrid(xs, ys)
            v = np.c_[gx.ravel(), gy.ravel(), G.z(gx.ravel(), gy.ravel()) + 0.05]
            idx = np.arange(len(v)).reshape(gx.shape)
            a0, a1, a2, a3 = idx[:-1, :-1].ravel(), idx[:-1, 1:].ravel(), idx[1:, 1:].ravel(), idx[1:, :-1].ravel()
            buf.add(v, (0, 0, 1), v[:, :2] / 4.0, np.r_[np.c_[a0, a1, a2], np.c_[a0, a2, a3]], "g_asphalt", T("5a5b5d"))

    def stripe(p0, p1, width, mat, col, lift=0.10):
        p0, p1 = np.asarray(p0, float), np.asarray(p1, float)
        n = max(1, int(math.ceil(np.linalg.norm(p1 - p0) / 6.0)))
        t = (p1 - p0) / max(np.linalg.norm(p1 - p0), 1e-9)
        side = np.array([-t[1], t[0]]) * width / 2
        for k in range(n):
            q0, q1 = p0 + (p1 - p0) * k / n - t * (width / 2 if k == 0 else 0.0), p0 + (p1 - p0) * (k + 1) / n + t * (width / 2 if k == n - 1 else 0.0)
            c = [q0 - side, q1 - side, q1 + side, q0 + side]
            z = G.z(np.array([q[0] for q in c]), np.array([q[1] for q in c])) + lift
            buf.quads([[(*q, h) for q, h in zip(c, z)]], mat, col)

    def frame(cx, cy, lx, ly, width, mat, col):
        c = [(cx - lx / 2, cy - ly / 2), (cx + lx / 2, cy - ly / 2), (cx + lx / 2, cy + ly / 2), (cx - lx / 2, cy + ly / 2)]
        for i in range(4):
            stripe(c[i], c[(i + 1) % 4], width, mat, col)

    ink = Paint()
    for hub in flow["hubs"]:                                        # 차를 임시로 세우는 자리와 로봇 대기 자리 (초록 테두리)
        for i, (x, y, _) in enumerate(hub["bays"]):
            frame(x, y, BAY_SIZE[0], BAY_SIZE[1], 0.30, "t_lit", T("19c55a"))
            ink.text(WHITE, f"{hub['id']}{i + 1}", flat((x - BAY_SIZE[0] / 2 - 1.2, y)), (0.0, 1.0, 0.0), (-1.0, 0.0, 0.0), 0.7)
        for x, y, _ in hub["homes"]:
            frame(x, y, HOME_SIZE[0], HOME_SIZE[1], 0.22, "t_lit", T("19c55a"))
        ys = [b[1] for b in hub["bays"]] + [h[1] for h in hub["homes"]]
        y0, y1 = min(min(ys) - 4.0, min(r[1] for r in hub["pad"]) + 1.0), max(r[3] for r in hub["pad"]) - 3.0
        for x in hub["corridor"]:                                   # 통로로 가는 길의 차로 중심 점선
            for y in np.arange(y0, y1, 6.0):
                stripe((x, y), (x, y + 2.0), 0.12, "t_matte", T("e8e8e4"))
    ink.into(buf, G, 0.105)
    w = np.array(flow["drivers"]["wait"])                           # 셔틀을 기다리는 자리 (흰색)
    frame(*w.mean(axis=0), np.ptp(w[:, 0]) + 1.6, np.ptp(w[:, 1]) + 1.6, 0.12, "t_matte", T("e8e8e4"))

    def lift3(p):
        p = np.asarray(p, float)
        z = R.surface(p[:, 0], p[:, 1])
        z = np.where(np.isnan(z), G.z(p[:, 0], p[:, 1]) + YARD_LIFT * yard_area(p[:, 0], p[:, 1], 0.0), z)
        z = np.where(in_rect(BLD, p[:, 0], p[:, 1]), 0.0, z)
        return [[round(float(a), 3), round(float(b), 3), round(float(c), 3)] for a, b, c in np.c_[p, z]]

    # 선적 도로와 통로 길의 노면. 격자에서는 가까운 점의 높이를 쓴다
    load = [(p, z, wd) for p, z, wd in R.surf if abs(wd - next(w["w"] for w in flow["ways"] if w.get("w"))) < 1e-6]
    lp = np.vstack([np.c_[Y._dense(p, 1.0), np.interp(np.r_[0.0, np.cumsum(np.hypot(*np.diff(Y._dense(p, 1.0), axis=0).T))],
                                                      np.r_[0.0, np.cumsum(np.hypot(*np.diff(p, axis=0).T))], z)] for p, z, _ in load])
    load_tree, load_half = cKDTree(lp[:, :2]), load[0][2] / 2

    def grid(x0, y0, x1, y1, lift, step=2.0):
        gx, gy = np.meshgrid(np.arange(x0, x1 + 0.01, step), np.arange(y0, y1 + 0.01, step))
        gx, gy = gx.ravel(), gy.ravel()
        z = G.z(gx, gy) + lift
        if lift:
            d, i = load_tree.query(np.c_[gx, gy])
            z = np.where(d < load_half + 0.3, np.maximum(z, lp[i, 2]), z)
        z = np.where(in_rect(BLD, gx, gy), 0.0, z)
        return dict(x0=x0, y0=y0, step=step, nx=int(round((x1 - x0) / step)) + 1, ny=int(round((y1 - y0) / step)) + 1, z=[round(float(h), 3) for h in z])

    def cross(p):
        """길의 높이. 건너는 지도 도로 위에서는 그 노면을 탄다."""
        z = np.array([q[2] for q in lift3(p)])
        zo = R.surface(p[:, 0], p[:, 1], R.other)
        return np.where(np.isnan(zo), z, np.maximum(z, zo + 0.01))

    def lift_load(p, ship, slope=0.0):
        """선적하러 가는 길의 높이. 건너는 도로의 노면, 안벽으로 오르는 비탈, 안벽 윗면, 선미 램프, 배 안 갑판을 차례로 탄다.
        slope 가 있으면 그 폭으로 비탈의 노면도 만든다."""
        p = np.asarray(p, float)
        z = cross(p)
        on_quay = Y._seg_dist(p[:, 0], p[:, 1], *yard["quay"]["line"]) < yard["quay"]["strip"]
        z = np.where(on_quay, np.maximum(z, quay_top + 0.02), z)
        d = np.r_[0.0, np.cumsum(np.hypot(*np.diff(p, axis=0).T))]
        kq = int(np.argmax(on_quay))                                # 안벽 윗면은 야적장 바닥보다 높다. 그 앞 RISE 미터에서 올라선다
        f = np.where(np.arange(len(p)) < kq, smooth(1.0 - (d[kq] - d) / RISE), 0.0)
        z = z + (quay_top + 0.04 - z) * f
        if slope:
            k0 = max(int(np.argmax(f > 0.0)) - 1, 0)
            pr, zr = p[k0:kq + 1], z[k0:kq + 1]
            K.ribbon(buf, pr, zr, d[k0:kq + 1], slope, "road_2", skirt=2.2)
            nl, _ = K.normals(pr)
            for i in range(len(pr) - 1):
                c = [pr[i] + nl[i] * slope / 2, pr[i] - nl[i] * slope / 2, pr[i + 1] - nl[i + 1] * slope / 2, pr[i + 1] + nl[i + 1] * slope / 2]
                buf.hulls.append(np.array([(*q, h - e) for q, h in zip(c, (zr[i], zr[i], zr[i + 1], zr[i + 1])) for e in (0.0, 0.5)]))
        ramp = ship["ramp"]
        foot, top = np.asarray(ramp["foot"], float), np.asarray(ramp["top"], float)
        run = float(np.linalg.norm(top - foot))
        s = (p - foot) @ (top - foot) / run
        land = quay_top + 0.05
        sill = Z_WATER + next(sh for sh in yard["ships"] if sh["id"] == ship["id"])["sill"]
        k0 = int(np.nonzero(s <= -ramp["flap"] + 0.01)[0][-1])       # 램프 끝자락에 닿는 점
        on = np.arange(len(p)) > k0
        up = np.where(s < 0.0, land + 0.02 + 0.10 * (s + ramp["flap"]) / ramp["flap"], land + 0.12 + (sill - land - 0.12) * np.clip(s / run, 0.0, 1.0))
        z = np.where(on, up, z)
        return [[round(float(a), 3), round(float(b), 3), round(float(c), 3)] for a, b, c in np.c_[p, z]]

    # 걷고 달리는 바닥의 높이. 주차장과 인계 구역을 덮는 네모들이고, 겹치는 곳은 앞의 것을 쓴다
    areas = []
    for z in yard["zones"]:
        hub = next(h for h in flow["hubs"] if h["id"] == z["hub"])
        pts = np.array([r[5:7] for r in Y.slots(yard) if r[8] == z["id"]] + ([(r[0], r[1]) for r in hub["pad"]] + [(r[2], r[3]) for r in hub["pad"]]
                                                                              if z["id"] == hub["lots"][0] else []))
        lo, hi = np.floor((pts.min(axis=0) - 12.0) / 2) * 2, np.ceil((pts.max(axis=0) + 12.0) / 2) * 2
        areas.append((z["id"] != flow["road"]["lot"], [float(lo[0]), float(lo[1]), float(hi[0]), float(hi[1])]))
    paths = dict(shuttle=lift3(flow["shuttle"]["path"]))
    for s in flow["sources"]:
        for hub, ways in s["drive"].items():
            for i, p in enumerate(ways):
                paths[f"drive_{s['id']}_{hub}{i}"] = lift3(p)
    for s in flow["load"]["ships"]:
        paths[f"load_{s['id']}_in"] = lift_load(s["in"], s)
        paths[f"load_{s['id']}_out"] = lift_load(s["out"][::-1], s)[::-1]
    for ln in flow["load"]["links"]:                               # 다른 주차장에서 부두 통로까지 건너가는 길
        for side in ("in", "out"):
            q = np.asarray(ln[side], float)
            paths[f"link_{ln['lot']}_{side}"] = [[round(float(a), 3), round(float(b), 3), round(float(c), 3)] for a, b, c in np.c_[q, cross(q)]]
    ground = dict(
        paths=paths,
        grids=[grid(*r, YARD_LIFT) for _, r in sorted(areas, key=lambda t: not t[0])] + [grid(-64.0, -60.0, 0.0, 112.0, 0.0)],
        lines=R.outline(),
        # 디지털 보기에서 테두리로 그릴 자리
        boxes=[[x, y, *BAY_SIZE] for h in flow["hubs"] for x, y, _ in h["bays"]] + [[x, y, *HOME_SIZE] for h in flow["hubs"] for x, y, _ in h["homes"]])
    width = next(w["w"] for w in flow["ways"] if w.get("w"))
    for s in flow["load"]["ships"]:                                 # 안벽으로 오르는 비탈의 노면
        lift_load(s["line"], s, width)
    root = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
    with open(os.path.join(root, "Content", "Data", "yard_ground.json"), "w", encoding="utf-8") as f:
        json.dump(ground, f, separators=(",", ":"))


def built_mask(L, data, more=()):
    """가까운 격자에 그린 건물과 탱크 자리."""
    g = L.near
    img = g.image()
    dr = ImageDraw.Draw(img)
    for b in data["buildings"]:
        dr.polygon(g.px(b["p"]), fill=1, outline=1)
    for q in more:                                                  # 구내 시설
        dr.polygon(g.px(np.asarray(q.exterior.coords)[:-1]), fill=1, outline=1)
    for t in data["tanks"]:
        (x0, y0), (x1, y1) = g.px([(t[0] - t[2], t[1] - t[2]), (t[0] + t[2], t[1] + t[2])])
        dr.ellipse([x0, y0, x1, y1], fill=1)
    return np.asarray(img) > 0


def assets():
    data = SL.load()
    L = SL.Land(data)
    cx, cy = L.near.centers()                                       # 구내 녹지 띠
    L.cls_near[np.ix_((cy > LAWN[1]) & (cy < LAWN[3]), (cx > LAWN[0]) & (cx < LAWN[2]))] = SL.GRASS
    a = Asset("surroundings")
    G = Ground(L)
    G.build(a)
    build_water(a, G)
    R = Roads(G, data)
    roads = R.build(a)
    build_rails(G, R, data, roads)
    roads.into(a.part("roads"))
    space = build_plants(a, G, R, data, build_town(a, G, data, R), a.get("roads").mesh)
    works = K.Buf()
    big = [w for w in R.ways if w.get("b") and w["length"] > 2500.0]
    if len(big) == 2:
        build_big_bridge(G, big, works)
    build_power(G, data, works)
    build_street(G, R, works)
    works.into(a.part("works"))
    built = built_mask(L, data, space.used)
    trees = build_green(a, G, R, data, built, space.trees)
    build_cars(a, G, R, data, built)
    build_yard(a, G, R, data)
    return [a, trees]
