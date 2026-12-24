"""자동차 운반선(PCTC). 울산 수출 선적부두에 접안한 두 배(GLOVIS, EUKOR)의 사진을 보고 만든다.

배 좌표는 x 가 뱃머리 쪽, y 가 좌현, z 가 위다. 사진처럼 우현을 안벽에 대고 선미 램프를 안벽에 내린다.
겉모양(선체, 거주구, 굴뚝, 램프, 글자, 계류줄)은 블렌더에서 만든 SourceArt/Env/ship_kit.npz 를 놓는다 (blender/ship_kit.py).
차가 다니는 배 안과 충돌체는 여기서 만든다. 갑판과 경사로의 자리는 layout/yard.py 의 길과 같아야 한다.
"""
import math
import os

import numpy as np

from materials import tint as T

KIT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "SourceArt", "Env", "ship_kit.npz")
KEY = {"glovis": "S1", "eukor": "S2"}
# 선체 윤곽의 값은 ship_kit.blend 를 만든 식과 같다. x0: 수면의 뱃머리 끝, le: 뱃머리가 좁아지는 길이(수면, 위), m: 그 곡선의 지수(수면, 위)
FORM = {"S1": dict(x0=88.0, le=(50.0, 20.0), m=(1.12, 2.0), stem=1.25), "S2": dict(x0=89.0, le=(50.0, 27.0), m=(1.05, 1.75), stem=1.0)}
FORE = 70.0                                             # 뱃머리 격벽의 자리
KNUCKLE, DRAFT = 16.5, 9.0                              # 도색 경계의 높이(뱃머리가 이 위로는 곧게 선다), 흘수
# 선미에서 안으로 파낸 자리: 램프 기둥이 서는 우현 구석과, 구명정이 걸리는 좌현 구석 (안쪽 끝 x, 시작 높이)
# (안쪽 끝 x, 시작 높이, 폭의 두 끝 y)
NOTCH = {"S1": [(-96.8, 4.9, -15.75, -6.9), (-93.5, 19.4, 6.2, 11.6)], "S2": [(-97.0, 4.9, -15.5, -6.6)]}
TURN = -4.9                                             # 나오는 로봇이 문 안쪽 모서리를 돌아 지나가게 문을 이 y 까지 튼다
VENT = {"S1": 0.18, "S2": 0.15}                         # 기관실 통풍 구획의 자리 (선미에서 잰 길이의 비율)
# 거주구와 굴뚝의 충돌체: x0, x1, y0, y1, 맨 위 갑판에서 잰 z0, z1
BLOCKS = {
    "S1": [(50, 86, -12.5, 12.5, 0, 2.9), (56, 79, -13.6, 13.6, 2.9, 4.2), (66, 76, -16.7, 16.7, 4.1, 7.8), (-58, 50, -8.5, 8.5, 0, 2.6),
           (-78, -70.5, 10.8, 16.1, 0, 10.2), (-90, -76, 3.5, 11.4, 0, 9.4), (-67, -61.5, 11.0, 16.1, 0, 5.2), (-94, -86, -16.2, -11.5, 0, 5.0),
           (-84, -60, -8.5, 2.5, 0, 2.3)],
    "S2": [(56, 78, -12.5, 12.5, 0, 2.6), (18, 56, -10.8, 10.8, 0, 5.7), (56, 72.5, -9.5, 9.5, 2.6, 4.9), (61, 73.5, -11.5, 11.5, 4.9, 8.0),
           (63, 69.5, -15.9, 15.9, 4.8, 6.0), (-84, -66, -15.6, -6.5, 0, 2.8), (-79.4, -72.6, -14.0, -8.4, 2.8, 9.5), (-99, -87.5, 9.0, 15.7, 0, 3.0),
           (-70, -30, -7.0, 7.0, 0, 1.9)],
}


