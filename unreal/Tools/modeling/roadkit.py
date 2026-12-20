"""도로와 보도의 노면.

모양은 Sketchfab 의 'Road Complete' (AqibGulzar_41, CC BY 4.0) 에서 왔다. 그 모델의 직선 조각 단면(보도, 연석, 아스팔트,
차선)과 텍스처(SourceArt/Road/RoadAtlas.png)를 지도의 도로 선형을 따라 휘어 붙인다. 출처는 docs/road-model.md 에 있다.

메시는 길을 따라가는 띠이고 UV 는 (폭 0~1, 길이 m) 이다. 텍스처의 어느 자리를 읽을지는 재질 셰이더(TwinDetailShader.h)가
차로 수에 맞춰 정한다. 아래 ATLAS 의 숫자는 셰이더와 Tools/check/roads.py 의 그림이 같이 쓴다.

띠가 겹치는 곳(교차로, 이어지는 길)은 순서가 높은 길이 낮은 길을 잘라 낸다. 같은 높이에 면이 둘 있으면 화면에서
번갈아 보이기 때문이다. 다리가 낀 쌍은 위의 면이 아래 면을 자르고, 높이가 Z_CLEAR 넘게 다른 곳(다리 아래)은 자르지 않는다.
잘라 만든 면은 마지막에 이음매의 높이를 맞추고(_seal), 찻길 사이에 갇힌 작은 구멍을 메운다(_fill).
"""
import os
import pickle

import numpy as np
import shapely
from scipy.sparse import coo_matrix
from scipy.sparse.csgraph import connected_components
from scipy.spatial import cKDTree
from shapely.strtree import STRtree

# 텍스처 안의 자리 (u, v 는 0~1). 차로 폭 LANE 은 u 로 잰 값이고, 길이 방향으로는 V_TILE 이 TILE 미터다.
ATLAS = dict(
    lane=0.1287,                                          # 차로 하나의 폭
    dash=(0.1206, 0.378),                                 # 흰 점선 (왼쪽, 오른쪽)
    center=0.249,                                         # 노란 중앙선
    edge=(0.002, 0.496),                                  # 아스팔트의 양 끝
    v_tile=0.3348,                                        # 점선 두 마디
    tile=10.35,                                           # 그 길이 (m). 차로 폭 3.3 m 에 맞춘 배율이다
    walk=(0.766, 0.866), walk_v=0.516,                    # 보도 블록
    curb=(0.9355, 0.9405),                                # 연석 윗면
)
WALK_WIDTH, CURB = 2.5, 0.18                              # 보도 폭과 그 가운데 연석의 폭 (m)
Z_NEAR = 1.0                                              # 다리와 다른 길이 이보다 가까우면 이어진 면으로 본다
Z_SAME = 0.3                                              # 다리와 다른 길의 높이 차가 이보다 작으면 같은 높이로 본다
Z_CLEAR = 3.0                                             # 다리 밑의 길이 이보다 가까우면 그리지 않는다
TIE = 0.6                                                 # 이음매를 맞추다 남은 턱에서 한 뭉치로 묶는 거리
SLOPE = 0.5                                               # 이음매 둘레의 노면이 이보다 가파르면 낮은 쪽을 돋운다


def _inverse(q, pts):
    """네모 q = (L0, R0, L1, R1) 안의 점들을 (t 길이 0~1, u 폭 0~1) 로."""
    a, b, c, d = q
    e, f, g = b - a, c - a, a - b - c + d
    out = np.zeros((len(pts), 2))
    for i, p in enumerate(pts):
        h = p - a
        k2 = g[0] * f[1] - g[1] * f[0]
        k1 = e[0] * f[1] - e[1] * f[0] + h[0] * g[1] - h[1] * g[0]
        k0 = h[0] * e[1] - h[1] * e[0]
        if abs(k2) < 1e-9 * max(abs(k1), 1e-9):
            ts = [-k0 / k1] if abs(k1) > 1e-12 else [0.0]
        else:
            w = max(k1 * k1 - 4 * k0 * k2, 0.0) ** 0.5
            ts = [(-k1 - w) / (2 * k2), (-k1 + w) / (2 * k2)]
        best = None
        for t in ts:
            den = e + g * t
            k = 0 if abs(den[0]) > abs(den[1]) else 1
            u = (h[k] - f[k] * t) / den[k] if abs(den[k]) > 1e-12 else 0.0
            miss = max(-t, t - 1, -u, u - 1, 0.0)
            if best is None or miss < best[0]:
                best = (miss, t, u)
        out[i] = min(max(best[1], 0.0), 1.0), min(max(best[2], 0.0), 1.0)
    return out


