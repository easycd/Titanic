"""수출 선적부두의 야적장. 주차 칸, 안벽, 자동차 운반선 자리를 정한다.

구역 윤곽과 운반선 자리는 위성 사진에서 읽은 것이고(공장 좌표, m), 칸 배치는 그 안을 규칙적으로 채운 것이다.
실제 야적장처럼 통로 없이 앞뒤로 붙여 세우는 블록 주차다. 띠(band) 하나가 통로와 통로 사이의 블록이고,
열(column) 하나에 DEPTH 대가 한 줄로 선다. 칸 번호는 "구역+띠-열-순번" (예: B03-112-5) 이다.

    zones[].bands[].cols[] = [x, y, n]   첫 칸 중심과 칸 수. 다음 칸은 띠의 안쪽 방향(yaw + 90도)으로 PITCH 씩.
"""
import gzip
import json
import math
import os

import numpy as np

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))

SLOT_W = 2.75           # 열 간격. GV90 전폭 2.03 m 에 문 열 틈
PITCH = 5.60            # 앞뒤 간격. 전장 5.285 m
DEPTH = 8               # 한 열에 서는 대수
AISLE = 7.0             # 띠 사이 통로
QUAY_STRIP = 14.0       # 안벽 가장자리 작업 띠

# 구역: 윤곽(반시계 아님, 순서만 맞으면 된다), 띠가 뻗는 방향(도)
ZONES = [
    dict(id="A", name="부두 안벽 야적장", yaw=-12.0,
         polygon=[(2991.8, -191.8), (3123.5, -208.2), (3358.8, -243.5), (3488.2, -292.9), (3617.6, -349.4), (3829.4, -384.7),
                  (3852.9, -503.0), (3023.5, -264.7)]),
    dict(id="B", name="부두 뒤 대형 야적장", yaw=0.0,
         polygon=[(3376.5, 182.4), (3694.1, 182.4), (3700.0, 127.1), (3888.2, 118.8), (3882.4, 32.9), (3815.3, -10.6),
                  (3752.9, -57.6), (3705.9, -116.5), (3664.7, -172.9), (3594.1, -216.5), (3564.7, -234.1), (3376.5, -234.1)]),
    dict(id="C", name="강변 야적 구역", yaw=0.0,
         polygon=[(2300.0, -150.0), (2955.0, -150.0), (2955.0, -90.0), (2300.0, -90.0)]),
]
SIM_BANDS = {"B": (1, 2, 3)}        # EV 공장 차량에 비워 두는 띠. 나머지는 다른 공장 차량이 서 있는 것으로 본다 (가정)

QUAY = [(3023.5, -264.7), (3911.8, -452.9)]          # 안벽선 (지도의 해안선)
SHIP = dict(length=200.0, beam=32.3, gap=3.0)        # 6,500대급 자동차 운반선. 안벽에서 gap 만큼 띄운다
# 안벽선 시작점에서 배 중심까지의 거리(사진에 접안해 있던 두 자리)와 선체 도색
BERTHS = [("S1", 125.0, "glovis"), ("S2", 395.0, "eukor")]
GATE = (3347.4, -144.0)                              # EV 공장에서 오는 구내 도로가 야적장에 닿는 곳
ROUTE_FROM = (954.8, 14.0)                           # EV 공장 3동 동쪽


def _inside(poly, x, y):
    """점들이 다각형 안인가."""
    p = np.asarray(poly, float)
    x, y = np.asarray(x, float), np.asarray(y, float)
    out = np.zeros(x.shape, bool)
    for (x0, y0), (x1, y1) in zip(p, np.roll(p, -1, axis=0)):
        cross = ((y0 > y) != (y1 > y)) & (x < (x1 - x0) * (y - y0) / (y1 - y0 + 1e-12) + x0)
        out ^= cross
    return out