class Hull:
    """높이마다 다른 선체 윤곽 (물에 잠긴 선미는 안으로 깎인다)"""

    def __init__(self, key, half, b):
        self.f, self.half, self.b = FORM[key], half, b

    @staticmethod
    def _s(z):
        return min(1.0, max(0.0, z / KNUCKLE))

    def entrance(self, z):
        """뱃머리가 좁아지기 시작하는 곳과 그 길이"""
        s = self._s(z)
        tip = self.f["x0"] + (self.half - self.f["x0"]) * s ** self.f["stem"]
        length = self.f["le"][0] + (self.f["le"][1] - self.f["le"][0]) * s ** 0.9
        return tip - length, length

    def breadth(self, x, z):
        x0, length = self.entrance(z)
        t = 1.0 - (x - x0) / length
        if t <= 0.0:
            return 0.0
        m = self.f["m"][0] + (self.f["m"][1] - self.f["m"][0]) * self._s(z) ** 1.1
        f = 1.0 if t >= 1.0 else (1.0 - (1.0 - t) ** 2) ** (1.0 / m)
        low = -DRAFT + (DRAFT - 0.6) * min(1.0, max(0.0, (-52.0 - x) / 48.0)) ** 1.5
        k = min(1.0, max(0.0, (-40.0 - x) / 60.0))
        full = -6.5 + 10.0 * k ** 1.6                   # 이 높이부터 폭이 다 찬다
        if z < full:
            r = min(1.0, max(0.0, (full - z) / (full - low)))
            f *= max(0.0, 1.0 - r * r) ** (1.0 / (5.0 - 2.5 * k))
        return self.b * f


def skin(buf, s, zw, place):
    """겉모양을 놓는다. 선체는 안에서도 보이게 안쪽 면을 따로 붙인다."""
    key = KEY[s["livery"]]
    with np.load(KIT) as f:
        d = {k[3:]: f[k] for k in f.files if k.startswith(key + "_")}
    v, n = place(d["v"], d["n"])
    names = d["mats"][d["mat"]]
    buf.add(v, n, d["uv"], d["tri"], names, d["c"])
    tri = d["tri"][d["skin"]]
    used, tri = np.unique(tri, return_inverse=True)
    vi, ni = d["v"][used].astype(float), d["n"][used].astype(float)
    vi -= ni * 0.02                                     # 겉면과 겹치지 않게 조금 안으로
    v, n = place(vi, -ni)
    buf.add(v, n, None, tri.reshape(-1, 3)[:, ::-1], "t_lit", T("dcdfdc"))


