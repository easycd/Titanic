"""도로 전수조사. 끊긴 곳, 겹친 곳, 잘리거나 덮인 곳을 찾는다.

    python Tools/modeling/build.py surroundings --no-preview
    python Tools/check/roads.py [그림을 둘 폴더]

build.py 가 남긴 Intermediate/modeling/roads.pkl (도로 띠와 노면 삼각형) 과 assets.pkl (나머지 모델) 을 읽는다.
그림 폴더를 주면 위에서 내려다본 그림(전체와 문제 자리)을 텍스처를 입혀 그린다.

  겹침   같은 높이에 노면이 둘 있다. 화면에서 두 면이 번갈아 보인다 (쌍마다 0.05 m2 이상, 다리가 낀 쌍은 높이 차 0.3 m 안)
  빈틈   띠가 있어야 할 자리에 노면이 없다 (잘려 나간 곳)
  틈     노면 사이에 0.8 m 보다 좁은 틈이 끼어 있다
  끊김   지도에서 이어진 길인데 끝이 다른 길의 노면에 닿지 않는다
  단차   맞닿은 두 길의 높이가 0.08 m 넘게 다르다
  덮임   땅이나 다른 바닥이 노면 위로 올라와 있다
  뜸     다리가 아닌데 노면이 땅에서 8 m 넘게 떠 있다 (2.5 m 부터는 참고로 적는다)
  건물   길이 건물 윤곽 안을 지난다
  깎임   길이 60 m 넘는 구간에 걸쳐 폭의 90% 미만만 남았다
  벼랑   찻길 면이 벽처럼 서 있다 (면 안에서 100% 넘는 기울기로 0.3 m 넘게 떨어진다. 다리는 빼고, 부지에서 1.5 km 밖은 참고)
  보도   보도가 제 찻길보다 낮거나 0.8 m 넘게 높다

문제로 세지 않는 것은 '참고'로 따로 적는다 (docs/road-model.md).
"""
import os
import pickle
import sys
from collections import defaultdict

import numpy as np
import shapely
from scipy.spatial import cKDTree
from shapely.strtree import STRtree

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.abspath(os.path.join(HERE, "..", ".."))
sys.path.insert(0, os.path.join(HERE, "..", "modeling"))
sys.path.insert(0, os.path.join(HERE, "..", "layout"))

import materials
import roadkit
import siteland as SL

ROAD_CLASS = {"trunk", "primary", "secondary", "tertiary", "unclassified", "motorway", "residential", "living_street", "service", "road"}
COVER, FLOAT = 0.5, 0.6                                     # 노면 위로 이 높이 안에 올라온 바닥은 덮임, 땅에서 이보다 뜨면 뜬 자리로 본다
BANK = 2.5                                                  # 이보다 높은 찻길 옆면(둑)은 참고로 적는다
SLIVER = 0.05                                               # 두 길이 겹친 넓이가 이보다 작으면 넘어간다 (m2)
BANK_MAX = 8.0                                              # 이보다 높으면 문제
NEAR = 1500.0                                               # 부지에서 이 거리 안의 길은 뜸과 건물 통과도 문제로 센다


def site_dist(x, y):
    """EV 공장 부지에서 떨어진 거리 (a_site.site_dist 와 같다)."""
    return np.hypot(np.maximum(np.maximum(-100.0 - x, x - 1050.0), 0), np.maximum(np.maximum(-150.0 - y, y - 320.0), 0))


def bary(tri, pts):
    """삼각형 (n, 3, 3) 과 점 (n, 2): 안에 있는지와 그 자리의 높이."""
    a, b, c = tri[:, 0], tri[:, 1], tri[:, 2]
    d = (b[:, 1] - c[:, 1]) * (a[:, 0] - c[:, 0]) + (c[:, 0] - b[:, 0]) * (a[:, 1] - c[:, 1])
    d = np.where(np.abs(d) < 1e-12, 1e-12, d)
    w0 = ((b[:, 1] - c[:, 1]) * (pts[:, 0] - c[:, 0]) + (c[:, 0] - b[:, 0]) * (pts[:, 1] - c[:, 1])) / d
    w1 = ((c[:, 1] - a[:, 1]) * (pts[:, 0] - c[:, 0]) + (a[:, 0] - c[:, 0]) * (pts[:, 1] - c[:, 1])) / d
    w2 = 1 - w0 - w1
    return (w0 > -1e-6) & (w1 > -1e-6) & (w2 > -1e-6), w0 * a[:, 2] + w1 * b[:, 2] + w2 * c[:, 2]