class Surface:
    """띠들을 모았다가 겹친 곳을 잘라 메시에 넣는다."""

    def __init__(self, floor=None, ground=None):
        self.strips = []
        self.floor = floor                                          # floor(p, width): 그 자리 지면의 높이
        self.ground = ground                                        # ground(x, y): 지면의 높이. 있으면 땅에서 뜬 찻길 가장자리에 옆면을 단다
        self.blocks = []                                            # 길을 잘라 내는 건물 윤곽 (shapely 다각형)

    def add(self, p, z, s, width, mat, order, way=-1, kind="road", n0=None, n1=None, skirt=0.0, info=None, half=None):
        """중심선 p (n, 2), 높이 z, 누적 길이 s 를 따라 폭 width 의 띠. order 가 큰 띠가 작은 띠를 자른다.
        n0, n1 은 양 끝의 왼쪽 법선(이어지는 길과 맞물리게 비스듬히 자를 때). skirt 가 있으면 가장자리에 그 높이의 옆면을 단다.
        half 는 점마다 (왼쪽 반폭, 오른쪽 반폭). 나란한 길에 밀려 좁아지는 곳에 쓴다."""
        p = np.asarray(p, float)
        if len(p) < 2:
            return
        st = dict(p=p, z=np.asarray(z, float), s=np.asarray(s, float), width=width, mat=mat, order=order, way=way, kind=kind, skirt=skirt,
                  info=info or {}, caps=(n0, n1), half=np.full((len(p), 2), width / 2) if half is None else np.asarray(half, float))
        _shape(st)
        self.strips.append(st)

    def weld(self, reach=20.0, step=1.5):
        """맞닿는 길의 높이를 맞춘다. 길마다 따로 잰 높이가 교차로에서 턱이 지지 않게 한다.
        순서 낮은 길이 높은 길의 노면을 따른다. 끝과 끝이 맞닿은 길도 같다.
        닿는 구간의 양 끝에 점을 더 찍고, 맞춘 차이는 reach 미터에 걸쳐 풀어 준다. 보도는 제 찻길을 따라간다."""
        road = [k for k, st in enumerate(self.strips) if st["kind"] == "road"]
        quad, own, s0, s1 = [], [], [], []
        for k in road:
            st = self.strips[k]
            quad.append(np.stack([st["left"][:-1], st["right"][:-1], st["left"][1:], st["right"][1:]], axis=1))
            own.append(np.full(len(st["p"]) - 1, k))
            s0.append(st["s"][:-1])
            s1.append(st["s"][1:])
        quad, own, s0, s1 = np.concatenate(quad), np.concatenate(own), np.concatenate(s0), np.concatenate(s1)
        tree = STRtree(shapely.polygons(quad[:, [0, 2, 3, 1, 0]]))
        rank = {k: n for n, k in enumerate(sorted(road, key=lambda k: self.strips[k]["order"]))}
        ranks = np.array([rank[k] for k in own])
        lifted = np.array([bool(self.strips[k]["info"].get("lift")) for k in own])
        ways = np.array([self.strips[k]["way"] for k in own])
        start = {k: (self.strips[k]["s"].copy(), self.strips[k]["z"].copy()) for k in road}
        tips = [(k, e) for k in road for e in (0, -1)]              # 끝과 끝이 맞닿은 길
        xy = np.array([self.strips[k]["p"][e] for k, e in tips])
        mates = {tips[n]: [tips[j] for j in near if j != n] for n, near in enumerate(cKDTree(xy).query_ball_point(xy, 0.05)) if len(near) > 1}

        def touch(k):
            """띠 k 를 따라 step 마다 가운데와 양 가장자리에서 다른 띠에 닿는 곳. (자리 ts, 닿은 자리 번호, 닿은 네모, 그 띠와의 높이 차)"""
            st = self.strips[k]
            ts = np.unique(np.concatenate([np.linspace(a, b, max(int(np.ceil((b - a) / step)), 1) + 1) for a, b in zip(st["s"][:-1], st["s"][1:])]))
            mid = np.c_[np.interp(ts, st["s"], st["p"][:, 0]), np.interp(ts, st["s"], st["p"][:, 1])]
            lt = np.c_[np.interp(ts, st["s"], st["left"][:, 0]), np.interp(ts, st["s"], st["left"][:, 1])]
            rt = np.c_[np.interp(ts, st["s"], st["right"][:, 0]), np.interp(ts, st["s"], st["right"][:, 1])]
            pt = np.vstack([mid, mid + (lt - mid) * 0.9, mid + (rt - mid) * 0.9])     # 옆으로 붙는 길도 잡는다
            zt = np.tile(np.interp(ts, st["s"], st["z"]), 3)
            i, q = tree.query(shapely.points(pt), predicate="intersects")
            m = own[q] != k
            i, q = i[m], q[m]
            if not len(i):
                return ts, i, q, np.zeros(0)
            m0, m1 = (quad[q, 0] + quad[q, 1]) / 2, (quad[q, 2] + quad[q, 3]) / 2
            dd = m1 - m0
            t = np.clip(((pt[i] - m0) * dd).sum(axis=1) / np.maximum((dd * dd).sum(axis=1), 1e-12), 0.0, 1.0)
            zb = np.array([np.interp(a + (b - a) * u, self.strips[o]["s"], self.strips[o]["z"]) for a, b, u, o in zip(s0[q], s1[q], t, own[q])])
            return ts, i % len(ts), q, zb - zt[i]

        def stations(st, sh):
            """닿는 구간의 처음과 끝에 점을 더 찍는다."""
            edge = np.r_[True, np.diff(sh) > step * 1.5]
            edge = edge | np.r_[edge[1:], True]
            add = [x for x in sh[edge] if np.abs(st["s"] - x).min() > 0.3]
            if add:
                sn = np.sort(np.r_[st["s"], add])
                st["p"] = np.c_[np.interp(sn, st["s"], st["p"][:, 0]), np.interp(sn, st["s"], st["p"][:, 1])]
                st["half"] = np.c_[np.interp(sn, st["s"], st["half"][:, 0]), np.interp(sn, st["s"], st["half"][:, 1])]
                st["z"], st["s"] = np.interp(sn, st["s"], st["z"]), sn

        for k in road:                                              # 다리는 제 높이를 따로 정했다
            if not self.strips[k]["info"].get("lift"):
                self.strips[k]["z"] = _grade(self.strips[k]["s"], self.strips[k]["z"])
        for _ in range(2):                                          # 두 번 돈다. 뒤에 맞춘 길이 움직이면 먼저 맞춘 길(그 길에 붙은 연결로)이 다시 어긋난다
            for k in sorted(road, key=lambda k: -rank[k]):          # 순서 낮은 길이 높은 길의 노면을 따른다
                st = self.strips[k]
                own_lift = bool(st["info"].get("lift"))
                joins = list(st["info"].get("joins", ()))             # 지도에서 이 길의 끝이 닿는 길
                ts, i, q, d = touch(k)
                want = {}
                if len(i):
                    tip = (ts - ts[0] < 30.0) | (ts[-1] - ts < 30.0)
                    fork = lifted[q] & own_lift & tip[i] & np.isin(ways[q], joins)    # 이 다리의 끝이 닿는 다리
                    nodes = st["info"].get("nodes") or (None, None)
                    mine = np.where(ts[i] - ts[0] < 30.0, 0, 1)         # 어느 끝인가
                    through = np.array([f and nodes[e] not in self.strips[o]["info"].get("nodes", ()) for f, e, o in zip(fork, mine, own[q])], bool)
                    climb = lifted[q] & (not own_lift) & tip[i] & np.isin(ways[q], joins)   # 땅의 길 끝이 다리에 붙는다: 그 끝만 다리로 올라간다
                    # 땅의 길 끝이 가파른 길의 중간에 붙으면 (a_site 의 tee) 순서와 상관없이 붙는 길이 지나가는 길을 따른다. 거꾸로면 지나가는 길이 붙는 길에 맞춰 비틀린다
                    onto = np.isin(ways[q], list(st["info"].get("tee", ())))
                    theirs = np.array([st["way"] in self.strips[o]["info"].get("tee", ()) for o in own[q]], bool)
                    plain = ~lifted[q] & (not own_lift)
                    tee, back = plain & tip[i] & onto & ~theirs, plain & theirs & ~onto
                    ok = (((ranks[q] > rank[k]) & ~back) | through | climb | tee) & (~lifted[q] | fork | climb)     # 땅의 길은 다리에 맞추지 않는다. 다리끼리는 갈라지는 끝에서만 맞춘다 (지나가는 다리의 중간에 붙는 끝은 순서와 상관없이)
                    joined = tip[i] & ~lifted[q] & (not own_lift) & np.isin(ways[q], joins)      # 지도에서 이어진 땅의 길
                    ok &= np.abs(d) < np.where(fork, 20.0, np.where(climb, 4.0, np.where(lifted[q] | own_lift, Z_NEAR, np.where(joined, 8.0, 4.0))))
                    for e in (0, 1):                                    # 다리에 붙어 올라가는 끝은 그 둘레에서 땅의 길에 맞추지 않는다. 한 점은 올라가고 옆 점은 내려가 벼랑이 진다
                        if ((fork | climb) & ok & (mine == e)).any():
                            ok &= ~((mine == e) & tip[i] & ~lifted[q] & ~(fork | climb))
                    for a in np.unique(i[ok]):                          # 여럿에 닿으면 가장 높은 순서의 길을 따른다
                        c = np.flatnonzero((i == a) & ok)
                        if (fork | climb)[c].any():                     # 다리에 붙는 끝은 그 다리를 따른다. 밑을 지나는 땅의 길에 끌려 내려가지 않는다
                            c = c[(fork | climb)[c]]
                        elif tee[c].any():
                            c = c[tee[c]]
                        want[float(ts[a])] = d[c[np.argmax(ranks[q[c]])]]
                for e in (0, -1):                                       # 끝이 맞닿은 길
                    other = [m for m in mates.get((k, e), ()) if rank[m[0]] > rank[k]]
                    if other:
                        k2, e2 = max(other, key=lambda m: rank[m[0]])
                        want[float(st["s"][e])] = self.strips[k2]["z"][e2] - st["z"][e]
                if not want:
                    continue
                sh = np.array(sorted(want))
                dh = np.array([want[x] for x in sh])
                stations(st, sh)
                wgt = np.clip(1.0 - np.abs(st["s"][:, None] - sh[None]) / (80.0 if own_lift else reach), 0.0, 1.0)   # 다리는 길게 푼다
                inside = np.interp(st["s"], sh, dh)                     # 닿는 구간 안에서는 그대로, 밖에서는 풀어 준다
                run = (st["s"] >= sh[0]) & (st["s"] <= sh[-1]) & (np.abs(st["s"][:, None] - sh[None]).min(axis=1) <= step * 1.5)
                st["z"] = st["z"] + np.where(run, inside, dh[wgt.argmax(axis=1)] * wgt.max(axis=1))
                if self.floor is not None and not own_lift:             # 맞추느라 땅속으로 내려가지 않게
                    st["z"] = np.maximum(st["z"], self.floor(st["p"], st["width"]) + 0.03)
                _shape(st)
        moved = {}
        for k in road:
            st = self.strips[k]
            prev = moved.get(st["way"], (np.zeros(0), np.zeros(0)))
            moved[st["way"]] = (np.r_[prev[0], st["s"]], np.r_[prev[1], st["z"] - np.interp(st["s"], *start[k])])
        for st in self.strips:
            if st["kind"] != "road" and st["way"] in moved:
                sm, d = moved[st["way"]]
                o = np.argsort(sm)
                st["z"] = st["z"] + np.interp(st["s"], sm[o], d[o])

    def emit(self, buf):
        if not self.strips:
            return
        self.weld()
        quad, own, z0, z1 = [], [], [], []                          # 네모마다 (L0, R0, L1, R1), 띠 번호, 앞뒤 높이
        for k, st in enumerate(self.strips):
            n = len(st["p"]) - 1
            quad.append(np.stack([st["left"][:-1], st["right"][:-1], st["left"][1:], st["right"][1:]], axis=1))
            own.append(np.full(n, k))
            z0.append(st["z"][:-1])
            z1.append(st["z"][1:])
        quad, own, z0, z1 = np.concatenate(quad), np.concatenate(own), np.concatenate(z0), np.concatenate(z1)
        first = np.r_[0, np.cumsum([len(st["p"]) - 1 for st in self.strips])]
        ring = quad[:, [0, 2, 3, 1, 0]]
        poly = shapely.polygons(ring)
        bad = ~shapely.is_valid(poly)                               # 급한 굽이에서 접힌 네모
        poly[bad] = shapely.make_valid(poly[bad])
        e = np.roll(ring[:, :4], -1, axis=1) - ring[:, :4]          # 오목한 네모도 대각선으로 나누면 삼각형이 겹친다
        turn = e[:, :, 0] * np.roll(e, -1, axis=1)[:, :, 1] - e[:, :, 1] * np.roll(e, -1, axis=1)[:, :, 0]
        bad |= ~((turn > -1e-9).all(axis=1) | (turn < 1e-9).all(axis=1))
        order = np.array([self.strips[k]["order"] for k in own])    # (n, 3)
        tree = STRtree(poly)
        a, b = tree.query(poly, predicate="intersects")
        keep = (own[a] != own[b]) | (b > a)                     # 같은 띠가 굽이에서 저를 덮으면 뒤쪽이 앞쪽을 자른다
        oa, ob = np.c_[order[a], a], np.c_[order[b], b]
        higher = np.zeros(len(a), bool)
        tie = np.ones(len(a), bool)
        for c in range(oa.shape[1]):
            higher |= tie & (ob[:, c] > oa[:, c])
            tie &= ob[:, c] == oa[:, c]
        tee = np.array([w * 100000 + j for st in self.strips for w in [st["way"]] if st["kind"] == "road" for j in st["info"].get("tee", ())], np.int64)
        if len(tee):                                                # 가파른 길의 중간에 끝이 붙는 길은 순서와 상관없이 그 길에 잘린다 (a_site 의 tee)
            way = np.array([st["way"] for st in self.strips], np.int64)[own]
            under, over = np.isin(way[a] * 100000 + way[b], tee), np.isin(way[b] * 100000 + way[a], tee)
            higher = np.where(under & ~over, True, np.where(over & ~under, False, higher))
        lifted = np.array([bool(st["info"].get("lift")) for st in self.strips])[own]
        mixed = lifted[a] | lifted[b]
        keep &= higher | mixed
        a, b, higher, mixed = a[keep], b[keep], higher[keep], mixed[keep]
        both = shapely.intersection(poly[a], poly[b])
        keep = shapely.area(both) > 1e-6
        a, b, higher, mixed, both = a[keep], b[keep], higher[keep], mixed[keep], both[keep]
        # 다리가 아닌 길끼리는 높이를 따지지 않고 순서 높은 길이 자른다.
        # 다리가 낀 쌍은 위에 있는 면이 아래 면을 자른다 (Z_CLEAR 안으로 가까운 자리만). 위에서 보이는 면이 끊기지 않는다
        co, ix = shapely.get_coordinates(both, return_index=True)
        d = _height(quad[b][ix], z0[b][ix], z1[b][ix], co) - _height(quad[a][ix], z0[a][ix], z1[a][ix], co)     # 자르는 면 - 잘리는 면
        walk = np.array([st["kind"] != "road" for st in self.strips])[own]
        lo = np.where(higher, np.where(walk[a], -Z_NEAR, -Z_SAME), Z_SAME)  # 보도는 순서대로만 잘린다. 높이가 거의 같은 면끼리는 순서대로 (높이로만 따지면 셋이 돌아가며 서로를 잘라 구멍이 난다)
        inside = (d > lo[ix]) & (d < Z_CLEAR) & (higher | ~(walk[a] | walk[b]))[ix]
        n_in, n_all = np.bincount(ix, inside, len(both)), np.bincount(ix, minlength=len(both))
        cutters, extra, self._src = {}, [], {}
        nq = len(poly)
        for k in np.flatnonzero(~mixed | (n_in == n_all)):
            cutters.setdefault(int(a[k]), []).append(int(b[k]))
        for k in np.flatnonzero(mixed & (n_in > 0) & (n_in < n_all)):   # 일부만 가까운 쌍: 높이 차가 평면이라 보고 그 띠만 자른다
            c, dd = co[ix == k], d[ix == k]
            if both[k].geom_type == "Polygon" and not len(both[k].interiors):    # 둘레를 따라 높이 차가 범위에 드는 토막만 남긴다
                ring = _clip(_clip(np.c_[c[:-1], dd[:-1]], lo[k], 1.0), Z_CLEAR, -1.0)
                part = shapely.Polygon(ring[:, :2]) if len(ring) >= 3 else shapely.Polygon()
                if not part.is_valid:
                    part = shapely.make_valid(part)
            else:                                                   # 접힌 네모가 낀 자리: 높이 차를 평면으로 보고 자른다
                mid = c.mean(axis=0)
                g = np.linalg.lstsq(np.c_[c - mid, np.ones(len(c))], dd, rcond=None)[0]
                slope = float(np.hypot(g[0], g[1]))
                if slope < 1e-6:
                    continue
                n = g[:2] / slope
                t = np.array([-n[1], n[0]]) * 1000.0
                e0, e1 = mid + n * (lo[k] - g[2]) / slope, mid + n * (Z_CLEAR - g[2]) / slope
                part = shapely.intersection(both[k], shapely.Polygon([e0 - t, e0 + t, e1 + t, e1 - t]))
            if part.area > 1e-6:
                self._src[nq + len(extra)] = int(b[k])
                cutters.setdefault(int(a[k]), []).append(nq + len(extra))
                extra.append(part)
        if extra:
            poly = np.concatenate([poly, np.asarray(extra, object)])
        nq = len(poly)
        if self.blocks:                                             # 건물 안으로 들어간 길은 벽에서 끊는다
            blocks = np.asarray(self.blocks, object)
            i, j = STRtree(blocks).query(poly[:len(quad)], predicate="intersects")
            ok = np.array([not self.strips[k]["info"].get("lift") and self.strips[k]["info"].get("c") != "transfer" for k in own[i]], bool)
            for qi, bj in zip(i[ok], j[ok]):
                cutters.setdefault(int(qi), []).append(nq + int(bj))
            poly = np.concatenate([poly, blocks])
        for i in np.flatnonzero(bad):                               # 접힌 네모는 삼각형 둘로 그리면 저끼리 겹친다. 다각형으로 다시 나눈다
            cutters.setdefault(int(i), [])

        # 셋이 돌아가며 자르는 자리 (A 가 B 를, B 가 C 를, C 가 A 를): 아무도 그리지 않아 구멍이 난다.
        # 셋 가운데 순서가 가장 높은 길은 그 토막을 잘리지 않고 그린다
        src = lambda j: self._src.get(j, j)
        cuts = {(src(j), k) for k, lst in cutters.items() for j in lst if j < nq}

        def blades(i):
            out = []
            for j in cutters[i]:
                g = poly[j]
                if j < nq:
                    sub = [poly[k] for k in cutters.get(src(j), ()) if k < nq and (i, src(k)) in cuts
                           and tuple(order[i]) > tuple(order[src(j)]) and tuple(order[i]) > tuple(order[src(k)])]     # 셋 가운데 순서가 가장 높은 길만 그 토막을 그린다
                    if sub:
                        g = shapely.difference(g, shapely.union_all(sub))
                out.append(g)
            return out

        recs = []                                                   # 띠마다 그릴 것. 이음매를 맞춘 뒤에 한꺼번에 넣는다
        tri_quad = []                                               # 검사용 기록: 띠 안의 네모 번호
        for k, st in enumerate(self.strips):
            i0, n = first[k], len(st["p"]) - 1
            cut = np.array([i0 + i in cutters for i in range(n)])
            v = np.zeros((2 * (n + 1), 3))
            v[0::2, :2], v[1::2, :2] = st["left"], st["right"]
            v[0::2, 2] = v[1::2, 2] = st["z"]
            uv = np.zeros((2 * (n + 1), 2))
            uv[1::2, 0] = 1.0
            uv[0::2, 1] = uv[1::2, 1] = st["s"]
            i = np.flatnonzero(~cut) * 2
            tri = np.concatenate([np.c_[i, i + 1, i + 3], np.c_[i, i + 3, i + 2]])
            rec = dict(v=v, uv=uv, tri=tri, cv=[], cuv=[], walls=None, bank=False)
            recs.append(rec)
            tri_quad.append(np.tile(np.flatnonzero(~cut), 2))
            walls = []                                              # (점 a, 점 b): a → b 로 갈 때 왼쪽이 띠 안쪽
            bank = self.ground is not None and st["kind"] == "road" and not st["info"].get("lift")
            if st["skirt"] > 0 or bank:
                for i in np.flatnonzero(~cut):
                    walls.append((v[2 * i + 2], v[2 * i]))          # 왼쪽 가장자리
                    walls.append((v[2 * i + 1], v[2 * i + 3]))      # 오른쪽 가장자리
                    if i == 0:
                        walls.append((v[0], v[1]))
                    if i == n - 1:
                        walls.append((v[2 * n + 1], v[2 * n]))
            for i in np.flatnonzero(cut):
                rest = shapely.difference(poly[i0 + i], shapely.union_all(blades(i0 + i))) if cutters[i0 + i] else poly[i0 + i]
                q = quad[i0 + i]
                by = sorted((j for j in cutters[i0 + i] if j < nq), key=lambda j: tuple(order[self._src.get(j, j)]), reverse=True) if st["kind"] == "road" else ()

                def stitch(c, zz):
                    """자른 길에 닿는 점은 그 길의 노면 높이로 맞춘다. 자른 자리에 턱이 지지 않는다.
                    다리가 낀 쌍은 Z_NEAR 안으로 가까운 점만 (다리 밑으로 들어가는 길을 끌어올리지 않는다)."""
                    todo = np.ones(len(c), bool)
                    pt = shapely.points(c)
                    for j in by:
                        m = todo & shapely.dwithin(poly[j], pt, 0.05)
                        if m.any():
                            q0 = self._src.get(j, j)
                            n = int(m.sum())
                            h = _height(np.repeat(quad[q0][None], n, 0), np.full(n, z0[q0]), np.full(n, z1[q0]), c[m])
                            if lifted[q0] or lifted[i0 + i]:
                                h = np.where(np.abs(h - zz[m]) < Z_NEAR, h, zz[m])
                            zz[m] = h
                            todo &= ~m
                    return zz
                for part in shapely.get_parts(rest):
                    if part.geom_type != "Polygon" or part.area < 1e-4:
                        continue
                    part = shapely.orient_polygons(part)            # 바깥 테두리가 반시계
                    for t in shapely.get_parts(shapely.constrained_delaunay_triangles(part)):
                        c = np.asarray(t.exterior.coords)[:3]
                        if abs(_signed(c)) < 1e-6:
                            continue
                        if _signed(c) < 0:
                            c = c[::-1]
                        tu = _inverse(q, c)
                        zz = stitch(c, _height(np.repeat(q[None], 3, 0), np.full(3, st["z"][i]), np.full(3, st["z"][i + 1]), c))
                        ss = st["s"][i] + (st["s"][i + 1] - st["s"][i]) * tu[:, 0]
                        pv = np.c_[c, zz]
                        rec["cv"].append(pv)
                        rec["cuv"].append(np.c_[tu[:, 1], ss])
                        tri_quad.append(np.array([i]))
                    if st["skirt"] > 0 or bank:
                        for r in [part.exterior] + list(part.interiors):
                            c = np.asarray(r.coords)
                            tu = _inverse(q, c)
                            zz = st["z"][i] + (st["z"][i + 1] - st["z"][i]) * tu[:, 0]
                            if bank:
                                zz = stitch(c, _height(np.repeat(q[None], len(c), 0), np.full(len(c), st["z"][i]), np.full(len(c), st["z"][i + 1]), c))
                            for j in range(len(c) - 1):
                                t0, t1 = tu[j, 0], tu[j + 1, 0]
                                joint = (max(t0, t1) < 1e-4 and i > 0) or (min(t0, t1) > 1 - 1e-4 and i < n - 1)
                                if not joint and np.hypot(*(c[j + 1] - c[j])) > 1e-4:
                                    walls.append((np.r_[c[j], zz[j]], np.r_[c[j + 1], zz[j + 1]]))
            if walls:
                rec["walls"], rec["bank"] = np.array(walls), bank   # (m, 2, 3)
            rec["cv"] = np.array(rec["cv"]).reshape(-1, 3, 3)
            rec["cuv"] = np.array(rec["cuv"]).reshape(-1, 3, 2)
        self._seal(recs)
        self._clear(recs)
        for st, rec in zip(self.strips, recs):                      # 높이를 다 맞춘 뒤의 양 가장자리 높이. 다리의 옆면과 밑면을 여기서 내린다
            st["zl"], st["zr"] = rec["v"][0::2, 2].copy(), rec["v"][1::2, 2].copy()
        tris, uvs, tri_strip = [], [], []
        for k, (st, rec) in enumerate(zip(self.strips, recs)):
            v, uv, tri = rec["v"], rec["uv"], rec["tri"]
            buf.add(v, (0, 0, 1), uv, tri, st["mat"])
            if len(rec["cv"]):
                buf.add(rec["cv"].reshape(-1, 3), (0, 0, 1), rec["cuv"].reshape(-1, 2), np.arange(len(rec["cv"]) * 3).reshape(-1, 3), st["mat"])
            tris += [v[tri], rec["cv"]]
            uvs += [uv[tri], rec["cuv"]]
            tri_strip.append(np.full(len(tri) + len(rec["cv"]), k))
            w = rec["walls"]
            if w is not None:
                low = w[:, :, 2] - st["skirt"]
                if rec["bank"]:                                     # 비탈에서 뜬 가장자리만 땅속까지 옆면으로 막는다
                    g = self.ground(w[:, :, 0].ravel(), w[:, :, 1].ravel()).reshape(-1, 2)
                    keep = (w[:, :, 2] - g).max(axis=1) > st["info"].get("bank", 0.3)
                    w, low = w[keep], np.minimum(w[keep][:, :, 2] - 0.05, g[keep] - 0.3)
                if len(w):
                    q4 = np.stack([np.c_[w[:, 0, :2], low[:, 0]], np.c_[w[:, 1, :2], low[:, 1]], w[:, 1], w[:, 0]], axis=1)
                    buf.quads(q4, "g_hard", col=(0.35, 0.35, 0.34))
        patch = self._fill(recs)
        if len(patch):                                              # 메운 자리는 차선 없는 아스팔트 띠 하나로 적어 둔다
            uv = np.tile([0.5, 0.0], (len(patch), 3, 1))
            buf.add(patch.reshape(-1, 3), (0, 0, 1), uv.reshape(-1, 2), np.arange(len(patch) * 3).reshape(-1, 3), "road_0")
            none = np.zeros((0, 2))
            self.strips.append(dict(p=none, z=np.zeros(0), s=np.zeros(0), left=none, right=none, width=0.0, half=none, mat="road_0", order=(0, 0, 0),
                                    way=-1, kind="fill", info={}, skirt=0.0, caps=(None, None)))
            tris.append(patch)
            uvs.append(uv)
            tri_strip.append(np.full(len(patch), len(self.strips) - 1))
            tri_quad.append(np.zeros(len(patch), int))
        self.tris, self.uvs = np.concatenate(tris), np.concatenate(uvs)
        self.tri_strip, self.tri_quad = np.concatenate(tri_strip), np.concatenate(tri_quad)

    def _fill(self, recs):
        """찻길들 사이에 갇힌 작은 구멍(세 길이 모이는 자리의 세모, 나란한 차도 사이의 실틈)을 아스팔트로 메운다. 삼각형 (n, 3, 3).
        넓이 12 m2 가 안 되거나 폭이 1.2 m 가 안 되는 것만 메운다 (그보다 큰 것은 교통섬이다)."""
        road = [k for k, st in enumerate(self.strips) if st["kind"] == "road"]
        used = {k: np.unique(recs[k]["tri"]) for k in road}
        pts = np.concatenate([np.r_[recs[k]["v"][used[k]], recs[k]["cv"].reshape(-1, 3)] for k in road])
        T = pts[np.concatenate(self._faces(recs, road, used))]
        faces = shapely.polygons(T[:, :, :2])
        faces = faces[shapely.area(faces) > 1e-9]
        u = shapely.union_all(shapely.buffer(faces, 0.002, join_style="mitre"))      # 잘라서 그린 면으로 본다 (자르다 생긴 구멍도 잡는다)
        holes = [shapely.Polygon(r) for g in shapely.get_parts(u) if g.geom_type == "Polygon" for r in g.interiors]
        holes = [h for h in holes if h.area > 0.003 and (h.area < 12.0 or h.buffer(-0.6).is_empty)]
        if not holes:
            return np.zeros((0, 3, 3))
        tree = STRtree(shapely.polygons(T[:, :, :2]))

        def height(c):
            """점마다 가장 가까운 노면의 높이와 거기까지의 거리."""
            j, d = tree.query_nearest(shapely.points(c), return_distance=True, all_matches=False)
            near, dist = np.zeros(len(c), int), np.full(len(c), np.inf)
            near[j[0]], dist[j[0]] = j[1], d
            return _lean(T[near], c), dist

        out = []
        for h in holes:
            z, d = height(shapely.get_coordinates(h))
            if d.max() > 0.1 or np.ptp(z) > Z_CLEAR:               # 다리와 그 밑의 길 사이처럼 높이가 다른 면에 둘러싸인 자리는 구멍이 아니다
                continue
            for t in shapely.get_parts(shapely.constrained_delaunay_triangles(shapely.orient_polygons(h))):
                c = np.asarray(t.exterior.coords)[:3]
                if abs(_signed(c)) < 1e-6:
                    continue
                if _signed(c) < 0:
                    c = c[::-1]
                out.append(np.c_[c, height(c)[0]])
        return np.array(out).reshape(-1, 3, 3)

    def _seal(self, recs, tol=0.03):
        """찻길 면의 꼭짓점이 다른 찻길의 꼭짓점이나 면에 닿는 자리의 높이를 하나로 맞춘다 (순서 높은 길의 높이로).
        길마다 따로 자르고 맞춘 높이가 세 길이 모이는 자리에서 조금씩 어긋나 턱이 지는 것을 없앤다."""
        road = [k for k, st in enumerate(self.strips) if st["kind"] == "road"]
        rank = np.zeros(len(self.strips), int)
        rank[sorted(road, key=lambda k: self.strips[k]["order"])] = np.arange(len(road))
        lift = np.array([bool(st["info"].get("lift")) for st in self.strips])
        used = {k: np.unique(recs[k]["tri"]) for k in road}
        pts = np.concatenate([np.r_[recs[k]["v"][used[k]], recs[k]["cv"].reshape(-1, 3)] for k in road])
        sid = np.concatenate([np.full(len(used[k]) + len(recs[k]["cv"]) * 3, k) for k in road])
        z0 = pts[:, 2].copy()
        pair = cKDTree(pts[:, :2]).query_pairs(0.1, output_type="ndarray")     # 10 cm 안의 점들은 한 뭉치로 본다
        n = len(pts)
        _, comp = connected_components(coo_matrix((np.ones(len(pair)), (pair[:, 0], pair[:, 1])), shape=(n, n)), directed=False)

        def settle(z, want):
            """뭉치마다 want 가 가리키는 점의 높이로. 다리가 낀 뭉치는 Z_NEAR, 땅의 길끼리는 4 m 넘게 다르면 그대로 둔다."""
            m = comp.max() + 1
            lo, hi, any_lift = np.full(m, np.inf), np.full(m, -np.inf), np.zeros(m, bool)
            np.minimum.at(lo, comp, z)
            np.maximum.at(hi, comp, z)
            np.logical_or.at(any_lift, comp, lift[sid])
            top = np.zeros(m, int)
            top[comp[want]] = want                                   # want 는 뭉치 안에서 고를 점들 (뒤에 온 것이 남는다)
            ok = (hi - lo > 1e-6) & (hi - lo < np.where(any_lift, Z_NEAR, 4.0))
            return np.where(ok[comp], z[top[comp]], z)

        z = settle(pts[:, 2], np.argsort(rank[sid], kind="stable"))
        fixed = lift[sid] | np.array([st["info"].get("c") == "transfer" for st in self.strips])[sid]     # 다리와 완성차 도로는 제 높이를 지킨다
        if self.ground is not None:                                 # 점 사이에서 솟은 땅이 노면을 뚫지 않게 (뭉치째 올려 이음매는 그대로)
            z = self._raise(pts[:, :2], z, comp, np.concatenate(self._faces(recs, road, used)), fixed)
        T = np.concatenate(self._faces(recs, road, used))           # 꼭짓점이 다른 길의 면 가운데나 모서리에 닿는 자리
        ts = np.concatenate([np.full(len(recs[k]["tri"]) + len(recs[k]["cv"]), k) for k in road])
        i, t = STRtree(shapely.polygons(pts[T][:, :, :2])).query(shapely.points(pts[:, :2]), predicate="dwithin", distance=tol)
        mine = (T[t] == i[:, None]).any(axis=1)                     # 제 삼각형
        i, t = i[~mine], t[~mine]
        up = rank[ts[t]] > rank[sid[i]]
        limit = np.where(lift[ts[t]] | lift[sid[i]], Z_NEAR, 4.0)
        # 가는 삼각형 (긴 변에 맞은편 꼭짓점이 거의 얹힌 것): 그 꼭짓점이 긴 변의 높이를 따라야 한다. 아니면 폭이 없는 벽이 선다
        xy = pts[T][:, :, :2]
        ln = np.linalg.norm(xy[:, [1, 2, 0]] - xy[:, [2, 0, 1]], axis=2)       # 꼭짓점 k 의 맞은편 변
        k = ln.argmax(axis=1)
        row = np.arange(len(T))
        pa, pb, pc = xy[row, (k + 1) % 3], xy[row, (k + 2) % 3], xy[row, k]
        e = pb - pa
        par = ((pc - pa) * e).sum(axis=1) / np.maximum((e * e).sum(axis=1), 1e-18)
        off = np.abs(e[:, 0] * (pc - pa)[:, 1] - e[:, 1] * (pc - pa)[:, 0]) / np.maximum(ln[row, k], 1e-9)
        thin = (off < 0.035) & (ln[row, k] > 0.3) & (par > 0.0) & (par < 1.0)
        slim = (off < 0.5) & (ln[row, k] > 0.3) & (par > 0.0) & (par < 1.0)     # 납작한 삼각형: 긴 변과 맞은편 꼭짓점 사이가 0.5 m 안 (soften 이 본다)
        gi, ga, gb, gpar, galt = T[row, k][slim], T[row, (k + 1) % 3][slim], T[row, (k + 2) % 3][slim], par[slim], off[slim]
        si, sa, sb, par = T[row, k][thin], T[row, (k + 1) % 3][thin], T[row, (k + 2) % 3][thin], par[thin]

        def relax(z, turns=28):
            """점을 닿은 면의 높이로 옮기기를 되풀이한다. 순서 낮은 길의 점부터, 그다음 높은 길의 점 (한꺼번에 옮기면 서로 자리를 바꾸기만 한다)."""
            same = (comp[T[t]] == comp[i][:, None]).any(axis=1)     # 그 삼각형의 꼭짓점과 한 뭉치면 이미 맞췄다. 다만 가는 삼각형은 맞은편 변이 그 점 밑을 지나 턱이 남는다
            for turn in range(turns):
                pts[:, 2] = z
                h = _lean(pts[T[t]], pts[i, :2])
                d = np.abs(h - z[i])
                m = (d > np.where(same, 0.05, 1e-4)) & (d < limit) & (up if turn % 2 == 0 else ~up)
                hs = z[sa] + (z[sb] - z[sa]) * par
                ms = (np.abs(hs - z[si]) > 0.02) & (np.abs(hs - z[si]) < 4.0) & (comp[si] != comp[sa]) & (comp[si] != comp[sb])
                if not m.any() and not ms.any():
                    break
                o = np.flatnonzero(m)
                o = o[np.argsort(rank[ts[t[o]]], kind="stable")]    # 순서 높은 길의 면이 남는다
                zc = np.full(comp.max() + 1, np.nan)
                zc[comp[i[o]]] = h[o]
                zc[comp[si[ms]]] = hs[ms]
                z = np.where(np.isnan(zc[comp]), z, z + (zc[comp] - z) * (1.0 if turn < 4 else 0.5))    # 뒤에는 절반씩. 두 뭉치가 서로의 면에 얹혀 있으면 다 옮길 때마다 자리만 바꾼다
            return z

        z = relax(z)
        for _ in range(4):    # 그래도 남는 턱: 한 점이 높이가 다른 두 면에 같이 닿아 어느 쪽에도 맞출 수 없다.
            pts[:, 2] = z                                           # 그 면의 가까운 꼭짓점(0.6 m 안)을 이 점과 한 뭉치로 묶고 다시 맞춘다
            d = np.abs(_lean(pts[T[t]], pts[i, :2]) - z[i])
            o = np.flatnonzero((d > 0.04) & (d < limit))
            if not len(o):
                break
            gap = np.linalg.norm(pts[T[t[o]]][:, :, :2] - pts[i[o], None, :2], axis=2)
            close = gap.min(axis=1) < TIE
            o, near = o[close], T[t[o], gap.argmin(axis=1)][close]
            if not len(o):
                break
            m_ = comp.max() + 1
            _, grp = connected_components(coo_matrix((np.ones(len(o)), (comp[i[o]], comp[near])), shape=(m_, m_)), directed=False)
            comp = grp[comp]
            z = relax(settle(z, np.argsort(rank[sid], kind="stable")))

        def soften(z, steep=SLOPE, most=1.5, turns=200):
            """이음매 둘레에 남은 벼랑을 눕힌다. 길마다 따로 정한 높이가 교차로의 몇 십 cm 사이에서 달라 조각 면이 벽처럼 선 자리다.
            맞닿은 꼭짓점 사이의 기울기가 steep 을 넘지 않게 낮은 쪽을 돋운다 (most 까지).
            그래도 0.5 m 안의 두 점이 선 자리는 높은 쪽을 땅이 허락하는 데까지 내린다."""
            o = np.lexsort((z, comp))                               # 한 자리(뭉치)에서 높이가 같은 점들이 한 묶음. 다리와 그 밑의 길은 다른 묶음이다
            grp = np.zeros(len(z), int)
            grp[o] = np.cumsum(np.r_[True, (np.diff(comp[o]) != 0) | (np.diff(z[o]) > 0.02)]) - 1
            near = np.abs(_lean(pts[T[t]], pts[i, :2]) - z[i]) < 0.05                   # 면에 실제로 얹힌 꼭짓점
            e = np.r_[T[:, [0, 1]], T[:, [1, 2]], T[:, [2, 0]], np.c_[np.repeat(i[near], 3), T[t[near]].ravel()]]
            a, b = grp[e[:, 0]], grp[e[:, 1]]
            ln = np.linalg.norm(pts[e[:, 0], :2] - pts[e[:, 1], :2], axis=1)
            a, b, ln = np.r_[a, b][np.r_[a != b, a != b]], np.r_[b, a][np.r_[a != b, a != b]], np.r_[ln, ln][np.r_[a != b, a != b]]
            hold = np.zeros(grp.max() + 1, bool)
            np.logical_or.at(hold, grp, fixed)
            zg = np.zeros(grp.max() + 1)
            zg[grp] = z
            np.maximum.at(zg, grp, z)
            top = zg + most
            gi_, ga_, gb_ = grp[gi], grp[ga], grp[gb]
            for _ in range(turns):
                up = np.zeros(len(zg))
                np.maximum.at(up, a, zg[b] - steep * ln - zg[a])
                up = np.where(hold, 0.0, np.minimum(up, top - zg))
                if up.max() < 1e-3:
                    break
                zg = zg + up
            low = np.full(len(zg), -np.inf)                         # 내릴 수 있는 바닥: 그 자리의 땅
            if self.ground is not None:
                np.maximum.at(low, grp, self.ground(pts[:, 0], pts[:, 1]) + 0.03)
            m = ln < 0.5
            a, b, ln = a[m], b[m], ln[m]
            for _ in range(8):
                down = np.zeros(len(zg))
                np.maximum.at(down, a, zg[a] - zg[b] - steep * ln)
                np.maximum.at(down, gi_, zg[gi_] - zg[ga_] - (zg[gb_] - zg[ga_]) * gpar - steep * galt)     # 납작한 삼각형의 꼭짓점이 맞은편 변 위로 솟지 않게
                down = np.where(hold, 0.0, np.clip(np.minimum(down, zg - low), 0.0, None))
                if down.max() < 1e-3:
                    break
                zg = zg - down
            return np.where(np.abs(zg[grp] - z) > 0.02, zg[grp], z)

        z = relax(soften(z), turns=8)
        moved = np.abs(z - z0) > 1e-6
        fix = {(int(k), round(float(x), 3), round(float(y), 3)): float(q) for k, x, y, q in zip(sid[moved], pts[moved, 0], pts[moved, 1], z[moved])}
        at = 0
        for k in road:
            a, b = len(used[k]), len(recs[k]["cv"]) * 3
            recs[k]["v"][used[k], 2] = z[at:at + a]
            recs[k]["cv"][:, :, 2] = z[at + a:at + a + b].reshape(-1, 3)
            at += a + b
            w = recs[k]["walls"]
            if w is not None and moved[at - a - b:at].any():        # 옆면의 윗변도 따라간다
                for j in range(len(w)):
                    for e in (0, 1):
                        q = fix.get((k, round(float(w[j, e, 0]), 3), round(float(w[j, e, 1]), 3)))
                        if q is not None:
                            w[j, e, 2] = q

    @staticmethod
    def _faces(recs, ks, used):
        """recs 의 띠 ks 를 한 줄로 이은 점 배열에서 삼각형마다 점 번호 (n, 3) 들."""
        out, at = [], 0
        for k in ks:
            a, b = len(used[k]), len(recs[k]["cv"]) * 3
            row = np.full(len(recs[k]["v"]), -1)
            row[used[k]] = at + np.arange(a)
            out += [row[recs[k]["tri"]].reshape(-1, 3), (at + a + np.arange(b)).reshape(-1, 3)]
            at += a + b
        return out

    def _raise(self, xy, z, comp, T, fixed, margin=0.03):
        """삼각형의 꼭짓점, 변의 가운데, 한가운데에서 땅이 노면보다 높으면 그 꼭짓점의 뭉치를 올린다. fixed 인 점은 그대로 둔다."""
        z = z.copy()
        T = T[~fixed[T].any(axis=1)]
        w = np.array([[1, 0, 0], [0, 1, 0], [0, 0, 1], [.5, .5, 0], [0, .5, .5], [.5, 0, .5], [1 / 3, 1 / 3, 1 / 3]])
        at = np.einsum("sk,nkd->nsd", w, xy[T]).reshape(-1, 2)
        g = self.ground(at[:, 0], at[:, 1]).reshape(-1, len(w)) + margin
        for _ in range(4):
            need = (g - z[T] @ w.T).max(axis=1)
            if not (need > 1e-4).any():
                break
            up = np.zeros(comp.max() + 1)
            np.maximum.at(up, comp[T], np.maximum(need, 0.0)[:, None])
            z = z + up[comp]
        return z

    def _clear(self, recs):
        """보도를 마저 올린다. 이음매를 맞추며 찻길이 올라간 만큼 그 길의 보도도 올리고, 솟은 땅 위로 올린다."""
        walk = [k for k, st in enumerate(self.strips) if st["kind"] != "road" and len(recs[k]["tri"]) + len(recs[k]["cv"])]
        if not walk:
            return
        rose = {}                                                   # (길, 보도 재질) → (길이, 그 보도 쪽 찻길 가장자리가 올라간 높이)
        for st, rec in zip(self.strips, recs):
            if st["kind"] == "road":
                cu, cs = rec["cuv"].reshape(-1, 2).T                # 잘라 만든 조각이 자른 길의 높이로 올라간 것도 같다
                cz = np.maximum(rec["cv"].reshape(-1, 3)[:, 2] - np.interp(cs, st["s"], st["z"]), 0.0)
                for mat, col, m in (("walk_r", 0, cu < 0.25), ("walk_l", 1, cu > 0.75)):     # walk_r 은 길의 왼쪽(u = 0), walk_l 은 오른쪽에 놓인다
                    a, b = rose.get((st["way"], mat), (np.zeros(0), np.zeros(0)))
                    rose[st["way"], mat] = (np.r_[a, st["s"], cs[m]], np.r_[b, np.maximum(rec["v"][col::2, 2] - st["z"], 0.0), cz[m]])
        used = {k: np.unique(recs[k]["tri"]) for k in walk}
        pts = np.concatenate([np.r_[recs[k]["v"][used[k]], recs[k]["cv"].reshape(-1, 3)] for k in walk])
        z = pts[:, 2].copy()
        at = 0
        for k in walk:
            n = len(used[k]) + len(recs[k]["cv"]) * 3
            if (self.strips[k]["way"], self.strips[k]["mat"]) in rose:
                s, up = rose[self.strips[k]["way"], self.strips[k]["mat"]]
                o = np.argsort(s)
                z[at:at + n] += np.interp(np.r_[recs[k]["uv"][used[k], 1], recs[k]["cuv"].reshape(-1, 2)[:, 1]], s[o], up[o])
            at += n
        if self.ground is not None:
            pair = cKDTree(pts[:, :2]).query_pairs(0.03, output_type="ndarray")
            n = len(pts)
            _, comp = connected_components(coo_matrix((np.ones(len(pair)), (pair[:, 0], pair[:, 1])), shape=(n, n)), directed=False)
            z = self._raise(pts[:, :2], z, comp, np.concatenate(self._faces(recs, walk, used)), np.zeros(n, bool))
        at = 0
        for k in walk:
            a, b = len(used[k]), len(recs[k]["cv"]) * 3
            up = z[at:at + a + b] - pts[at:at + a + b, 2]
            recs[k]["v"][used[k], 2] += up[:a]
            recs[k]["cv"][:, :, 2] += up[a:].reshape(-1, 3)
            w = recs[k]["walls"]
            if w is not None and (up > 1e-6).any():                 # 옆면의 윗변도 따라간다
                tree = cKDTree(pts[at:at + a + b, :2])
                d, j = tree.query(w[:, :, :2].reshape(-1, 2))
                w[:, :, 2] += np.where(d < 0.01, up[j], 0.0).reshape(-1, 2)
            at += a + b

    def deck(self, poly):
        """다각형과 겹치는 다리 상판 가운데 가장 낮은 높이. 없으면 None."""
        if not hasattr(self, "_decks"):
            ks = [k for k, st in enumerate(self.strips) if st["kind"] == "road" and st["info"].get("lift")]
            self._deck_z = np.array([self.strips[k]["z"].min() for k in ks])
            self._decks = STRtree([shapely.LineString(self.strips[k]["p"]).buffer(self.strips[k]["width"] / 2, cap_style="flat") for k in ks])
        hit = self._decks.query(poly, predicate="intersects")
        return float(self._deck_z[hit].min()) if len(hit) else None

    def covered(self, pts, pad=0.0):
        """점 (n, 2) 마다 땅의 찻길이나 보도 위(pad 만큼 넓게 본다)인가."""
        self.outside(np.zeros((2, 2)))                              # 덮개를 만들어 둔다
        i, _ = self._cover_tree.query(shapely.points(np.asarray(pts, float)), predicate="dwithin", distance=pad)
        out = np.zeros(len(pts), bool)
        out[i] = True
        return out

    def touches(self, poly):
        """다각형이 땅의 찻길이나 보도에 걸치는가."""
        self.outside(np.zeros((2, 2)))
        return bool(len(self._cover_tree.query(poly, predicate="intersects")))

    def covers(self, x, y, pad=0.0):
        return bool(self.covered([[x, y]], pad)[0])

    def outside(self, line, pad=0.0):
        """꺾인 선 (n, 2) 에서 땅의 찻길과 보도 밖에 있는 토막들. pad 만큼 길을 넓게 본다."""
        if not hasattr(self, "_cover"):
            q = [np.stack([st["left"][:-1], st["left"][1:], st["right"][1:], st["right"][:-1], st["left"][:-1]], axis=1)
                 for st in self.strips if not (st.get("info") or {}).get("lift")]
            self._cover = shapely.make_valid(shapely.polygons(np.concatenate(q)))
            self._cover_tree = STRtree(self._cover)
        ln = shapely.LineString(line)
        near = self._cover_tree.query(ln, predicate="dwithin", distance=pad)
        if not len(near):
            return [np.asarray(line, float)]
        rest = ln.difference(shapely.buffer(shapely.union_all(self._cover[near]), pad))
        return [np.asarray(g.coords) for g in shapely.get_parts(rest) if g.geom_type == "LineString" and g.length > 2.0]

    def save(self, path, extra=None):
        """검사(Tools/check/roads.py)가 읽는 기록."""
        os.makedirs(os.path.dirname(path), exist_ok=True)
        keys = ("p", "z", "s", "left", "right", "width", "half", "mat", "order", "way", "kind", "info")
        with open(path, "wb") as f:
            pickle.dump(dict(strips=[{k: st[k] for k in keys} for st in self.strips], tris=self.tris, uvs=self.uvs, tri_strip=self.tri_strip,
                             tri_quad=self.tri_quad, extra=extra or {}), f)