def build(buf, shell, s, zw, quay_z, gap, q):
    """buf: 배 안, shell: 겉모양과 그 충돌체. s: 배치(x, y, yaw, length, beam, livery), zw: 수면, quay_z: 안벽 윗면, gap: 안벽과 뱃전 사이, q: 안벽이 있는 쪽"""
    key = KEY[s["livery"]]
    if q != -1 or abs(quay_z - zw - 3.97) > 0.15 or s["length"] != 200.0 or s["beam"] != 32.3 or s["sill"] != 5.2:
        raise ValueError(f"ship_kit 의 램프와 선체가 이 자리에 맞지 않는다: q {q}, 안벽 {quay_z - zw:.2f}")
    a = math.radians(s["yaw"])
    u, w = np.array([math.cos(a), math.sin(a)]), np.array([-math.sin(a), math.cos(a)])
    o = np.array([s["x"], s["y"]])
    half, b, length = s["length"] / 2, s["beam"] / 2, s["length"]
    deck = zw + 28.0                                    # 맨 위 갑판
    hull = Hull(key, half, b)

    def P(x, y, z):
        c = o + u * x + w * y
        return (float(c[0]), float(c[1]), float(z))

    def face(pts, out, mat, col):
        """배 좌표의 네 꼭짓점. out(배 좌표) 쪽을 보게 감는 방향을 맞춘다."""
        p = np.array(pts, float)
        if float(np.dot(np.cross(p[1] - p[0], p[3] - p[0]), out)) < 0:
            pts = pts[::-1]
        buf.quads([[P(*v) for v in pts]], mat, col)

    def both(pts, mat, col):
        buf.quads([[P(*v) for v in pts], [P(*v) for v in pts[::-1]]], mat, col)

    def box(x0, x1, y0, y1, z0, z1, mat, col, solid=False, roof_col=None):
        c = [P(x0, y0, 0)[:2], P(x1, y0, 0)[:2], P(x1, y1, 0)[:2], P(x0, y1, 0)[:2]]
        buf.prism(c, z0, z1, mat, mat, col, col if roof_col is None else roof_col, base=z0)
        if solid:
            buf.hulls.append(np.array([(x, y, z) for x, y in c for z in (z0, z1)]))

    def place(v, n):
        w3 = np.c_[o + np.outer(v[:, 0], u) + np.outer(v[:, 1], w), v[:, 2] + zw]
        return w3, np.c_[np.outer(n[:, 0], u) + np.outer(n[:, 1], w), n[:, 2]]

    skin(shell, s, zw, place)

    # ---- 충돌체는 속이 빈 껍질이다: 양 뱃전, 뱃머리, 선미 판(문 둘레), 바닥, 맨 위 갑판
    sill = zw + s["sill"]
    door_w, door_h = s["door"]
    yd = sorted((q * (b - 0.8), q * (b - 0.8 - door_w)))                            # 선미 문은 안벽 쪽으로 붙어 있다
    inner = T("dcdfdc")
    wall = 0.4

    def solid(pts):
        shell.hulls.append(np.array([P(*p) for p in pts]))

    for z0, z1 in ((-2.0, 3.0), (3.0, 10.0), (10.0, KNUCKLE), (KNUCKLE, 28.0)):
        for i, z in enumerate((z0, z1)):                                            # 두 높이에서 같은 비율로 나눈 윤곽
            xe, le = hull.entrance(z)
            xs = np.r_[np.linspace(-half, xe, 5), [xe + le * math.sin(math.pi / 2 * j / 6) for j in range(1, 7)]]
            line = [(x, hull.breadth(x, z)) for x in xs[:-1]] + [(xs[-1], 0.0)]
            low = line if i == 0 else low
        for sgn in (1, -1):
            for (a0, a1), (b0, b1) in zip(zip(low[:-1], low[1:]), zip(line[:-1], line[1:])):
                pts = [(x, sgn * y, z) for (x, y), z in ((a0, zw + z0), (a1, zw + z0), (b0, zw + z1), (b1, zw + z1))]
                solid(pts + [(x - (wall if x > 60 else 0.0), sgn * max(0.0, abs(y) - wall), z) for x, y, z in pts])

    def slab(x0, x1, y0, y1, z0, z1):
        solid([(x, y, z) for x in (x0, x1) for y in (y0, y1) for z in (z0, z1)])

    xn = NOTCH[key][0][0]                                                           # 램프 기둥이 서는 구석의 안쪽 벽
    slab(-half, -half + wall, yd[1] + 0.6, b, zw - 2.0, deck)
    slab(xn, xn + wall, -b, yd[0], sill, deck)
    slab(xn, xn + wall, yd[0], TURN, sill + door_h, deck)
    slab(-half, xn + wall, yd[0], yd[1], zw - 2.0, sill)
    xe, le = hull.entrance(28.0)
    top = [(-half, b), (xe, b), (xe + le * 0.6, hull.breadth(xe + le * 0.6, 28.0)), (half, 0.0)]
    top += [(x, -y) for x, y in top[-2::-1]]
    solid([(x, y, z) for x, y in top for z in (deck - 0.25, deck)])
    for x0, x1, y0, y1, z0, z1 in BLOCKS[key]:
        slab(x0, x1, y0, y1, deck + z0, deck + z1)

    # ---- 내부: 차를 싣는 갑판, 갑판 사이 경사로, 기둥, 기관실 통풍 구획
    levels = [zw + h for h in s["decks"]]
    ceil_of = levels[1:] + [deck - 0.25]
    xf = -half + length * VENT[key]
    yf = -q * b * 0.42
    lane = sorted((-q * (b - 8.2), -q * (b - 1.2)))                                 # 경사로는 안벽 반대쪽 뱃전을 따라 있다. 오르는 줄과 내려오는 줄 두 줄 폭
    floor_col, ramp_col = T("5f7468"), T("6b7f72")
    ramps = []                                                                      # (아래 갑판 번호, 시작 x, 끝 x)
    for i in range(len(levels) - 1):
        run = (levels[i + 1] - levels[i]) * 6.0
        ramps.append((i, -46.0, -46.0 + run) if i % 2 == 0 else (i, 40.0, 40.0 - run))
    for i, z in enumerate(levels):
        hole = None
        if i > 0:
            _, xa, xb = ramps[i - 1]
            hole = tuple(sorted((xa, xb)))
        h = z - zw
        aft = [(x + 0.1, y0, y1) for x, z0, y0, y1 in NOTCH[key] if h >= z0 - 0.1]    # 이 층에 걸리는 파낸 자리
        xs0, (xe, le) = max([-half + 0.12] + [x for x, _, _ in aft]), hull.entrance(h)
        cuts = sorted({-99.0, 99.0} | {y for _, y0, y1 in aft for y in (y0, y1)})
        for ya, yb in zip(cuts[:-1], cuts[1:]):                                     # 파낸 자리 옆의 선미 끝까지 바닥을 잇는다
            x0 = max([-half + 0.12] + [x for x, y0, y1 in aft if y0 < (ya + yb) / 2 < y1])
            side = hull.breadth(x0, h) - 0.12
            ya, yb = max(ya, -side), min(yb, side)
            if xs0 - x0 > 0.05 and yb - ya > 0.05:
                quad = [(x0, ya, z), (xs0, ya, z), (xs0, yb, z), (x0, yb, z)]
                face(quad, (0, 0, 1), "t_lit", floor_col)
                face([(x, y, z - 0.25) for x, y, _ in quad], (0, 0, -1), "t_lit", inner)
                buf.hulls.append(np.array([P(x, y, zz) for x, y, _ in quad for zz in (z - 0.25, z)]))
        if z == sill:                                                               # 로봇이 도는 자리의 바닥과 천장
            face([(-99.2, -7.5, z), (xs0, -7.5, z), (xs0, aft[0][2], z), (-99.2, aft[0][2], z)], (0, 0, 1), "t_lit", floor_col)
            face([(-99.2, -7.35, z + 4.8), (xs0, -7.35, z + 4.8), (xs0, TURN, z + 4.8), (-99.2, TURN, z + 4.8)], (0, 0, -1), "t_lit", inner)
        xs = set(np.linspace(xs0, xe, 4)) | {xe + le * math.sin(math.pi / 2 * j / 10) for j in range(1, 10)}
        if hole:
            xs |= set(hole)
        xs = sorted(xs)
        hb = lambda x: max(0.02, hull.breadth(x, h) - 0.12)
        for xa, xb in zip(xs[:-1], xs[1:]):
            spans = [(-1.0, 1.0)]                                                   # 반폭에 곱하는 범위
            if hole and xa >= hole[0] - 1e-6 and xb <= hole[1] + 1e-6:
                spans = "hole"
            for part in ([(None, lane[0]), (lane[1], None)] if spans == "hole" else [(None, None)]):
                ya0, ya1 = (-hb(xa) if part[0] is None else part[0]), (hb(xa) if part[1] is None else part[1])
                yb0, yb1 = (-hb(xb) if part[0] is None else part[0]), (hb(xb) if part[1] is None else part[1])
                if ya1 - ya0 < 0.05 and yb1 - yb0 < 0.05:
                    continue
                quad = [(xa, ya0, z), (xb, yb0, z), (xb, yb1, z), (xa, ya1, z)]
                face(quad, (0, 0, 1), "t_lit", floor_col)
                face([(x, y, zz - 0.25) for x, y, zz in quad], (0, 0, -1), "t_lit", inner)
                buf.hulls.append(np.array([P(x, y, zz) for x, y, _ in quad for zz in (z - 0.25, z)]))
        if hole:                                                                    # 뚫린 곳의 테두리
            for xa, xb, ya, yb, out in ((hole[0], hole[1], lane[0], lane[0], (0, 1, 0)), (hole[0], hole[1], lane[1], lane[1], (0, -1, 0)),
                                        (hole[0], hole[0], lane[0], lane[1], (1, 0, 0)), (hole[1], hole[1], lane[0], lane[1], (-1, 0, 0))):
                face([(xa, ya, z - 0.25), (xb, yb, z - 0.25), (xb, yb, z), (xa, ya, z)], out, "t_lit", inner)
        top_z = ceil_of[i]
        for x in np.arange(-80.0, 61.0, 20.0):                                      # 기둥. 경사로 쪽은 돌아가는 길을 비켜 안쪽에
            for y in (-q * b * 0.22, q * b * 0.42):
                if abs(x - xf) < 7.0 and abs(y - yf) < 5.0:
                    continue
                box(x - 0.25, x + 0.25, y - 0.25, y + 0.25, z, top_z - 0.25 if i < len(levels) - 1 else deck - 0.02, "t_lit", T("e9ebe8"), solid=True)
        tip = [(max(0.05, hull.breadth(FORE, h + (top_z - z) * j / 4) - 0.02), z + (top_z - z) * j / 4) for j in range(5)]
        for (ya, za), (yb, zb) in zip(tip[:-1], tip[1:]):                           # 뱃머리 격벽. 앞쪽의 닻 받침을 가린다. 차는 x 57 까지만 선다
            face([(FORE, -ya, za), (FORE, ya, za), (FORE, yb, zb), (FORE, -yb, zb)], (-1, 0, 0), "t_lit", inner)
        slab(FORE, FORE + 0.2, -tip[0][0], tip[0][0], z, top_z)
        for y in (-b * 0.72, -b * 0.2, b * 0.2, b * 0.72):                          # 천장 조명
            for x in np.arange(-half + 8.0, xe - 2.0, 9.0):
                if lane[0] - 0.8 < y < lane[1] + 0.8 and any(min(a_, b_) - 1 < x < max(a_, b_) + 1 for _, a_, b_ in ramps):
                    continue
                if abs(y) > hull.breadth(x + 1.4, h) - 1.0 or x < xs0 or x > FORE - 2.0:
                    continue
                zc = top_z - 0.27 if i < len(levels) - 1 else deck - 0.04
                face([(x, y - 0.09, zc), (x + 1.4, y - 0.09, zc), (x + 1.4, y + 0.09, zc), (x, y + 0.09, zc)], (0, 0, -1), "lamp_white", T("ffffff"))
    for i, xa, xb in ramps:                                                         # 갑판 사이 경사로
        za, zc = levels[i], levels[i + 1]
        yl0, yl1 = lane[0] + 0.3, lane[1] - 0.3
        quad = [(xa, yl0, za), (xb, yl0, zc), (xb, yl1, zc), (xa, yl1, za)]
        if xb < xa:
            quad = [quad[3], quad[2], quad[1], quad[0]]
        face(quad, (0, 0, 1), "t_lit", ramp_col)
        face([(x, y, zz - 0.22) for x, y, zz in quad], (0, 0, -1), "t_lit", inner)
        for ya_, out in ((yl0, (0, -1, 0)), (yl1, (0, 1, 0))):
            face([(xa, ya_, za - 0.22), (xb, ya_, zc - 0.22), (xb, ya_, zc), (xa, ya_, za)], out, "t_lit", inner)
            both([(xa, ya_, za + 0.0), (xb, ya_, zc + 0.0), (xb, ya_, zc + 0.45), (xa, ya_, za + 0.45)], "t_matte", T("c9a332"))
        buf.hulls.append(np.array([P(x, y, zz + d_) for x, y, zz in quad for d_ in (-0.22, 0.0)]))
    vent = sorted((yf + q * 4.0, -q * (b - 8.8)))                                  # 뱃전 쪽 끝은 경사로의 내려오는 줄을 비켜 둔다
    box(xf - 6.0, xf + 6.0, vent[0], vent[1], levels[0], deck - 0.02, "t_lit", T("e4e6e3"), solid=True)

    # ---- 선미 램프의 충돌체: 문턱에서 뒤로, 안벽 쪽으로 비스듬히 내려간다. 차가 다니는 길(yard.ramp_of)과 같은 식이다
    land = quay_z + 0.05
    shift = np.array([-s["ramp_aft"], q * (gap + 3.0 + 0.8 + door_w)])
    ya, yb = q * (b - 0.8 - door_w), q * (b - 0.8)
    a0, b0 = np.array([-half, ya]), np.array([-half, yb])
    solid([(x, y, z - d_) for (x, y), z in ((a0, sill), (b0, sill), (b0 + shift, land + 0.12), (a0 + shift, land + 0.12)) for d_ in (0.03, 0.5)])

    # ---- 계류줄 끝의 계선주. 줄은 겉모양에 들어 있고, 끝 자리는 그것과 같다
    for x in {"S1": (107, 137, 47, -133), "S2": (107, 47, -133)}[key]:
        box(x - 0.3, x + 0.3, q * (b + gap + 0.9) - 0.3, q * (b + gap + 0.9) + 0.3, quay_z, quay_z + 0.62, "t_matte", T("2b2f33"), solid=True)
