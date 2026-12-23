"""현대차 울산공장의 겉모습: EV 공장(1·2·3동), 1~5공장, 그 둘레의 다른 공장 건물과 구내 시설.

윤곽은 지도 그대로다. 지붕의 방향과 형식(박공, 톱니, 환기창, 평지붕)은 위성 사진과 준공 보도 사진을 보고 구역마다 정했고,
치수와 문·창의 자리, 설비 하나하나의 자리는 추정이다. 참고한 자료는 docs/factory-model.md 에 있다.
"""
import math

import numpy as np
import shapely
from shapely.geometry import LineString, Polygon, box

import mesh as M
import plantkit as P
import siteland as SL
import sitekit as K
from materials import tint as T

# 완성차 공장. 색은 준공 보도 사진(하늘색 지붕, 흰 벽)을 따랐다
#   zones: (구역 (u0, v0, u1, v1), 형식, 축) 구역은 윤곽을 두르는 사각형 안의 비율, u 는 +X 쪽 v 는 +Y 쪽. 먼저 적은 것이 앞선다
FACTORY = {
    1262457057: dict(id="F1", wall="e6e7e3", low="c3cad0", trim="7d93a8", stripe=(9.4, 10.3, "2f6da8"), roof="86b1d2", bands=[(5.6, 7.4)], bay=9.0,
                     door="8aa3b8", zones=[((0.62, 0.0, 1.0, 1.0), "saw", "v"), ((0.33, 0.45, 0.62, 1.0), "flat", "u"), ((0.33, 0.0, 0.62, 0.45), "rows", "u"),
                                           ((0.0, 0.0, 0.33, 1.0), "wide", "u")]),
    1262457040: dict(id="F2", wall="e9e6da", low="b9b5a6", trim="8b8f86", roof="7fa9cc", bands=[(5.2, 6.8), (9.6, 11.0)], bay=8.0, skip=4, door="b2a98f",
                     zones=[((0.0, 0.0, 0.42, 0.62), "sharp", "v"), ((0.0, 0.62, 1.0, 1.0), "big", "u"), ((0.42, 0.0, 0.75, 0.62), "grey", "v"), ((0.75, 0.0, 1.0, 0.62), "big", "u")]),
    644406412: dict(id="F3", wall="eceeee", low="a9b7c2", trim="5f7f9b", stripe=(4.6, 5.0, "3f7fb8"), roof="8db7d6", bands=[(6.2, 8.4)], bay=10.0, skip=5, door="c9ced1",
                    zones=[((0.0, 0.0, 0.2, 1.0), "rows", "v"), ((0.2, 0.0, 0.88, 1.0), "strip", "u"), ((0.88, 0.0, 1.0, 1.0), "wide", "v")]),
    651870488: dict(id="F4", wall="dfe5ea", low="8fa3b3", trim="4f6b82", roof="78a8cf", bands=[(5.8, 7.2), (10.2, 11.6)], bay=9.0, skip=6, door="7f97aa", louver="8fa3b3",
                    zones=[((0.0, 0.0, 0.42, 1.0), "stacks", "v"), ((0.42, 0.0, 1.0, 1.0), "vent", "v")]),
    644406415: dict(id="F5", wall="f0f1ef", low="d3d6d6", trim="93a0a9", stripe=(12.0, 12.7, "2b5f94"), roof="6ea3cc", bands=[(7.4, 9.6)], bay=11.0, door="dfe3e4",
                    zones=[((0.0, 0.0, 1.0, 1.0), "long", "v")]),
}
# 둘레의 다른 공장 건물에 돌려 쓰는 모양
OTHERS = [
    dict(wall="e8e9e6", low="c4cacd", trim="8b98a2", roof="92b9d4", bands=[(4.6, 6.0)], bay=9.0, skip=3, kind="rows"),
    dict(wall="dfe4e8", low="9fb0bd", trim="5f7688", roof="7badd1", bands=[(4.8, 6.4)], bay=10.0, skip=4, kind="wide"),
    dict(wall="ebe6d8", low="b8b09c", trim="8f8a78", roof="a9c3d4", bands=[(4.4, 5.8)], bay=8.0, skip=5, kind="vent"),
    dict(wall="eef0f0", low="cfd4d6", trim="a5adb2", roof="c9d3da", bands=[(5.0, 6.6)], bay=9.0, skip=2, kind="wide"),
    dict(wall="d5dce1", low="8d9ba6", trim="66757f", roof="86a9bd", bands=[(4.6, 6.0)], bay=9.0, skip=4, kind="long"),
]
EV_WALL, EV_LOW, EV_TRIM, EV_ROOF = "f1f3f3", "c6cbce", "aab1b5", "e6e9e9"