def atlas_uv(detail, u, s):
    """재질 번호(materials.DETAIL)와 띠의 UV 에서 텍스처 좌표. 셰이더(TwinDetailShader.h)와 같은 계산이다."""
    A = ATLAS
    u, s = np.asarray(u, float), np.asarray(s, float)
    f = np.mod(s / A["tile"], 1.0)
    if detail in (16, 17):                                          # 보도. 16 은 연석이 u = 0 쪽, 17 은 u = 1 쪽
        x = (u if detail == 16 else 1.0 - u) * WALK_WIDTH
        curb = x < CURB
        ua = np.where(curb, A["curb"][0] + x / CURB * (A["curb"][1] - A["curb"][0]),
                      A["walk"][0] + (x - CURB) / (WALK_WIDTH - CURB) * (A["walk"][1] - A["walk"][0]))
        return ua, np.where(curb, f, f * A["walk_v"])
    bits = detail - 32
    lanes, one = bits & 15, bool(bits & 16)
    if lanes == 0:                                                  # 차선 없는 길: 가장자리 쪽 맨 아스팔트를 좌우로 뒤집어 쓴다
        return A["edge"][0] + (1.0 - np.abs(2.0 * u - 1.0)) * 0.095, f * A["v_tile"]
    t = u * lanes
    k = np.clip(np.round(t), 0, lanes)
    mid = lanes if one else (lanes + 1) // 2
    ua = np.where(k == 0, A["edge"][0] + t * A["lane"],
                  np.where(k == lanes, A["edge"][1] - (lanes - t) * A["lane"],
                           np.where(~np.bool_(one) & (k == mid), A["center"] + (t - k) * A["lane"],
                                    np.where(k < mid, A["dash"][0], A["dash"][1]) + (t - k) * A["lane"])))
    return ua, f * A["v_tile"]