def nearest(tri, pts):
    """삼각형 (n, 3, 3) 에서 점 (n, 2) 에 가장 가까운 자리의 높이."""
    return roadkit._lean(tri, pts)


def plane(tri, pts):
    """삼각형 (n, 3, 3) 의 평면이 점 (n, 2) 에서 갖는 높이."""
    return bary(tri, pts)[1]


class Check:
    def __init__(self):
        with open(os.path.join(ROOT, "Intermediate", "modeling", "roads.pkl"), "rb") as f:
            R = pickle.load(f)
        self.strips, self.tris, self.uvs = R["strips"], R["tris"], R["uvs"]
        self.tri_strip, self.tri_quad, self.extra = R["tri_strip"], R["tri_quad"], R["extra"]
        self.kind = np.array([s["kind"] for s in self.strips])
        self.way = np.array([s["way"] for s in self.strips])
        self.poly = shapely.polygons(self.tris[:, [0, 1, 2, 0], :2])
        self.tree = STRtree(self.poly)
        self.zmean = self.tris[:, :, 2].mean(axis=1)
        self.found = defaultdict(list)                              # 종류 → [(x, y, 설명)]
        self.notes = defaultdict(list)

    def hit(self, pts, z, kinds=("road", "walk", "fill"), own=None):
        """점마다 그 자리를 덮는 노면 삼각형 (점 번호, 삼각형 번호, 높이). 높이가 1 m 안인 것만."""
        i, t = self.tree.query(shapely.points(pts), predicate="intersects")
        ok = np.isin(self.kind[self.tri_strip[t]], kinds)
        i, t = i[ok], t[ok]
        inside, h = bary(self.tris[t], pts[i])
        ok = np.abs(h - z[i]) < roadkit.Z_NEAR
        if own is not None:                                         # 다리가 아닌 길끼리는 높이가 달라도 같은 자리의 노면이다
            lift = np.array([bool(st["info"].get("lift")) for st in self.strips])
            ok |= ~lift[self.tri_strip[t]] & ~lift[own[i]]
            ok |= np.abs(h - z[i]) < roadkit.Z_CLEAR + 1.0          # 다리가 내려앉는 자리: 다리 면이 3 m 안팎에 있으면 그 자리는 덮인 것이다
        ok &= inside
        return i[ok], t[ok], h[ok]

    # ------------------------------------------------------------ 겹침
    def overlap(self):
        a, b = self.tree.query(self.poly, predicate="intersects")
        a, b = a[a < b], b[a < b]
        both = shapely.intersection(self.poly[a], self.poly[b])
        area = shapely.area(both)
        m = area > 1e-3
        a, b, area, both = a[m], b[m], area[m], both[m]
        at = shapely.get_coordinates(shapely.point_on_surface(both))
        lift = np.array([bool(st["info"].get("lift")) for st in self.strips])[self.tri_strip]    # 다리가 낀 쌍만 높이를 따진다
        m = ~(lift[a] | lift[b]) | (np.abs(plane(self.tris[a], at) - plane(self.tris[b], at)) < roadkit.Z_SAME)     # 다리가 낀 쌍은 높이가 같아야 번갈아 보인다
        a, b, area = a[m], b[m], area[m]
        groups = defaultdict(lambda: [0.0, None])
        for i, j, ar in zip(a, b, area):
            g = groups[tuple(sorted((int(self.tri_strip[i]), int(self.tri_strip[j]))))]
            g[0] += ar
            g[1] = self.tris[i][:, :2].mean(axis=0)
        for (s0, s1), (ar, at) in groups.items():
            if ar >= SLIVER:                                        # 가장자리가 맞닿은 자리의 계산 오차(손바닥보다 작다)는 보이지 않는다
                self.found["겹침"].append((*at, f"{self.name(s0)} / {self.name(s1)} {ar:.2f} m2"))

    # ------------------------------------------------------------ 빈틈, 단차
    def coverage(self):
        pts, zs, own = [], [], []
        for k, st in enumerate(self.strips):
            l, r, z = st["left"], st["right"], st["z"]
            for t in (0.04, 0.5, 0.96):                             # 네모 안쪽의 점만 본다 (모서리 위의 점은 판정이 흔들린다)
                lt, rt, zt = l[:-1] + (l[1:] - l[:-1]) * t, r[:-1] + (r[1:] - r[:-1]) * t, z[:-1] + (z[1:] - z[:-1]) * t
                for f in (0.06, 0.5, 0.94):
                    pts.append(lt + (rt - lt) * f)
                    zs.append(zt)
                    own.append(np.full(len(zt), k))
        pts, zs, own = np.vstack(pts), np.concatenate(zs), np.concatenate(own)
        inside = np.zeros(len(pts), bool)                           # 건물 안은 길을 벽에서 끊은 자리다
        inside[STRtree(self.blocks()).query(shapely.points(pts), predicate="intersects")[0]] = True
        lift = np.array([bool(st["info"].get("lift")) or st["info"].get("c") == "transfer" for st in self.strips])
        keep = ~inside | lift[own]
        pts, zs, own = pts[keep], zs[keep], own[keep]
        i, _, _ = self.hit(pts, zs, own=own)
        covered = np.zeros(len(pts), bool)
        covered[i] = True
        miss = np.flatnonzero(~covered)                             # 면 사이의 실틈(1 cm 안)에 떨어진 점은 덮인 것으로 본다
        j, t = self.tree.query(shapely.points(pts[miss]), predicate="dwithin", distance=0.01)
        covered[miss[j[np.abs(self.zmean[t] - zs[miss[j]]) < 3.0]]] = True
        for q in np.flatnonzero(~covered):
            self.found["빈틈"].append((*pts[q], self.name(own[q])))

    # ------------------------------------------------------------ 단차
    def seams(self, tol=0.08):
        """찻길의 꼭짓점이 다른 찻길의 면에 닿는 자리에서 두 면의 높이 차. 실제로 보이는 턱이다."""
        road = np.flatnonzero(self.kind[self.tri_strip] == "road")
        v = self.tris[road].reshape(-1, 3)
        vs = np.repeat(self.tri_strip[road], 3)
        key = np.unique(np.c_[np.round(v, 3), vs], axis=0, return_index=True)[1]
        v, vs = v[key], vs[key]
        i, t = self.tree.query(shapely.points(v[:, :2]), predicate="dwithin", distance=0.03)
        m = (self.tri_strip[t] != vs[i]) & (self.kind[self.tri_strip[t]] == "road")
        i, t = i[m], t[m]
        d = np.abs(nearest(self.tris[t], v[i, :2]) - v[i, 2])
        lift = np.array([bool(st["info"].get("lift")) for st in self.strips])
        pair = lift[self.tri_strip[t]] | lift[vs[i]]
        m = (d > tol) & (d < np.where(pair, roadkit.Z_NEAR, 4.0))
        worst, other = {}, dict(zip(i[m], self.tri_strip[t[m]]))
        for q, dd in zip(i[m], d[m]):
            k = (int(vs[q]), int(v[q, 0] // 20), int(v[q, 1] // 20))
            if dd > worst.get(k, (0.0,))[0]:
                worst[k] = (dd, q)
        for (k, _, _), (dd, q) in worst.items():
            self.found["단차"].append((*v[q, :2], f"{self.name(k)} / {self.name(other[q])} {dd:.2f} m"))

    # ------------------------------------------------------------ 틈
    def slivers(self, tile=250.0, r=0.4):
        """노면 사이에 낀 좁은 틈. 노면을 r 만큼 부풀렸다 줄이면 메워지는 자리 가운데 넓이가 있는 것."""
        road = np.flatnonzero(np.isin(self.kind[self.tri_strip], ("road", "fill")))
        lo = self.tris[road][:, :, :2].min(axis=(0, 1))
        cen = self.tris[road][:, :, :2].mean(axis=1)
        cell = np.floor((cen - lo) / tile).astype(int)
        for cx, cy in np.unique(cell, axis=0):
            box = shapely.box(lo[0] + cx * tile, lo[1] + cy * tile, lo[0] + (cx + 1) * tile, lo[1] + (cy + 1) * tile)
            t = self.tree.query(box.buffer(5.0), predicate="intersects")
            t = t[np.isin(self.kind[self.tri_strip[t]], ("road", "fill"))]
            u = shapely.union_all(shapely.buffer(self.poly[t], 0.002, join_style="mitre"))
            gap = shapely.difference(shapely.buffer(shapely.buffer(u, r, join_style="round"), -r, join_style="mitre"), u)
            edge = shapely.buffer(shapely.buffer(u, r, join_style="round"), -r, join_style="mitre").boundary
            for g in shapely.get_parts(gap):
                if g.area > 0.05 and box.contains(g.representative_point()) and not shapely.dwithin(g, edge, 0.03):   # 갈라지는 길 사이의 뾰족한 끝은 틈이 아니다
                    at = g.representative_point()
                    near = self.tree.query(at.buffer(1.0), predicate="intersects")
                    z = self.zmean[near]
                    if len(z) and z.max() - z.min() < roadkit.Z_NEAR:     # 다리 밑처럼 높이가 다른 면 사이는 틈이 아니다
                        self.found["틈"].append((at.x, at.y, f"{g.area:.2f} m2"))

    # ------------------------------------------------------------ 끊김
    def ends(self):
        drawn = set(self.extra["drawn"])
        for k, st in enumerate(self.strips):
            if st["kind"] != "road":
                continue
            for e, on in enumerate(st["info"]["ends"]):
                if not on:
                    continue
                i = 0 if e == 0 else -1
                if st["info"]["out"][e]:                            # 교차로 안으로 내민 끝: 끝 네모에 다른 길의 노면이 맞닿아 있어야 한다 (좁은 틈은 slivers 가 본다)
                    j = 1 if e == 0 else -2
                    box = shapely.Polygon([st["left"][i], st["left"][j], st["right"][j], st["right"][i]])
                    t = self.tree.query(box if box.is_valid else box.buffer(0), predicate="dwithin", distance=0.05)
                    t = t[(self.way[self.tri_strip[t]] != st["way"]) & np.isin(self.kind[self.tri_strip[t]], ("road", "fill"))]
                    far = np.array([roadkit.Z_NEAR if st["info"].get("lift") or self.strips[o]["info"].get("lift") else 4.0 for o in self.tri_strip[t]])
                    node = st["info"]["nodes"][e] if st["info"]["nodes"] else None
                    if not (np.abs(self.zmean[t] - st["z"][i]) < far).any() and any(o in drawn for o, _ in self.extra["touch"].get(node, []) if o != st["way"]):
                        self.found["끊김"].append((*st["p"][i], f"{self.name(k)} 끝에 맞닿은 노면이 없음"))
                    continue
                l, r = st["left"][i], st["right"][i]
                out = st["p"][i] - st["p"][1 if e == 0 else -2]
                out = out / max(np.hypot(*out), 1e-9) * 0.15
                pts = np.array([l + (r - l) * f + out for f in (0.45, 0.5, 0.55)])    # 폭이 다른 길과 이어질 수 있어 가운데만 본다
                hit, _, _ = self.hit(pts, np.full(len(pts), st["z"][i]), kinds=("road", "fill"))
                if len(np.unique(hit)) == len(pts):
                    continue
                at = st["p"][i]
                node = st["info"]["nodes"][e] if st["info"]["nodes"] else None
                others = [(j, c) for j, c in self.extra["touch"].get(node, []) if j != st["way"]] if node else []
                if any(j in drawn for j, _ in others):
                    cut = any(o["kind"] == "road" and o["way"] in {j for j, _ in others} and not on2 and np.hypot(*(o["p"][0 if e2 == 0 else -1] - at)) < 60.0
                              for o in self.strips for e2, on2 in enumerate(o["info"].get("ends", ())))
                    if cut:                                         # 이어진 길이 이 앞에서 끊겨 있다 (굴 어귀의 벼랑, 건물, 자료의 가장자리)
                        self.notes["이어진 길을 벼랑이나 건물 앞에서 끊음"].append((*at, self.name(k)))
                        continue
                    self.found["끊김"].append((*at, f"{self.name(k)} 끝이 이어진 길에 닿지 않음 ({len(np.unique(hit))}/3)"))
                elif any(c.replace("_link", "") in ROAD_CLASS for _, c in others):
                    self.notes["먼 곳이라 이어진 길을 그리지 않음" if st["info"]["d"] > NEAR else "이어진 길을 그리지 않음"].append((*at, self.name(k)))
                elif node is None and 0 < len(np.unique(hit)) < len(pts):
                    self.found["끊김"].append((*at, f"{self.name(k)} 끝이 반만 닿음 ({len(np.unique(hit))}/3)"))

    # ------------------------------------------------------------ 덮임, 뜸
    def cover(self):
        with open(os.path.join(ROOT, "Intermediate", "modeling", "assets.pkl"), "rb") as f:
            asset = pickle.load(f)["surroundings"]
        c = self.tris.mean(axis=1)
        pts = np.vstack([c] + [c + (self.tris[:, k] - c) * 0.9 for k in range(3)])
        own = np.tile(self.tri_strip, 4)
        tree = cKDTree(pts[:, :2])
        gap = np.full(len(pts), np.inf)                             # 노면 아래 가장 가까운 땅까지
        for part in asset.parts:
            m = part.mesh
            if not len(m.tri):
                continue
            mats = np.asarray(m.mat)
            keep = np.ones(len(m.tri), bool)
            if part.name == "roads":
                keep = ~np.char.startswith(mats, "road_") & ~np.char.startswith(mats, "walk_")
            if part.name in ("green", "cars"):                      # 나무와 차는 노면이 아니다
                continue
            v = m.v[m.tri[keep]]
            mats = mats[keep]
            n = np.cross(v[:, 1] - v[:, 0], v[:, 2] - v[:, 0])
            up = n[:, 2] > 0.5 * np.maximum(np.linalg.norm(n, axis=1), 1e-12)
            v, mats = v[up], mats[up]
            cen = v[:, :, :2].mean(axis=1)
            rad = np.linalg.norm(v[:, :, :2] - cen[:, None], axis=2).max(axis=1)
            for t, near in enumerate(tree.query_ball_point(cen, rad)):
                if not near:
                    continue
                near = np.asarray(near)
                inside, h = bary(np.repeat(v[t][None], len(near), axis=0), pts[near, :2])
                near, dz = near[inside], (h - pts[near, 2])[inside]
                if part.name == "land":
                    np.minimum.at(gap, near[dz <= 0.003], -dz[dz <= 0.003])
                for q in near[(dz > 0.003) & (dz < COVER)]:
                    self.cov.setdefault((part.name, mats[t], int(own[q])), []).append((*pts[q, :2], float(h[inside][near == q][0] - pts[q, 2])))
        for (part, mat, k), hits in self.cov.items():
            worst = max(hits, key=lambda q: q[2])
            note = {"yard": "야적장·부두 바닥 밑으로 지나감", "port": "야적장·부두 바닥 밑으로 지나감",     # 제 바닥과 선적 비탈을 그 위에 따로 그린다
                    "works": "울산대교가 내려앉는 자리의 상판 밑으로 지나감"}.get(part)
            if part == "covers" and worst[2] <= 0.04:           # 맨홀과 배수구 뚜껑은 노면에 놓인 것이다. 떠 있는 것만 문제로 센다
                note = "맨홀과 배수구 뚜껑이 놓임"
            (self.notes[note] if note else self.found["덮임"]).append(
                (worst[0], worst[1], f"{self.name(k)} 위에 {part}:{mat} {worst[2] * 100:.1f} cm ({len(hits)}곳)"))
        seen = set()
        for q in np.flatnonzero(np.isfinite(gap) & (gap > FLOAT)):
            st = self.strips[own[q]]
            d = float(site_dist(*pts[q, :2]))
            if not st["info"].get("lift") and own[q] not in seen and st["kind"] == "road" and gap[q] > BANK:        # 뜬 가장자리는 옆면(둑)이 막는다. 그 둑이 터무니없이 높으면 문제
                seen.add(own[q])
                note = "땅이 꺼진 자리를 둑으로 받침" if d < NEAR else "먼 곳의 비탈에서 노면 한쪽이 뜸"
                (self.found["뜸"] if gap[q] > BANK_MAX else self.notes[note]).append((*pts[q, :2], f"{self.name(own[q])} {gap[q]:.2f} m"))

    # ------------------------------------------------------------ 건물
    def blocks(self):
        if not hasattr(self, "_blocks"):
            data = SL.load()
            polys = [shapely.Polygon(b["p"]) for b in data["buildings"] if len(b["p"]) >= 3 and b["k"] != "roof"]   # 기둥 위의 지붕 밑은 지나갈 수 있다
            polys = [p if p.is_valid else p.buffer(0) for p in polys]
            self._blocks = [p for p in polys if p.area >= 12.0]     # 이보다 작은 건물은 그리지 않는다
        return self._blocks

    def buildings(self):
        polys = self.blocks()
        tree = STRtree(polys)
        road = np.flatnonzero(self.kind[self.tri_strip] == "road")
        a, b = tree.query(self.poly[road], predicate="intersects")
        area = shapely.area(shapely.intersection(self.poly[road[a]], np.asarray(polys, object)[b]))
        groups = defaultdict(lambda: [0.0, None])
        for i, ar in zip(road[a], area):
            if self.strips[self.tri_strip[i]]["info"].get("lift"):
                continue
            g = groups[int(self.tri_strip[i])]
            g[0] += ar
            g[1] = self.tris[i][:, :2].mean(axis=0)
        for k, (ar, at) in groups.items():
            if ar > 1.0:
                near = float(site_dist(*at)) < NEAR
                (self.found["건물"] if near else self.notes["먼 곳의 지도에서 길이 건물 윤곽을 지남"]).append((*at, f"{self.name(k)} 건물 안 {ar:.1f} m2"))

    # ------------------------------------------------------------ 깎임
    def shaved(self):
        d = self.tris[:, 1:, :2] - self.tris[:, :1, :2]
        area = 0.5 * np.abs(d[:, 0, 0] * d[:, 1, 1] - d[:, 0, 1] * d[:, 1, 0])
        for k, st in enumerate(self.strips):
            if st["kind"] != "road":
                continue
            n = len(st["p"]) - 1
            m = self.tri_strip == k
            left = np.bincount(self.tri_quad[m], area[m], minlength=n)
            l, r = st["left"], st["right"]
            full = 0.5 * np.abs((r[1:, 0] - l[:-1, 0]) * (l[1:, 1] - r[:-1, 1]) - (l[1:, 0] - r[:-1, 0]) * (r[1:, 1] - l[:-1, 1]))
            ratio = left / np.maximum(full, 1e-9)
            part = ratio < 0.90
            hf = np.abs(st["half"] - st["width"] / 2).max(axis=1) > 0.01     # 나란한 길과 폭을 나눠 가졌거나 넓혀 붙인 곳은 깎인 것이 아니다
            part &= ~(hf[:-1] | hf[1:])
            run = 0
            for i in range(n + 1):
                if i < n and part[i]:
                    run += 1
                    continue
                length = float(st["s"][i] - st["s"][i - run]) if run else 0.0
                if run >= 3 and length > 60.0 and i - run > 1 and i < n - 1:      # 끝에서 다른 길과 합쳐지며 깎이는 것은 정상이다
                    j = i - run // 2
                    if self.merging(k, st["p"][j]):
                        run = 0
                        continue
                    if any(o["info"].get("c") == "transfer" and len(o["p"]) > 1 and shapely.LineString(o["p"]).distance(shapely.Point(st["p"][j])) < o["width"] / 2 for o in self.strips):
                        self.notes["완성차 도로에 덮임"].append((*st["p"][j], f"{self.name(k)} {length:.0f} m"))
                        run = 0
                        continue
                    if self.walled(st, range(i - run, i)):
                        self.notes["건물 벽에 붙어 폭이 줄어듦"].append((*st["p"][j], f"{self.name(k)} {length:.0f} m"))
                        run = 0
                        continue
                    self.found["깎임"].append((*st["p"][j], f"{self.name(k)} {length:.0f} m 에 걸쳐 남은 폭 {ratio[i - run:i].mean() * 100:.0f}%"))
                run = 0

    # ------------------------------------------------------------ 벼랑
    def cliffs(self):
        """찻길 면이 벽처럼 선 자리. 맞닿은 면끼리는 이어져 있어 단차로는 잡히지 않는다."""
        road = np.flatnonzero((self.kind[self.tri_strip] == "road") & ~np.array([bool(st["info"].get("lift")) for st in self.strips])[self.tri_strip])
        T = self.tris[road]
        drop = np.zeros(len(T))                                     # 꼭짓점에서 맞은편 변으로 내린 수선을 따라 0.3 m 넘게, 100% 넘는 기울기로 떨어지는가
        for k in range(3):                                          # (가는 조각이 가파른 길의 가장자리를 따라 누운 것은 벼랑이 아니다. 면의 기울기만 보면 그것도 걸린다)
            c, a, b = T[:, k], T[:, (k + 1) % 3], T[:, (k + 2) % 3]
            e = b[:, :2] - a[:, :2]
            t = np.clip(((c[:, :2] - a[:, :2]) * e).sum(axis=1) / np.maximum((e * e).sum(axis=1), 1e-18), 0.0, 1.0)
            run = np.linalg.norm(a[:, :2] + e * t[:, None] - c[:, :2], axis=1)
            dz = np.abs(c[:, 2] - a[:, 2] - (b[:, 2] - a[:, 2]) * t)
            drop = np.maximum(drop, np.where((dz > 0.3) & (dz > run) & (run > 0.02), dz, 0.0))
        n = np.cross(T[:, 1] - T[:, 0], T[:, 2] - T[:, 0])
        worst = {}
        for q in np.flatnonzero((drop > 0) & (np.abs(n[:, 2]) > 0.1)):
            at = T[q].mean(axis=0)
            key = (int(self.tri_strip[road[q]]), int(at[0] // 20), int(at[1] // 20))
            if drop[q] > worst.get(key, (0.0,))[0]:
                worst[key] = (drop[q], at)
        for (k, _, _), (dz, at) in worst.items():
            near = float(site_dist(at[0], at[1])) < NEAR
            (self.found["벼랑"] if near else self.notes["먼 곳의 가파른 노면"]).append((at[0], at[1], f"{self.name(k)} {dz:.2f} m"))

    # ------------------------------------------------------------ 보도
    def walks(self):
        """보도의 찻길 쪽 가장자리와 그 옆 찻길(같은 길)의 높이 차."""
        pts, zs, own = [], [], []
        for k, st in enumerate(self.strips):
            if st["kind"] != "walk":
                continue
            a, b = (st["right"], st["left"]) if st["mat"] == "walk_r" else (st["left"], st["right"])    # a 가 찻길 쪽
            u = (a - b) / np.maximum(np.linalg.norm(a - b, axis=1), 1e-9)[:, None]
            pts += [a - u * 0.1, a + u * 0.35]                      # 보도 안쪽 0.1 m, 찻길 안쪽 0.35 m
            own += [np.full(len(a), k)] * 2
            zs += [np.zeros(len(a)), np.ones(len(a))]
        if not pts:
            return
        pts, own, side = np.vstack(pts), np.concatenate(own), np.concatenate(zs).astype(bool)
        i, t = self.tree.query(shapely.points(pts), predicate="intersects")
        ok = np.where(side[i], (self.kind[self.tri_strip[t]] == "road") & (self.way[self.tri_strip[t]] == self.way[own[i]]), self.tri_strip[t] == own[i])
        i, t = i[ok], t[ok]
        inside, h = bary(self.tris[t], pts[i])
        z = np.full(len(pts), np.nan)
        z[i[inside]] = h[inside]
        worst = {}
        for k in np.unique(own):
            m = np.flatnonzero(own == k)
            w, r = m[:len(m) // 2], m[len(m) // 2:]
            d = z[w] - z[r]
            for j in np.flatnonzero((d < -0.02) | (d > 0.8)):
                key = (int(k), int(pts[w[j], 0] // 20), int(pts[w[j], 1] // 20))
                if abs(d[j]) > abs(worst.get(key, (0.0,))[0]):
                    worst[key] = (d[j], pts[w[j]])
        for (k, _, _), (d, at) in worst.items():
            self.found["보도"].append((at[0], at[1], f"{self.name(k)} 찻길보다 {d:+.2f} m"))

    def walled(self, st, quads):
        """띠의 네모들에서 가장자리 쪽이 건물 안에 들어가 있는가 (벽에서 끊은 자리)."""
        l, r = st["left"], st["right"]
        pts = np.array([(l[i] + l[i + 1]) / 2 + ((r[i] + r[i + 1]) / 2 - (l[i] + l[i + 1]) / 2) * f for i in quads for f in (0.03, 0.97)])
        hit = STRtree(self.blocks()).query(shapely.points(pts), predicate="intersects")[0]
        return len(np.unique(hit // 2)) >= 0.3 * len(quads)

    def merging(self, k, at):
        """띠 k 가 at 에서, 끝이 이어진 다른 길과 나란히 포개져 있는가 (갈라지거나 합쳐지는 상·하행)."""
        st = self.strips[k]
        for o in self.strips:
            if o["kind"] != "road" or o["way"] == st["way"] or len(o["p"]) < 2:
                continue
            if o["way"] in st["info"].get("joins", ()) or st["way"] in o["info"].get("joins", ()):
                if shapely.LineString(o["p"]).distance(shapely.Point(at)) < (st["width"] + o["width"]) / 2:
                    return True
        return False

    def name(self, k):
        st = self.strips[int(k)]
        return f"{'보도' if st['kind'] == 'walk' else '길'} {st['way']}({st['info'].get('c', st['mat'])}, {st['mat']})"

    def run(self):
        self.cov = {}
        for f in (self.overlap, self.coverage, self.seams, self.slivers, self.ends, self.cover, self.buildings, self.shaved, self.cliffs, self.walks):
            f()
        total = 0
        for kind in ("겹침", "빈틈", "틈", "끊김", "단차", "덮임", "뜸", "건물", "깎임", "벼랑", "보도"):
            rows = self.found[kind]
            total += len(rows)
            print(f"{kind}: {len(rows)}건")
            for x, y, text in rows[:40]:
                print(f"    ({x:8.1f}, {y:8.1f})  {text}")
            if len(rows) > 40:
                print(f"    ... 그 밖에 {len(rows) - 40}건")
        for kind, rows in self.notes.items():
            print(f"참고 - {kind}: {len(rows)}곳")
        road = self.kind == "road"
        print(f"도로 전수조사: 길 {len(set(self.way[road]))}개, 띠 {int(road.sum())}개, 보도 {int((self.kind == 'walk').sum())}개, 노면 삼각형 {len(self.tris)}개, 문제 {total}건")
        return total

    # ------------------------------------------------------------ 그림
    def draw(self, box, scale, path, marks=()):
        """box (x0, y0, x1, y1) 를 1 m 에 scale 화소로 위에서 내려다본 그림. 북쪽(+y)이 위다."""
        from PIL import Image, ImageDraw
        if not hasattr(self, "atlas"):
            self.atlas = np.asarray(Image.open(os.path.join(ROOT, "SourceArt", "Road", "RoadAtlas.png")).convert("RGB"))
            data = SL.load()
            self.bld = [np.asarray(b["p"], float) for b in data["buildings"] if len(b["p"]) >= 3]
        x0, y0, x1, y1 = box
        W, H = int((x1 - x0) * scale), int((y1 - y0) * scale)
        img = Image.new("RGB", (W, H), (92, 104, 78))
        dr = ImageDraw.Draw(img)
        for b in self.bld:
            if b[:, 0].max() > x0 and b[:, 0].min() < x1 and b[:, 1].max() > y0 and b[:, 1].min() < y1:
                dr.polygon([((x - x0) * scale, (y1 - y) * scale) for x, y in b], fill=(150, 146, 140), outline=(110, 106, 100))
        im = np.asarray(img).copy()
        lo, hi = self.tris[:, :, :2].min(axis=1), self.tris[:, :, :2].max(axis=1)
        sel = np.flatnonzero((hi[:, 0] > x0) & (lo[:, 0] < x1) & (hi[:, 1] > y0) & (lo[:, 1] < y1))
        ah, aw = self.atlas.shape[:2]
        for t in sel[np.argsort(self.zmean[sel])]:
            detail = materials.DETAIL[self.strips[self.tri_strip[t]]["mat"]]
            px = (self.tris[t, :, 0] - x0) * scale
            py = (y1 - self.tris[t, :, 1]) * scale
            c0, c1 = max(int(px.min()), 0), min(int(px.max()) + 1, W)
            r0, r1 = max(int(py.min()), 0), min(int(py.max()) + 1, H)
            if c0 >= c1 or r0 >= r1:
                continue
            gx, gy = np.meshgrid(np.arange(c0, c1) + 0.5, np.arange(r0, r1) + 0.5)
            d = (py[1] - py[2]) * (px[0] - px[2]) + (px[2] - px[1]) * (py[0] - py[2])
            if abs(d) < 1e-12:
                continue
            w0 = ((py[1] - py[2]) * (gx - px[2]) + (px[2] - px[1]) * (gy - py[2])) / d
            w1 = ((py[2] - py[0]) * (gx - px[2]) + (px[0] - px[2]) * (gy - py[2])) / d
            w2 = 1 - w0 - w1
            m = (w0 >= -1e-4) & (w1 >= -1e-4) & (w2 >= -1e-4)
            uv = self.uvs[t]
            ua, va = roadkit.atlas_uv(detail, w0 * uv[0, 0] + w1 * uv[1, 0] + w2 * uv[2, 0], w0 * uv[0, 1] + w1 * uv[1, 1] + w2 * uv[2, 1])
            tex = self.atlas[np.clip((va * ah).astype(int), 0, ah - 1), np.clip((ua * aw).astype(int), 0, aw - 1)]
            im[r0:r1, c0:c1][m] = tex[m]
        img = Image.fromarray(im)
        dr = ImageDraw.Draw(img)
        for x, y, *_ in marks:
            cx, cy = (x - x0) * scale, (y1 - y) * scale
            r = max(6, int(4 * scale))
            dr.ellipse([cx - r, cy - r, cx + r, cy + r], outline=(255, 40, 40), width=2)
        img.save(path)


if __name__ == "__main__":
    c = Check()
    bad = c.run()
    import json
    with open(os.path.join(ROOT, "Intermediate", "modeling", "roads_check.json"), "w", encoding="utf-8") as f:
        json.dump({k: [(float(x), float(y), t) for x, y, t in v] for k, v in c.found.items()}, f, ensure_ascii=False)
    if len(sys.argv) > 1:
        out = sys.argv[1]
        os.makedirs(out, exist_ok=True)
        marks = [m for rows in c.found.values() for m in rows]
        c.draw((-700.0, -700.0, 1700.0, 800.0), 1.0, os.path.join(out, "overview.png"), marks)
        c.draw((-150.0, -150.0, 450.0, 250.0), 4.0, os.path.join(out, "site.png"), marks)
        for n, (x, y, *_) in enumerate(marks[:24]):
            c.draw((x - 40.0, y - 30.0, x + 40.0, y + 30.0), 12.0, os.path.join(out, f"issue_{n:02d}.png"), [(x, y)])
    sys.exit(1 if bad else 0)