class Space:
    """구내에서 빈 자리를 찾는다: 건물, 도로, 완성차와 로봇이 다니는 길, 야적장, 주차장, 이미 놓은 것을 피한다."""

    def __init__(self, G, R, data, halls, lanes, yard_area, road_spec):
        self.G, self.yard_area = G, yard_area
        self.solid = [Polygon(np.asarray(b["p"], float)[:, :2]).buffer(0) for b in data["buildings"] if len(b["p"]) >= 3] + [box(*r) for r in halls]
        self.solid += [shapely.Point(t[0], t[1]).buffer(max(t[2], 1.5) + 1.0) for t in data["tanks"]]
        road = []
        for w in R.ways:
            spec = road_spec(w)
            if spec is not None and len(w["p"]) > 1:
                road.append(LineString(np.asarray(w["p"])[:, :2]).buffer(spec[1] / 2 + 0.4, cap_style="flat"))
        road += [LineString(c[:, :2]).buffer(2.2) for c, _, _ in R.walks if len(c) > 1]
        self.roads = road
        park = [LineString(np.asarray(q, float)[:, :2]).buffer(8.6) for q in data["aisles"] if len(q) > 1]
        lane = [shapely.Point(p).buffer(6.5) for p in lanes]
        self.block = self.solid + road + park + lane
        self.tree = shapely.STRtree(self.block)
        self.rtree = shapely.STRtree(road)
        self.lane = shapely.STRtree(lane)
        self.lanes = lane
        self.used = []

    def free(self, poly, pad=0.8, skip_solid=None):
        q = poly.buffer(pad)
        c = np.asarray(shapely.segmentize(poly.exterior, 4.0).coords)
        if np.isin(self.G.L.kind(c[:, 0], c[:, 1]), (SL.GRASS, SL.WOOD, SL.FARM, SL.REED)).any():     # 풀밭 위에는 놓지 않는다
            return False
        if skip_solid is True:                              # 벽에 붙이는 것: 제 건물에 닿는 것은 괜찮다
            hit = [i for i in self.tree.query(q, predicate="intersects") if self.block[i].intersection(q).area > 0.5]
            c = np.asarray(q.exterior.coords)
            return not hit and not any(q.intersects(u) for u in self.used) and not self.yard_area(c[:, 0], c[:, 1]).any()
        for i in self.tree.query(q, predicate="intersects"):
            if skip_solid is None or not self.block[i].equals(skip_solid):
                return False
        if any(q.intersects(u) for u in self.used):
            return False
        c = np.asarray(q.exterior.coords)
        return not self.yard_area(c[:, 0], c[:, 1]).any() and bool((self.G.L.shore(c[:, 0], c[:, 1]) > 6.0).all())

    def take(self, poly):
        self.used.append(poly)

    def roads_in(self, poly):
        hit = self.rtree.query(poly, predicate="intersects")
        return shapely.union_all([self.roads[i] for i in hit]) if len(hit) else Polygon()


def oriented(c, yaw, x0, y0, x1, y1):
    a = math.radians(yaw)
    u, w = np.array([math.cos(a), math.sin(a)]), np.array([-math.sin(a), math.cos(a)])
    return Polygon([np.asarray(c, float)[:2] + u * x + w * y for x, y in ((x0, y0), (x1, y0), (x1, y1), (x0, y1))])


def _cover(buf, poly, h, kind, axis, st, rng, detail=True):
    """구역 하나의 지붕. h 는 벽 윗면."""
    cen, u, hu, hw = K.obb(poly)
    ex, ey = (u, np.array([-u[1], u[0]])) if abs(u[0]) > abs(u[1]) else (np.array([u[1], -u[0]]), u)
    along = ex if axis == "u" else ey
    roof, wall = T(st["roof"]), T(st["wall"])
    cap = st["wall"]

    def make(prof, period, mat="b_rib", col=roof, **kw):
        r = P.Roof(poly, h, prof, period, along, **kw)
        r.cover(buf, mat, col, gable="b_iso", gable_col=wall)
        return r
    if kind == "saw":                                       # 톱니: 완만한 면과 북쪽 유리
        r = make([(0, 0.2), (17.0, 4.2), (17.0, 0.2)], 17.0)
        r.skylights(buf, [(3.0, 8.0)], pitch=18.0)
    elif kind == "sharp":
        r = make([(0, 0.1), (5.5, 3.0), (11.0, 0.1)], 11.0)
        r.monitors(buf, 5.5 * r.period / 11.0, cap, every=2, inset=9.0, scale=0.8)
    elif kind == "grey":
        r = make([(0, 0.1), (6.0, 2.2), (12.0, 0.1)], 12.0, col=T("a8b3a6"))
        r.monitors(buf, 6.0 * r.period / 12.0, "b9c2b6", inset=7.0, scale=0.7)
    elif kind == "big":
        r = make([(0, 0.1), (16.0, 2.6), (32.0, 0.1)], 32.0)
        r.monitors(buf, 16.0 * r.period / 32.0, cap, inset=14.0, scale=1.9)
        r.skylights(buf, [(3.0, 9.0)], pitch=15.0)
    elif kind == "strip":                                   # 3공장: 넓은 박공 사이로 채광대가 길게 선다
        r = make([(0, 0.1), (11.0, 1.0), (11.0, 2.7), (16.0, 3.0), (21.0, 2.7), (21.0, 1.0), (32.0, 0.1)], 32.0)
        k = r.period / 32.0
        for i in range(r.n):                                # 채광대 윗면의 반투명 판
            for s0, s1, t in r.lines(16.0 * k, 6.0)[i:i + 1]:
                for s in np.arange(s0, s1 - 5.0, 6.0):
                    r.slab(buf, s, s + 5.4, 12.0 * k, 15.6 * k, i, 0.04, "t_gloss", T("a5cbc8"))
                    r.slab(buf, s, s + 5.4, 16.4 * k, 20.0 * k, i, 0.04, "t_gloss", T("a5cbc8"))
        r.skylights(buf, [(3.0, 8.0), (24.0, 29.0)], pitch=16.0)
    elif kind == "rows":
        r = make([(0, 0.1), (9.0, 1.7), (18.0, 0.1)], 18.0)
        r.monitors(buf, 9.0 * r.period / 18.0, cap, every=1 if detail else 2, inset=8.0)
        r.skylights(buf, [(2.0, 6.5)], pitch=12.0 if detail else 24.0)
    elif kind == "vent":                                    # 4공장: 좁은 박공마다 솟은 환기창
        r = make([(0, 0.1), (7.5, 2.0), (15.0, 0.1)], 15.0)
        r.monitors(buf, 7.5 * r.period / 15.0, cap, inset=10.0, scale=1.15)
        r.skylights(buf, [(1.5, 5.0)], pitch=10.0 if detail else 20.0)
    elif kind == "long":                                    # 5공장: 넓은 박공 넷과 두 줄의 큰 환기창
        r = make([(0, 0.1), (19.0, 2.8), (38.0, 0.1)], 38.0)
        r.monitors(buf, 19.0 * r.period / 38.0, cap, inset=20.0, scale=1.7)
        r.skylights(buf, [(4.0, 11.0), (27.0, 34.0)], pitch=14.0)
    elif kind in ("flat", "stacks"):                        # 도장 공장: 평지붕에 배기통과 덕트
        r = P.Roof(poly, h, [(0, 0.0), (40.0, 0.5), (80.0, 0.0)], 80.0, along)
        r.cover(buf, "b_flat", T("b9bfc4" if kind == "stacks" else "a9a69c"), gable="b_iso", gable_col=wall)
        _paint_roof(buf, poly, h, r.yaw, rng, r)
        return r
    else:                                                   # wide
        r = make([(0, 0.1), (14.0, 1.8), (28.0, 0.1)], 28.0)
        r.monitors(buf, 14.0 * r.period / 28.0, cap, every=2, inset=12.0)
        r.skylights(buf, [(3.0, 9.0), (19.0, 25.0)], pitch=16.0 if detail else 28.0)
    if detail:
        for q in P.scatter(poly, rng, max(2, int(Polygon(poly).area / 2600)), 9.0, 22.0):
            z = r.height(*q)
            P.put(buf, "fan" if rng.random() < 0.6 else "turbine", (*q, z - 0.25), r.yaw, (1.2, 1.2, 1.2), "c9ced1")
    return r