def _seg_dist(px, py, a, b):
    """점들에서 선분 a-b 까지의 거리."""
    a, b = np.asarray(a, float), np.asarray(b, float)
    d = b - a
    t = np.clip(((px - a[0]) * d[0] + (py - a[1]) * d[1]) / max(float(d @ d), 1e-9), 0.0, 1.0)
    return np.hypot(px - a[0] - t * d[0], py - a[1] - t * d[1])


def _geo():
    with gzip.open(os.path.join(ROOT, "Tools", "geo", "ulsan.json.gz"), "rt", encoding="utf-8") as f:
        return json.load(f)


def _blocked(data, box):
    """건물과 길 때문에 못 쓰는 자리인지 알려 주는 함수."""
    x0, y0, x1, y1 = box
    hit = lambda p: any(x0 - 30 < q[0] < x1 + 30 and y0 - 30 < q[1] < y1 + 30 for q in p)
    walls = [np.asarray(b["p"], float) for b in data["buildings"] if hit(b["p"])]
    roads = [(np.asarray(r["p"], float), 3.6 if r["c"] == "service" else 9.0) for r in data["roads"]
             if r["c"] not in ("footway", "path", "cycleway", "steps", "pedestrian", "track") and hit(r["p"])]

    def test(x, y):
        bad = np.zeros(x.shape, bool)
        for p in walls:
            bad |= _inside(p, x, y)
            for a, b in zip(p, np.roll(p, -1, axis=0)):
                bad |= _seg_dist(x, y, a, b) < 3.0
        for p, half in roads:
            for a, b in zip(p[:-1], p[1:]):
                bad |= _seg_dist(x, y, a, b) < half + 1.6
        return bad
    return test


def _zone(z, data):
    poly = np.asarray(z["polygon"], float)
    a = math.radians(z["yaw"])
    u, v = np.array([math.cos(a), math.sin(a)]), np.array([-math.sin(a), math.cos(a)])
    pu, pv = poly @ u, poly @ v
    blocked = _blocked(data, (poly[:, 0].min(), poly[:, 1].min(), poly[:, 0].max(), poly[:, 1].max()))
    bands = []
    v0 = pv.min() + 2.0
    while v0 + PITCH * 2 < pv.max():
        us = np.arange(pu.min() + SLOT_W, pu.max(), SLOT_W)
        k = np.arange(DEPTH)
        cu, ck = np.meshgrid(us, k, indexing="ij")
        cv = v0 + PITCH / 2 + ck * PITCH
        ok = np.ones(cu.shape, bool)
        for du, dv in ((0, 0), (-1, -1), (1, -1), (1, 1), (-1, 1)):         # 중심과 네 귀퉁이
            x = (cu + du * SLOT_W / 2) * u[0] + (cv + dv * PITCH / 2) * v[0]
            y = (cu + du * SLOT_W / 2) * u[1] + (cv + dv * PITCH / 2) * v[1]
            ok &= _inside(poly, x, y) & ~blocked(x, y)
            if z["id"] == "A":
                ok &= _seg_dist(x, y, *QUAY) > QUAY_STRIP
        cols = []
        for i in range(len(us)):
            run = np.nonzero(ok[i])[0]
            if len(run) == 0:
                continue
            best = max(np.split(run, np.nonzero(np.diff(run) > 1)[0] + 1), key=len)       # 가장 긴 연속 구간
            if len(best) < 2:
                continue
            c = us[i] * u + (v0 + PITCH / 2 + best[0] * PITCH) * v
            cols.append([round(float(c[0]), 2), round(float(c[1]), 2), int(len(best))])
        if cols:
            n = len(bands) + 1
            bands.append(dict(id=n, use="sim" if n in SIM_BANDS.get(z["id"], ()) else "static", cols=cols))
        v0 += DEPTH * PITCH + AISLE
    return dict(id=z["id"], name=z["name"], yaw=z["yaw"], polygon=[list(p) for p in z["polygon"]], bands=bands)