def _shape(st):
    """띠의 양 가장자리. 끝 법선(caps)이 있으면 그쪽으로 비스듬히 자른다."""
    p = st["p"]
    d = np.diff(p, axis=0)
    d /= np.maximum(np.hypot(*d.T), 1e-9)[:, None]
    t = np.vstack([d[:1], (d[:-1] + d[1:]) / 2, d[-1:]])
    t /= np.maximum(np.hypot(*t.T), 1e-9)[:, None]
    nl = np.c_[-t[:, 1], t[:, 0]]
    half = st["half"].copy()
    for k, n in zip((0, -1), st["caps"]):
        if n is not None:
            n = np.asarray(n, float)
            half[k] = half[k] / max(float(n @ nl[k]), 0.6)
            nl[k] = n
    st["left"], st["right"] = p + nl * half[:, :1], p - nl * half[:, 1:]


def _height(quad, z0, z1, at):
    """네모 (n, 4, 2) 의 노면이 점 at (n, 2) 에서 갖는 높이. 네모를 메시와 같이 삼각형 둘 (L0, R0, R1), (L0, R1, L1) 로 보고 그 평면에서 잰다.
    그래야 자른 조각과 맞닿은 길의 면이 어긋나지 않는다."""
    l0, r0, l1, r1 = quad[:, 0], quad[:, 1], quad[:, 2], quad[:, 3]
    dg = r1 - l0
    side = dg[:, 0] * (at[:, 1] - l0[:, 1]) - dg[:, 1] * (at[:, 0] - l0[:, 0])
    ref = dg[:, 0] * (r0[:, 1] - l0[:, 1]) - dg[:, 1] * (r0[:, 0] - l0[:, 0])
    first = side * ref >= 0                                         # 대각선에서 R0 쪽
    b = np.where(first[:, None], r0, r1)                            # 삼각형 (L0, b, c), 높이 (z0, zb, z1)
    c = np.where(first[:, None], r1, l1)
    zb = np.where(first, z0, z1)
    e1, e2, e = b - l0, c - l0, at - l0
    den = e1[:, 0] * e2[:, 1] - e1[:, 1] * e2[:, 0]
    ok = np.abs(den) > 1e-9
    den = np.where(ok, den, 1.0)
    u = (e[:, 0] * e2[:, 1] - e[:, 1] * e2[:, 0]) / den
    v = (e1[:, 0] * e[:, 1] - e1[:, 1] * e[:, 0]) / den
    m0, m1 = (l0 + r0) / 2, (l1 + r1) / 2                           # 납작한 삼각형이면 가운데 선을 따라 잰다
    d = m1 - m0
    t = np.clip(((at - m0) * d).sum(axis=1) / np.maximum((d * d).sum(axis=1), 1e-12), 0.0, 1.0)
    h = np.where(ok, z0 + (zb - z0) * u + (z1 - z0) * v, z0 + (z1 - z0) * t)
    return np.clip(h, np.minimum(z0, z1), np.maximum(z0, z1))      # 접힌 네모에서 평면을 밖으로 늘이면 값이 튄다