def _paint_roof(buf, poly, h, yaw, rng, roof=None, col="c5cacd"):
    """도장 공장 지붕의 배기통 무리, 공조기, 덕트."""
    area = Polygon(poly).area
    z = (lambda q: h) if roof is None else (lambda q: roof.height(*q))
    for q in P.scatter(poly, rng, int(area / 700), 6.0, 9.0):
        s = rng.uniform(0.55, 0.9)
        P.put(buf, "stack_s", (*q, z(q) - 0.05), rng.uniform(0, 360), (s, s, rng.uniform(0.6, 1.2)), col)
    for q in P.scatter(poly, rng, int(area / 1500), 10.0, 16.0):
        P.put(buf, "rtu", (*q, z(q) - 0.05), yaw + 90.0 * rng.integers(0, 2), (1.0, 1.0, rng.uniform(1.0, 1.3)), "d3d7d9", hull=True)


def building(buf, poly, z0, zb, h, st, rng, keep, zones, ground, busy, detail=True):
    P.facade(buf, poly, z0, zb, h, st, rng, keep, ground=ground, busy=busy)
    whole = Polygon(P.ccw(poly)).buffer(0)
    cen, u, hu, hw = K.obb(np.asarray(poly, float))
    ex, ey = (u, np.array([-u[1], u[0]])) if abs(u[0]) > abs(u[1]) else (np.array([u[1], -u[0]]), u)
    ex, ey = ex * np.sign(ex[0]), ey * np.sign(ey[1])
    p = np.asarray(poly, float)
    a, b = p @ ex, p @ ey
    left = whole
    for (u0, v0, u1, v1), kind, axis in zones:
        c = [ex * (a.min() + (a.max() - a.min()) * s) + ey * (b.min() + (b.max() - b.min()) * t) for s, t in ((u0, v0), (u1, v0), (u1, v1), (u0, v1))]
        part = left.intersection(Polygon(c).buffer(0.01, join_style="mitre"))
        left = left.difference(Polygon(c).buffer(0.01, join_style="mitre"))
        for g in getattr(part, "geoms", [part]):
            if g.geom_type == "Polygon" and g.area > 20.0:
                ring = np.asarray(g.exterior.coords)[:-1]
                _cover(buf, ring, z0 + h - 0.02, kind if g.area > 900.0 else "wide", axis, st, rng, detail)


# ---------------------------------------------------------------- EV 공장
def ev_hall(buf, poly, h, parapet, st, rng, plain=(), z0=0.0):
    p = P.ccw(poly)
    P.facade(buf, p, z0, z0 - 0.4, h - z0 + parapet, st, rng, plain=plain)
    tri = np.asarray(M._ear_clip([tuple(q) for q in p]), int).reshape(-1, 3)
    buf.add(np.c_[p, np.full(len(p), h)], (0, 0, 1), p, tri, "b_flat", T(EV_ROOF))
    for a, b in zip(p, np.roll(p, -1, axis=0)):             # 난간벽 안쪽
        ln = float(np.hypot(*(b - a)))
        buf.quads([[(*b, h), (*a, h), (*a, h + parapet), (*b, h + parapet)]], "b_iso", T(EV_WALL), [(0, 0), (ln, 0), (ln, parapet), (0, parapet)])