def _route(data):
    """EV 공장에서 야적장 입구까지, 지도의 구내 도로를 따라가는 가장 짧은 길."""
    import heapq
    graph = {}
    for r in data["roads"]:
        if r["c"] != "service":
            continue
        for a, b in zip(r["p"][:-1], r["p"][1:]):
            ka, kb = (round(a[0], 1), round(a[1], 1)), (round(b[0], 1), round(b[1], 1))
            w = math.hypot(a[0] - b[0], a[1] - b[1])
            graph.setdefault(ka, []).append((kb, w))
            graph.setdefault(kb, []).append((ka, w))
    nodes = np.array(list(graph))
    near = lambda q: tuple(nodes[np.argmin(np.hypot(nodes[:, 0] - q[0], nodes[:, 1] - q[1]))])
    s, t = near(ROUTE_FROM), near(GATE)
    dist, prev, heap = {s: 0.0}, {}, [(0.0, s)]
    while heap:
        d, n = heapq.heappop(heap)
        if n == t:
            break
        if d > dist[n]:
            continue
        for m, w in graph[n]:
            if d + w < dist.get(m, 1e18):
                dist[m], prev[m] = d + w, n
                heapq.heappush(heap, (d + w, m))
    if t not in dist:
        return [], 0.0
    path = [t]
    while path[-1] != s:
        path.append(prev[path[-1]])
    return [[float(x), float(y)] for x, y in path[::-1]], round(dist[t], 1)


def ships():
    q0, q1 = np.asarray(QUAY[0]), np.asarray(QUAY[1])
    u = (q1 - q0) / np.linalg.norm(q1 - q0)
    out = np.array([u[1], -u[0]])                                           # 물 쪽
    yaw = math.degrees(math.atan2(-u[1], -u[0]))                            # 뱃머리를 상류로 두고 우현을 안벽에 댄다
    res = []
    for sid, along, livery in BERTHS:
        c = q0 + u * along + out * (SHIP["gap"] + SHIP["beam"] / 2)
        res.append(dict(id=sid, x=round(float(c[0]), 2), y=round(float(c[1]), 2), yaw=round(yaw, 3), length=SHIP["length"], beam=SHIP["beam"], livery=livery))
    return res


def slots(yard):
    """모든 칸을 (번호, 구역, 띠, 열, 순번, x, y, 차 방향, 용도) 로 푼다. C++ 의 FVehicleLog::LoadYard 와 같은 규칙."""
    pitch = yard["slot"]["pitch"]
    for z in yard["zones"]:
        a = math.radians(z["yaw"] + 90.0)
        dx, dy = math.cos(a) * pitch, math.sin(a) * pitch
        for b in z["bands"]:
            for ci, (x, y, n) in enumerate(b["cols"], 1):
                for k in range(n):
                    yield (f"{z['id']}{b['id']:02d}-{ci:03d}-{k + 1}", z["id"], b["id"], ci, k + 1, x + dx * k, y + dy * k, z["yaw"] + 90.0, b["use"])


def build():
    data = _geo()
    route, length = _route(data)
    yard = dict(
        frame=dict(lat0=data["frame"]["lat0"], lon0=data["frame"]["lon0"], az=data["frame"]["az"]),
        slot=dict(width=SLOT_W, pitch=PITCH, depth=DEPTH),
        zones=[_zone(z, data) for z in ZONES],
        quay=dict(line=[list(q) for q in QUAY], strip=QUAY_STRIP),
        ships=ships(),
        gate=list(GATE),
        route=route,
        route_length=length,
    )
    return yard


if __name__ == "__main__":
    y = build()
    for z in y["zones"]:
        for b in z["bands"]:
            print(z["id"], b["id"], b["use"], "열", len(b["cols"]), "칸", sum(c[2] for c in b["cols"]))
    print("전체 칸", sum(1 for _ in slots(y)), " 경로", y["route_length"], "m")