def _grade(s, z, steep=0.3, reach=15.0, most=3.0):
    """길을 따라 기울기가 steep 을 넘지 않게 꺼진 자리를 올린다. 땅이 몇 미터 사이에 꺼지는 자리에서 노면이 벼랑처럼 서지 않는다."""
    if len(z) < 2:
        return z
    gap = np.abs(s[:, None] - s[None, :])
    up = np.where(gap < reach, z[None, :] - steep * gap, -np.inf).max(axis=1) - z      # reach 안의 좁게 꺼진 자리만. 긴 비탈은 그대로 둔다
    return z + np.clip(up, 0.0, most)


def _lean(tri, pts):
    """삼각형 (n, 3, 3) 에서 점 (n, 2) 에 가장 가까운 자리의 높이. 점이 삼각형 밖이면 가장 가까운 변 위의 높이다.
    (무게중심 좌표를 잘라 쓰면 가는 삼각형에서 값이 튄다)"""
    a, b, c = tri[:, 0], tri[:, 1], tri[:, 2]
    d = (b[:, 1] - c[:, 1]) * (a[:, 0] - c[:, 0]) + (c[:, 0] - b[:, 0]) * (a[:, 1] - c[:, 1])
    flat = np.abs(d) < 1e-9
    d = np.where(flat, 1.0, d)
    w0 = ((b[:, 1] - c[:, 1]) * (pts[:, 0] - c[:, 0]) + (c[:, 0] - b[:, 0]) * (pts[:, 1] - c[:, 1])) / d
    w1 = ((c[:, 1] - a[:, 1]) * (pts[:, 0] - c[:, 0]) + (a[:, 0] - c[:, 0]) * (pts[:, 1] - c[:, 1])) / d
    w2 = 1 - w0 - w1
    inside = ~flat & (w0 >= 0) & (w1 >= 0) & (w2 >= 0)
    z = w0 * a[:, 2] + w1 * b[:, 2] + w2 * c[:, 2]
    best = np.full(len(tri), np.inf)
    for p, q in ((a, b), (b, c), (c, a)):
        e = q[:, :2] - p[:, :2]
        t = np.clip(((pts - p[:, :2]) * e).sum(axis=1) / np.maximum((e * e).sum(axis=1), 1e-18), 0.0, 1.0)
        gap = np.linalg.norm(p[:, :2] + e * t[:, None] - pts, axis=1)
        m = ~inside & (gap < best)
        z = np.where(m, p[:, 2] + (q[:, 2] - p[:, 2]) * t, z)
        best = np.where(m, gap, best)
    return z


def _clip(ring, level, sign):
    """둘레 (n, 3: x, y, 값) 에서 sign * (값 - level) > 0 인 쪽만 남긴다. 변을 따라 값이 곧게 변한다고 본다."""
    out = []
    n = len(ring)
    for i in range(n):
        a, b = ring[i], ring[(i + 1) % n]
        fa, fb = sign * (a[2] - level), sign * (b[2] - level)
        if fa > 0:
            out.append(a)
        if (fa > 0) != (fb > 0):
            out.append(a + (b - a) * (fa / (fa - fb)))
    return np.array(out).reshape(-1, 3)


def _signed(c):
    return 0.5 * float((c[1, 0] - c[0, 0]) * (c[2, 1] - c[0, 1]) - (c[2, 0] - c[0, 0]) * (c[1, 1] - c[0, 1]))