def ev(buf, shapes, rng, sky, openings):
    """EV 공장. shapes: HALL_A/B/C 의 윤곽과 사각형, 의장 건물의 천창과 개구부."""
    A, B, C, RA, RB, RC, z, par = (shapes[k] for k in ("A", "B", "C", "RA", "RB", "RC", "roof", "parapet"))
    base = dict(wall=EV_WALL, low=EV_LOW, trim=EV_TRIM, low_h=1.6, louver="d5d9da", door="c4c9cc", pipe=2)
    ev_hall(buf, A, z, par, dict(base, bands=[(7.2, 10.2)], bay=9.14, skip=5, shutter=0.12, dock=0.10), rng, plain=shapes["plainA"])
    ev_hall(buf, B, 27.0, 1.2, dict(base, bands=[(20.6, 22.2)], bay=10.3, skip=2, shutter=0.05, door_h=6.0, pipe=3), rng)
    ev_hall(buf, C, 19.0, 1.2, dict(base, bands=[(5.4, 7.6), (13.4, 14.8)], bay=9.35, skip=4, shutter=0.10, dock=0.14), rng)
    for rects, top in ((RA, z + par), (RB, 28.2), (RC, 20.2)):
        for x0, y0, x1, y1 in rects:
            buf.hulls.append(np.array([(x, y, q) for x in (x0, x1) for y in (y0, y1) for q in (-0.4, top)]))
    # 1동 강 쪽으로 솟은 기계실 (준공 사진). 흰 벽에 급기 루버가 이어진다
    up = [(214.0, 10.0), (536.0, 10.0), (536.0, 40.0), (214.0, 40.0)]
    st = dict(base, bands=[(1.4, 3.0)], bay=9.2, skip=2, shutter=0.0, low_h=0.9)
    ev_hall(buf, up, z + 4.6, 0.6, st, rng, z0=z)
    buf.hulls.append(np.array([(x, y, q) for x in (214.0, 536.0) for y in (10.0, 40.0) for q in (z, z + 5.2)]))
    n = 0
    rows = []
    for x in np.arange(232.0, 530.0, 26.0):                 # 공조기 줄
        rows += [(x, 25.0, z + 4.6), (x + 8.0, 62.0, z), (x + 8.0, 98.0, z), (x + 8.0, 130.0, z)]
    for x in np.arange(20.0, 175.0, 30.0):
        rows += [(x, 175.0, z), (x, 215.0, z), (x, 255.0, z)]
    rc = [(x, y, 19.0) for x in np.arange(694.0, 925.0, 34.0) for y in (40.0, 92.0, 146.0, 200.0, 244.0)]
    P.put(buf, "rtu", rows + rc, 0.0, (1.15, 1.15, 1.1), "dfe2e3", hull=True)
    solid = [(x - 9.0, y - 3.2, x + 6.5, y + 3.2) for x, y, _ in rows + rc]
    n += P.solar(buf, [(200.0, 44.0), (556.0, 44.0), (556.0, 144.0), (200.0, 144.0)], z, (1, 0), rng, solid)
    n += P.solar(buf, [(3.0, 152.0), (177.0, 152.0), (177.0, 286.0), (3.0, 286.0)], z, (1, 0), rng, solid)
    n += P.solar(buf, [(674.0, 8.0), (928.0, 8.0), (928.0, 259.0), (674.0, 259.0)], 19.0, (1, 0), rng, solid, aisle=11)
    pads = [(s["x"] - s["w"] / 2 - 1.2, s["y"] - s["d"] / 2 - 2.2, s["x"] + s["w"] / 2 + 1.2, s["y"] + s["d"] / 2 + 0.8) for s in sky]
    n += P.solar(buf, [(1.0, 1.0), (179.0, 1.0), (179.0, 107.0), (1.0, 107.0)], z, (1, 0), rng, pads, pitch=6.0, size=(7.0, 4.0), inset=3.0)
    print("    태양광 판", n)
    _paint_roof(buf, B, 27.0, 0.0, rng, col="dfe2e3")
    for x in np.arange(290.0, 620.0, 40.0):                 # 도장동 지붕의 굵은 덕트
        buf.box(x, 176.0, 27.5, x + 1.8, 268.0, 29.0, "t_metal", T("c9ced1"))
        for y in np.arange(180.0, 268.0, 12.0):
            buf.box(x - 0.15, y, 27.0, x + 1.95, y + 0.3, 29.12, "t_metal", T("8f969a"))
        buf.hulls.append(np.array([(a, b, c) for a in (x, x + 1.8) for b in (176.0, 268.0) for c in (27.0, 29.1)]))
    # 의장 건물(a_building)의 남·서쪽 벽에 덧대는 기둥판과 처마. 문과 도크, 창은 피한다
    top = z + par
    for wall, p0, p1 in (("S", (-0.32, -0.32), (195.0, -0.32)), ("W", (-0.32, 123.0), (-0.32, -0.32))):
        w = P.Wall(buf, p0, p1)
        hole = []
        for o in openings:
            if o["wall"] == wall:
                a = o["pos"] + 0.32 if wall == "S" else 123.0 - o["pos"]
                hole.append((a - o["width"] / 2 - 0.7, a + o["width"] / 2 + 0.7))
        end = 180.6 if wall == "S" else w.len
        for a in np.arange(0.35 if wall == "S" else 14.9, end, 10.0 if wall == "S" else 18.0):
            if not any(lo < a + 0.25 and a - 0.25 < hi for lo, hi in hole):
                w.bar(a - 0.2, a + 0.2, 0.05, top - 0.1, 0.14, "b_iso", T(EV_WALL), top=False)
                w.put("downpipe", a + 0.42, 0.1, 0.02, scale=(1.0, 1.0, top - 1.2), col=EV_TRIM)
                w.put("hopper", a + 0.42, top - 0.95, 0.02, col=EV_TRIM)
        w.quad(-0.3, w.len, top - 0.30, top + 0.12, "t_metal", T(EV_TRIM), 0.32)
        w.shelf(-0.3, w.len, top - 0.30, 0.0, 0.32, "t_metal", T(EV_TRIM), False)
        w.shelf(-0.3, w.len, top + 0.12, -0.42, 0.32, "t_metal", T(EV_TRIM))
    # 3동 서쪽 모서리의 유리 커튼월 (사무동)
    w = P.Wall(buf, (670.2, 62.0), (670.2, 3.5))
    w.bar(0.0, w.len, 1.0, 16.5, 0.9, "b_glass", T("9fb2bd"))
    w.bar(-0.4, w.len + 0.4, 16.5, 17.1, 1.3, "t_metal", T(EV_TRIM))
    w.bar(-0.4, w.len + 0.4, 0.0, 1.0, 1.0, "t_metal", T("8d9397"))
    buf.hulls.append(np.array([(x, y, q) for x in (668.8, 670.2) for y in (3.5, 62.0) for q in (0.0, 17.1)]))


# ---------------------------------------------------------------- 구내 바닥과 시설
def aprons(buf, G, space, polys, clip, extra=(), lines=(), wide=9.0, drop=None):
    """건물 둘레의 콘크리트 판. 도로와 야적장, 다른 건물 자리는 비운다. extra 는 판을 더 까는 자리, lines 는 판 가장자리에 노란 안전선을 긋는 건물."""
    solid = shapely.union_all([q.buffer(0.05) for q in polys])
    ring = shapely.union_all([q.buffer(wide, join_style="mitre", mitre_limit=1.5) for q in polys] + list(extra)).difference(solid)
    ring = ring.difference(clip).difference(space.roads_in(ring))
    tree = shapely.STRtree(space.solid)
    hit = tree.query(ring, predicate="intersects")
    ring = ring.difference(shapely.union_all([space.solid[i].buffer(0.05) for i in hit])).buffer(-0.05).simplify(0.05)
    shapely.prepare(ring)
    x0, y0, x1, y1 = ring.bounds
    step, tris, paint = 10.0, [], []
    band = shapely.union_all([q.buffer(wide - 0.5, join_style="mitre", mitre_limit=1.5) for q in lines])
    band = band.difference(shapely.union_all([q.buffer(wide - 0.65, join_style="mitre", mitre_limit=1.5) for q in lines])).intersection(ring)
    shapely.prepare(band)
    for x in np.arange(x0, x1, step):
        for y in np.arange(y0, y1, step):
            c = box(x, y, x + step, y + step)
            if ring.intersects(c):
                q = [(x, y), (x + step, y), (x + step, y + step), (x, y + step)]
                xs = np.array([a for a, _ in q])
                ys = np.array([b for _, b in q])
                if space.yard_area(xs, ys).any() or (G.L.shore(xs, ys) < 5.0).any():
                    continue
                t = P._tri(ring.intersection(c))
                if len(t):
                    tris.append(t)
                if band.intersects(c):
                    t = P._tri(band.intersection(c))
                    if len(t):
                        paint.append(t)
    if not tris:
        return
    v = np.concatenate(tris).reshape(-1, 2)
    if drop is not None:                                    # 땅의 면이 판 위로 올라오는 자리는 깔지 않는다
        t = v.reshape(-1, 3, 2)
        q = np.concatenate([t.mean(axis=1), (t[:, 0] + t[:, 1]) / 2, (t[:, 1] + t[:, 2]) / 2, (t[:, 0] + t[:, 2]) / 2])
        h = (G.z(v[:, 0], v[:, 1]) + 0.05).reshape(-1, 3)
        h = np.concatenate([h.mean(axis=1), (h[:, 0] + h[:, 1]) / 2, (h[:, 1] + h[:, 2]) / 2, (h[:, 0] + h[:, 2]) / 2])
        v = t[~(drop(q) > h - 0.008).reshape(4, -1).any(axis=0)].reshape(-1, 2)
    buf.add(np.c_[v, G.z(v[:, 0], v[:, 1]) + 0.05], (0, 0, 1), v, np.arange(len(v)).reshape(-1, 3), "g_slab", T("9b9a93"))
    if paint:
        v = np.concatenate(paint).reshape(-1, 2)
        buf.add(np.c_[v, G.z(v[:, 0], v[:, 1]) + 0.066], (0, 0, 1), v, np.arange(len(v)).reshape(-1, 3), "g_slab", T("c9a227"))


def _span(G, poly):
    """자리(다각형) 밑 땅의 가장 낮은 높이와 높은 높이."""
    c = np.asarray(shapely.segmentize(poly.exterior, 1.5).coords)
    z = G.z(c[:, 0], c[:, 1])
    return float(z.min()), float(z.max())


def _plinth(buf, poly, lo, hi):
    """기울어진 땅에 놓는 콘크리트 받침. 윗면이 hi + 0.06 이다."""
    c = P.ccw(np.asarray(poly.exterior.coords)[:-1])
    top = hi + 0.06
    buf.prism(c, lo - 0.15, top, "g_slab", "g_slab", T("9b9a93"), T("a3a29b"))
    buf.hulls.append(np.array([(x, y, z) for x, y in c for z in (lo - 0.15, top)]))
    return top


def yard_works(buf, G, space, polys, rng, rich=True):
    """공장 벽을 따라 놓는 배관 랙, 집진기, 사일로, 구내 투광등, 컨테이너, 소화전, 맨홀."""
    count = dict(rack=0, dust=0, silo=0, container=0, floodlight=0, hydrant=0)
    for poly in polys:
        p = P.ccw(np.asarray(poly.exterior.coords)[:-1])
        for a, b in zip(p, np.roll(p, -1, axis=0)):
            w = P.Wall(buf, a, b)
            if w.len < 26.0:
                continue
            zf = lambda s, d: float(G.z(*w.at(s, 0.0, d)[:2]))
            if rich and w.len > 60.0 and rng.random() < 0.4:        # 배관 랙
                n = int((w.len - 12.0) // 6.0)
                ok = []
                for i in range(n):
                    s = 6.0 + i * 6.0
                    q = oriented(w.at(s, 0, 4.2), w.yaw, -0.4, -1.9, 6.4, 1.9)
                    ok.append(space.free(q, 0.2))
                i = 0
                while i < n:
                    j = i
                    while j < n and ok[j]:
                        j += 1
                    j = min(j, i + 22)
                    hs = [zf(6.0 + k * 6.0, y) for k in range(i, j + 1) for y in (2.8, 5.6)]
                    while j - i >= 5 and np.ptp(hs[:2 * (j - i + 1)]) > 1.3:      # 배관은 수평이라 땅이 많이 기울면 짧게 끊는다
                        j -= 1
                    hs = hs[:2 * (j - i + 1)]
                    if j - i >= 5:
                        z = max(hs)
                        P.put(buf, "rack", [w.at(6.0 + k * 6.0, z, 4.2) for k in range(i, j)], w.yaw, None, "7f9aae")
                        space.take(oriented(w.at(6.0 + i * 6.0, 0, 4.2), w.yaw, -0.4, -1.9, 6.0 * (j - i) + 0.4, 1.9))
                        for k in range(i, j):
                            for y in (2.8, 5.6):
                                q = np.array(w.at(6.0 + k * 6.0, 0.0, y))
                                g = float(G.z(q[0], q[1]))
                                if z - g > 0.03:            # 낮은 땅에서는 다리 밑에 콘크리트 기초를 세운다
                                    c = np.asarray(oriented(q, w.yaw, -0.32, -0.32, 0.32, 0.32).exterior.coords)[:-1]
                                    buf.prism(P.ccw(c), g - 0.2, z + 0.02, "g_slab", "g_slab", T("9b9a93"), T("a3a29b"))
                                buf.hulls.append(np.array([(q[0] + dx, q[1] + dy, dz) for dx in (-0.3, 0.3) for dy in (-0.3, 0.3) for dz in (g, z + 6.4)]))
                        e0, e1 = np.array(w.at(6.0 + i * 6.0, z + 4.5, 2.6)), np.array(w.at(6.0 + j * 6.0, z + 6.4, 5.8))
                        buf.hulls.append(np.array([(*w.at(s, 0, d)[:2], h) for s in (6.0 + i * 6.0, 6.0 + j * 6.0) for d in (2.6, 5.8) for h in (e0[2], e1[2])]))
                        count["rack"] += j - i
                    i = max(j, i + 1) + (12 if j > i else 0)   # 이어 놓지 않고 사이를 둔다
            for s in np.arange(16.0, w.len - 16.0, 34.0):
                r = rng.random()
                if r < (0.12 if rich else 0.04):
                    c = w.at(s, 0, 4.4)
                    q = oriented(c, w.yaw, -3.6, -2.8, 6.8, 1.9)
                    lo, hi = _span(G, q)
                    if space.free(q, 0.4) and hi - lo < 0.8:
                        P.put(buf, "dust", (*c[:2], _plinth(buf, q, lo, hi) if hi - lo > 0.05 else hi), w.yaw, None, "d5dadc", hull=True)
                        space.take(q)
                        count["dust"] += 1
                elif r < (0.21 if rich else 0.08):
                    for k in range(int(rng.integers(2, 4))):
                        c = w.at(s + k * 4.6, 0, 4.0)
                        q = oriented(c, w.yaw, -2.0, -2.4, 2.0, 2.0)
                        lo, hi = _span(G, q)
                        if space.free(q, 0.1) and hi - lo < 0.6:
                            P.put(buf, "silo", (*c[:2], _plinth(buf, q, lo, hi) if hi - lo > 0.05 else hi), w.yaw, None, "e3e6e6", hull=True)
                            space.take(q)
                            count["silo"] += 1
                elif r < (0.36 if rich else 0.14):          # 적재 컨테이너와 팰릿 자리
                    for k in range(int(rng.integers(2, 6))):
                        c = w.at(s + k * 2.9, 0, 6.6)
                        q = oriented(c, w.yaw + 90, -3.2, -1.3, 3.2, 1.3)
                        lo, hi = _span(G, q)
                        if space.free(q, 0.1) and hi - lo < 0.14:
                            z = (lo + hi) / 2 + 0.05
                            for m in range(int(rng.integers(1, 3))):
                                P.put(buf, "container", (*c[:2], z + m * 2.59), w.yaw + 90, None, ["2f5f8f", "8c3b2e", "3f6b52", "b7b9b8", "c98a2b"][rng.integers(0, 5)], hull=True)
                            space.take(q)
                            count["container"] += 1
                elif r < 0.62:
                    c = w.at(s, 0, 7.6)
                    q = oriented(c, w.yaw, -0.5, -0.5, 0.5, 0.5)
                    if space.free(q, 0.6):
                        P.put(buf, "floodlight", (*c[:2], zf(s, 7.6)), w.yaw, None, "ffffff")
                        x, y, z = *c[:2], zf(s, 7.6)
                        buf.hulls.append(np.array([(x + i * 0.35, y + j * 0.35, z + k) for i in (-1, 1) for j in (-1, 1) for k in (0.0, 12.0)]))
                        space.take(q)
                        count["floodlight"] += 1
                elif r < 0.74:
                    c = w.at(s, 0, 2.2)
                    q = oriented(c, w.yaw, -0.3, -0.3, 1.2, 0.3)
                    if space.free(q, 0.2):
                        P.put(buf, "hydrant", (*c[:2], zf(s, 2.2) + 0.05), w.yaw, None, "ffffff", hull=True)
                        space.take(q)
                        count["hydrant"] += 1
    print("    구내 시설", count)


def bays(buf, G, space, polys, rng):
    """공장 벽 앞 마당의 화물 주차선과 세워 둔 트레일러. 빈자리에만 긋는다. 자리와 수는 추정이다."""
    white, count = T("c9cac6"), dict(bay=0, trailer=0)
    for poly in polys:
        p = P.ccw(np.asarray(poly.exterior.coords)[:-1])
        for a, b in zip(p, np.roll(p, -1, axis=0)):
            w = P.Wall(buf, a, b)
            s = 14.0
            while s + 24.0 < w.len:
                n = int(min(rng.integers(6, 13), (w.len - 10.0 - s) // 3.8))
                q = oriented(w.at(s, 0, 11.5), w.yaw, 0.0, -13.0, n * 3.8, 0.0)
                if n < 5 or not space.free(q, 0.6):
                    s += 9.0
                    continue
                for i in range(n + 1):                      # 선은 3.25 m 마다 끊어 땅의 굴곡을 따라간다
                    for d in np.arange(11.5, 24.4, 3.25):
                        c = np.array([w.at(s + i * 3.8 + x, 0, y)[:2] for x, y in ((-0.06, d), (-0.06, d + 3.25), (0.06, d + 3.25), (0.06, d))])
                        c = c if (c[1] - c[0])[0] * (c[2] - c[1])[1] - (c[1] - c[0])[1] * (c[2] - c[1])[0] > 0 else c[::-1]
                        buf.quads([np.c_[c, G.z(c[:, 0], c[:, 1]) + 0.035]], "g_slab", white)
                for i in range(n):
                    x, y = w.at(s + (i + 0.5) * 3.8, 0, 17.4)[:2]
                    if rng.random() < 0.4 and np.ptp(_span(G, oriented((x, y), w.yaw, -1.3, -5.2, 1.3, 5.2))) < 0.14:
                        P.put(buf, "trailer", (x, y, float(G.z(x, y)) + 0.02), w.yaw + 90.0, None, ["e8eaea", "dfe3e4", "c9d3da", "3b6fa3", "e8eaea"][rng.integers(0, 5)], hull=True)
                        count["trailer"] += 1
                space.take(q)
                count["bay"] += n
                s += n * 3.8 + rng.uniform(20.0, 70.0)
    print("    화물 주차선", count)


PIPE_X = (631.4, 670.2)                                     # 배관 다리의 양 끝 (도장동 동쪽 벽, 3동 서쪽 벽)


def grounds(buf, G, space, rng):
    """EV 공장 마당: 서쪽 하역장의 깊은 차양, 화단, 탱크 자리. 준공 사진에 있는 것이고 정확한 자리와 크기는 추정이다. 화단에 심을 나무의 자리를 돌려준다."""
    trees, count = [], dict(canopy=0, bed=0, tank=0, bridge=0)
    steel, white, conc = T("9aa1a6"), T(EV_ROOF), T("a3a29b")
    w = P.Wall(buf, (0.0, 283.0), (0.0, 157.0))             # 1동 서쪽 벽. 바깥은 -X
    for k in range(int(w.len // 12.0)):
        a0, a1 = k * 12.0, (k + 1) * 12.0
        q = oriented(w.at((a0 + a1) / 2, 0, 0.0), w.yaw, -6.0, -9.0, 6.0, -0.3)
        if not space.free(q, 0.0, True):
            continue
        z = float(G.z(*w.at((a0 + a1) / 2, 0, 4.0)[:2]))
        for d0, d1, z0, z1, mat, c in ((0.0, 9.0, 6.6, 6.85, "b_flat", white), (8.8, 9.05, 6.1, 7.1, "b_iso", white)):     # 지붕판과 앞 띠
            v = np.array([(*w.at(s, 0, d)[:2], z + h) for s in (a0, a1) for d in (d0, d1) for h in (z0, z1)])
            for f in ((0, 2, 6, 4), (1, 5, 7, 3), (2, 3, 7, 6), (0, 4, 5, 1), (0, 1, 3, 2), (4, 6, 7, 5)):
                n = np.cross(v[f[1]] - v[f[0]], v[f[2]] - v[f[0]])
                f = f if n @ (v[list(f)].mean(axis=0) - v.mean(axis=0)) > 0 else f[::-1]
                buf.quads([[tuple(v[i]) for i in f]], mat, c)
            buf.hulls.append(v)
        for s in (a0 + 0.3, a1 - 0.3):
            x, y = w.at(s, 0, 8.4)[:2]
            buf.box(x - 0.15, y - 0.15, z - 0.2, x + 0.15, y + 0.15, z + 6.6, "t_metal", steel, hull=True)
        P.put(buf, "dock", [(*w.at(s, 0, 0.1)[:2], z) for s in (a0 + 3.0, a0 + 9.0)], w.yaw)
        space.take(q)
        count["canopy"] += 1
    for x in np.arange(566.0, 664.0, 24.0):                 # 마당 화단: 연석을 두른 잔디. 1동과 3동 사이의 빈터를 훑는다
        for y in np.arange(12.0, 160.0, 44.0):
            q = box(x, y, x + 4.6, y + 22.0)
            if not space.free(q, 1.5):
                continue
            z = float(G.z(x + 2.3, y + 11.0))
            buf.box(x, y, z - 0.3, x + 4.6, y + 22.0, z + 0.16, "g_slab", conc, hull=True)
            buf.box(x + 0.25, y + 0.25, z, x + 4.35, y + 21.75, z + 0.24, "g_soft", T("5f7f3c"))
            space.take(q)
            trees += [(x + 2.3, y + v) for v in (3.5, 11.0, 18.5)]
            count["bed"] += 1
            if count["bed"] >= 9:
                break
    for x, y in ((430.0, 296.0), (520.0, 296.0), (600.0, 296.0), (640.0, 200.0), (640.0, 250.0), (200.0, 160.0)):        # 방류턱을 두른 탱크 넷
        q = box(x, y, x + 24.0, y + 8.0)
        if count["tank"] or not space.free(q, 1.0):
            continue
        z = float(G.z(x + 12.0, y + 4.0))
        for r in ((x, y, x + 24.0, y + 0.25), (x, y + 7.75, x + 24.0, y + 8.0), (x, y, x + 0.25, y + 8.0), (x + 23.75, y, x + 24.0, y + 8.0)):
            buf.box(r[0], r[1], z - 0.3, r[2], r[3], z + 0.9, "g_slab", conc, hull=True)
        P.put(buf, "silo", [(x + 3.4 + 5.7 * i, y + 4.0, z) for i in range(4)], 0.0, None, "e6e8e8", hull=True)
        space.take(q)
        count["tank"] += 4
    for y in np.arange(172.0, 262.0, 6.0):                  # 도장동과 3동을 잇는 배관 다리. 밑으로 7 m 가 비어 차가 지나간다
        x0, x1 = PIPE_X
        legs = np.linspace(x0 + 2.0, x1 - 2.0, max(2, int((x1 - x0) // 16.0) + 1))
        feet = [box(x - 0.5, y - 1.7, x + 0.5, y + 1.7) for x in legs]
        if not all(space.free(q, 0.4) for q in feet):
            continue
        z = float(max(G.z(x, y) for x in legs)) + 7.0
        for x, q in zip(legs, feet):
            for s in (-1.4, 1.4):
                buf.box(x - 0.18, y + s - 0.18, float(G.z(x, y)) - 0.3, x + 0.18, y + s + 0.18, z + 2.2, "t_metal", steel, hull=True)
            space.take(q)
        for s in (-1.4, 1.4):                               # 위아래 현재와 세로재
            for h in (0.0, 2.0):
                buf.box(x0, y + s - 0.12, z + h, x1, y + s + 0.12, z + h + 0.24, "t_metal", steel)
            for x in np.arange(x0 + 2.0, x1 - 1.0, 4.0):
                buf.box(x - 0.07, y + s - 0.07, z + 0.24, x + 0.07, y + s + 0.07, z + 2.0, "t_metal", steel)
        for x in np.arange(x0 + 2.0, x1 - 1.0, 4.0):
            buf.box(x - 0.1, y - 1.4, z, x + 0.1, y + 1.4, z + 0.2, "t_metal", steel)
        for s, r, c in ((-0.95, 0.30, "d9dcdc"), (-0.25, 0.22, "c9a227"), (0.3, 0.18, "5d8fb0"), (0.9, 0.34, "d9dcdc")):     # 배관
            a = np.arange(8) * math.pi / 4
            ring = np.c_[np.cos(a), np.sin(a)]
            for i in range(8):
                p, q = ring[i], ring[(i + 1) % 8]
                buf.quads([[(x0, y + s + r * p[0], z + 0.2 + r + r * p[1]), (x0, y + s + r * q[0], z + 0.2 + r + r * q[1]),
                            (x1, y + s + r * q[0], z + 0.2 + r + r * q[1]), (x1, y + s + r * p[0], z + 0.2 + r + r * p[1])]], "t_metal", T(c))
        buf.hulls.append(np.array([(a, b, c) for a in (x0, x1) for b in (y - 1.6, y + 1.6) for c in (z, z + 2.3)]))
        count["bridge"] += 1
        break
    print("    EV 마당", count)
    return trees


def covers(buf, G, R, road_spec, area, rng):
    """구내와 앞 도로의 맨홀, 빗물받이. 두께가 2 cm 안쪽이라 차와 로봇이 그대로 지나간다."""
    man, drain, yaws = [], [], []
    for w in R.ways:
        spec = road_spec(w)
        if spec is None or w.get("b"):
            continue
        p, _ = K.resample(np.asarray(w["p"])[:, :2], 6.0)
        if len(p) < 6:
            continue
        nl, tg = K.normals(p)
        for i in range(3, len(p) - 3, 6):
            if not (area[0] < p[i][0] < area[2] and area[1] < p[i][1] < area[3]):
                continue
            q = p[i] + nl[i] * rng.uniform(-0.25, 0.25) * spec[1]
            if rng.random() < 0.5:
                man.append(q)
            s = 1 if rng.random() < 0.5 else -1
            drain.append(p[i] + nl[i] * s * (spec[1] / 2 - 0.42))
            yaws.append(math.degrees(math.atan2(tg[i][1], tg[i][0])))
    return man, drain, yaws
