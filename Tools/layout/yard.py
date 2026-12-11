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
# 배 안 (수면에서 잰 높이, m). 차는 선미 문으로 주갑판(sill)에 들어와 뱃전의 경사로로 위아래 갑판에 간다.
# 이 급의 배는 갑판이 12~13층이다. 물에 잠기는 아래 두 층은 만들지 않았고, 층 높이는 공개 도면이 없어 정한 값이다 (추정)
SHIP_IN = dict(sill=5.2, door=[8.0, 4.8], ramp_aft=18.0, top=28.0,
               decks=[0.2, 2.7, 5.2, 10.2, 12.7, 15.2, 17.7, 20.2, 22.7, 25.2])
# 안벽선 시작점에서 배 중심까지의 거리(사진에 접안해 있던 두 자리)와 선체 도색
BERTHS = [("S1", 125.0, "glovis"), ("S2", 395.0, "eukor")]
GATE = (3347.4, -144.0)                              # EV 공장에서 오는 구내 도로가 야적장에 닿는 곳
# 완성차가 달리는 길. 지도에 없는 구간은 직접 정했다 (추정)
LEAD_OUT = [(-9.0, 97.5), (-26.0, 97.5), (-26.0, -24.0)]   # 서쪽 벽 출구에서 남쪽 구내 도로로. 서쪽 작은 건물을 피해 간다
SOUTH_ROAD = ((-28.0, -51.0), (1189.0, 22.0))        # 부지 남쪽 2차로 구내 도로와 그 끝의 순환로 북쪽
LOOP_LINK = [(1232.0, 30.0)]                         # 순환로에서 동쪽 구내 도로로 건너가는 곳
EAST_ROAD = (1268.0, 24.0)                           # 아산로와 나란한 구내 도로의 시작

# 완성차를 넘겨받는 흐름. 작업자가 몰고 온 차를 야적장 입구 안쪽 인계 자리에 세우면 주차 로봇이 칸까지 옮기고,
# 작업자는 셔틀을 타고 공장으로 돌아간다. 자리와 대수는 정한 값이다 (추정)
LANE = 1.75                                          # 차로 중심이 도로 중심에서 떨어진 거리 (우측통행)
DOOR = (-9.0, 97.5, 180.0)                           # 라인을 나온 차가 서는 자리와 방향
BAY_X, BAYS_Y = 3358.0, (-148.0, -144.0, -140.0)     # 인계 자리 (차는 동쪽을 보고 선다)
SERVICE_X = 3363.5                                   # 로봇이 대기 자리와 인계 자리를 오가는 길
CORRIDOR = (3366.75, 3370.25)                        # 통로로 가는 남북 길의 남행, 북행 차로
HOME_X, HOME_Y0, HOME_PITCH, ROBOTS = 3358.0, -156.0, 2.6, 10      # 로봇은 앞뒤 축에 한 대씩, 두 대가 한 조다
STUB = 44.0                                          # 입구를 지나 북쪽으로 더 그리는 도로 (셔틀 정류장과 회차)

# 선적. 주차 로봇이 칸에서 꺼낸 차를 든 채 선적 도로로 아산로를 건너 부두 안벽 야적장의 통로를 지나고,
# 선미 램프로 운반선 주갑판에 올라 줄 맨 안쪽부터 세운 뒤 빈 채로 돌아온다. 자리와 길, 지역 순서는 정한 값이다 (추정)
LOAD_START = -186.0                                  # 통로로 가는 남북 길이 선적 도로로 이어지는 곳 (y)
LOAD_CROSS = (3362.5, -231.0)                        # 아산로를 건너기 직전
LOAD_WIDTH = 6.8                                     # 선적 도로의 폭 (왕복 2차로). 부두 야적장의 통로 폭에 맞췄다
LOAD_LANE = 1.6                                      # 차로 중심이 도로 중심에서 떨어진 거리
LOAD_CLEAR = 3.45                                    # 선적 도로 중심에서 이만큼 안에는 칸을 두지 않는다
# order: 먼저 싣는 지역부터. 나중에 내릴 차를 먼저 실어 안쪽에 둔다. ship: 생산계획서에 배가 적혀 있지 않은 차를 싣는 배
LOAD = dict(ship="S2", order=["미국", "유럽", "중동"], approach=14.0)
# 갑판에 차를 세우는 줄. 주갑판은 선미 문 바로 안쪽이 가로 통로이고, 줄은 거기서 뱃머리 쪽으로 뻗는다.
# lanes: 배 중심선에서 안벽 쪽으로 잰 줄의 자리. 기둥(±6.78)과 기관실 통풍 구획, 안벽 반대쪽 뱃전의 경사로를 피했다
# 다른 층은 배 가운데(mid)에 가로 통로를 두고 줄이 뱃머리 쪽(fore 대)과 선미 쪽(aft 대)으로 뻗는다.
# 안벽 반대쪽 뱃전은 층 사이 경사로(strip)와 그 경사로를 돌아가는 길(bypass)이라 차를 세우지 않는다.
# 실제 6,500대급 배는 소형차(4.1 x 1.6 m) 기준으로 그만큼 싣는다. GV90(5.2 x 2.0 m)은 로봇이 다닐 통로까지 두면 층마다 150대쯤이다 (추정)
DECK = dict(aisle=6.0, first=8.0, count=26, lanes=[-1.0, 1.75, 4.5, 8.6, 11.35, 14.1],
            mid=-5.0, mid_first=6.5, fore=9, aft=15, bypass=-8.85, turn=4.5)
SHUTTLE_STOP = 14.0                                  # 입구에서 셔틀 정류장까지
SHUTTLES, SEATS, DRIVERS = 3, 6, 24
DRIVE = dict(speed=30.0 / 3.6, accel=1.2, board=6.0)                 # 구내 도로 제한 속도, 가감속, 타고 출발하기까지
ROBOT = dict(axle=3.245 / 2, speed=2.5, speed_empty=3.0, speed_slot=1.2, speed_under=1.0, turn=5.0, turn_empty=3.0, grip=3.0, lift=2.0,
             lift_height=0.06, clear_loaded=[6.1, 2.6], clear_empty=[5.0, 1.8])   # 속도 m/s, 제자리 90도 회전과 집기·들기 시간 s
FACTORY_STOP_Y = 40.0                                # 공장 쪽 셔틀 정류장 (출구 앞 남북 도로 위)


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
    cuts = [load_line(s["id"])[::2] for s in ships()] if z["id"] == "A" else []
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
                for cut in cuts:                                              # 선적 도로가 지나갈 틈
                    for a_, b_ in zip(cut[:-1], cut[1:]):
                        ok &= _seg_dist(x, y, a_, b_) > LOAD_CLEAR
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


def _follow(data, start, goal):
    """지도의 구내 도로를 따라 start 근처에서 goal 근처까지 가는 가장 짧은 길."""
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
    near = lambda q: tuple(float(v) for v in nodes[np.argmin(np.hypot(nodes[:, 0] - q[0], nodes[:, 1] - q[1]))])
    s, t = near(start), near(goal)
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
        raise RuntimeError(f"구내 도로가 이어지지 않는다: {start} -> {goal}")
    path = [t]
    while path[-1] != s:
        path.append(prev[path[-1]])
    return path[::-1]


def _fillet(pts, radius):
    """꺾이는 곳을 원호로 둥글린다. 반지름은 앞뒤 구간 길이가 허락하는 만큼만."""
    p = [np.asarray(q, float) for q in pts]
    out = [p[0]]
    for a, b, c in zip(p[:-2], p[1:-1], p[2:]):
        u, v = a - b, c - b
        lu, lv = np.linalg.norm(u), np.linalg.norm(v)
        u, v = u / lu, v / lv
        turn = math.pi - math.acos(max(-1.0, min(1.0, float(u @ v))))
        if turn < math.radians(2.0):
            out.append(b)
            continue
        cut = min(radius * math.tan(turn / 2), lu * 0.5, lv * 0.5)
        r = cut / math.tan(turn / 2)
        t0, t1 = b + u * cut, b + v * cut
        bis = (u + v) / np.linalg.norm(u + v)
        center = b + bis * (r / math.cos(turn / 2))
        a0 = math.atan2(*(t0 - center)[::-1])
        a1 = math.atan2(*(t1 - center)[::-1])
        da = (a1 - a0 + math.pi) % (2 * math.pi) - math.pi
        n = max(2, int(abs(da) / math.radians(3.0)) + 1)                  # 원호는 3도 이하로 쪼갠다
        for k in range(n + 1):
            ang = a0 + da * k / n
            out.append(center + r * np.array([math.cos(ang), math.sin(ang)]))
    out.append(p[-1])
    return out


def _route(data):
    """의장 건물의 완성차 출구에서 야적장 입구까지 차가 달리는 길의 중심선.

    지도의 구내 도로를 따라가되, 지도에서 끊겨 있는 세 곳(출구 앞, 남쪽 도로로 내려가는 곳, 순환로 동쪽)은 직접 이었다.
    """
    pts = list(LEAD_OUT)
    pts += _follow(data, SOUTH_ROAD[0], SOUTH_ROAD[1])
    pts += list(LOOP_LINK)
    pts += _follow(data, EAST_ROAD, GATE)
    clean = [np.asarray(pts[0], float)]
    for q in pts[1:]:
        if np.linalg.norm(np.asarray(q, float) - clean[-1]) > 1.5:
            clean.append(np.asarray(q, float))
    line = list(_dense(smooth_line(clean, floor=10.0, dev=1.0)))
    length = float(sum(np.linalg.norm(b - a) for a, b in zip(line[:-1], line[1:])))
    return [[round(float(x), 2), round(float(y), 2)] for x, y in line], round(length, 1)


def _dense(pts, step=6.0):
    """꼭짓점은 그대로 두고 긴 구간만 step 이하로 나눈다."""
    out = [np.asarray(pts[0], float)]
    for q in pts[1:]:
        q = np.asarray(q, float)
        k = max(1, int(math.ceil(np.linalg.norm(q - out[-1]) / step)))
        a = out[-1]
        out += [a + (q - a) * (i + 1) / k for i in range(k)]
    return np.array(out)


def _offset(p, d):
    """진행 방향 오른쪽으로 d 만큼 옮긴 선."""
    t = np.diff(p, axis=0)
    t /= np.maximum(np.linalg.norm(t, axis=1), 1e-9)[:, None]
    m = np.vstack([t[:1], t[:-1] + t[1:], t[-1:]])
    m /= np.maximum(np.linalg.norm(m, axis=1), 1e-9)[:, None]
    cos = np.clip(np.einsum("ij,ij->i", m, np.vstack([t[:1], t])), 0.5, 1.0)          # 꺾인 곳에서 폭이 줄지 않게
    return p + np.c_[m[:, 1], -m[:, 0]] * (d / cos)[:, None]


def _length(p):
    return float(np.linalg.norm(np.diff(np.asarray(p, float), axis=0), axis=1).sum())


def _rounded(pts, radius):
    return np.array(_fillet([np.asarray(q, float) for q in pts], radius))


def _thin(p, tol):
    """선에서 tol 안쪽으로만 벗어나는 중간 점을 뺀다 (양 끝은 남긴다)."""
    keep = np.zeros(len(p), bool)
    keep[[0, -1]] = True
    stack = [(0, len(p) - 1)]
    while stack:
        i, j = stack.pop()
        if j - i < 2:
            continue
        a, d = p[i], p[j] - p[i]
        ld = float(np.linalg.norm(d))
        q = p[i + 1:j] - a
        dist = np.abs(q[:, 0] * d[1] - q[:, 1] * d[0]) / ld if ld > 1e-9 else np.linalg.norm(q, axis=1)
        k = int(dist.argmax())
        if dist[k] > tol:
            keep[i + 1 + k] = True
            stack += [(i, i + 1 + k), (i + 1 + k, j)]
    return p[keep]


def smooth_line(pts, floor=6.0, dev=1.5, thin=0.25):
    """지도에서 읽은 꺾인 선을 매끄러운 곡선으로 바꾼다. 꺾이는 점마다 앞뒤 구간의 절반까지 써서 원호로 둥글리되,
    원래 선에서 dev 넘게 벗어나지 않게 반지름을 줄인다 (floor 보다 작게는 줄이지 않는다). 양 끝점은 그대로다.
    촘촘히 찍힌 점은 먼저 솎는다. 그대로 두면 구간이 짧아 원호가 들어갈 자리가 없다."""
    p = [np.asarray(pts[0], float)]
    for q in pts[1:]:
        q = np.asarray(q, float)
        if np.linalg.norm(q - p[-1]) > 0.05:
            p.append(q)
    if len(p) > 2 and thin > 0:
        p = list(_thin(np.array(p), thin))
    if len(p) < 3:
        return np.array(p)
    out = [p[0]]
    for a, b, c in zip(p[:-2], p[1:-1], p[2:]):
        u, v = a - b, c - b
        lu, lv = np.linalg.norm(u), np.linalg.norm(v)
        u, v = u / lu, v / lv
        turn = math.pi - math.acos(max(-1.0, min(1.0, float(u @ v))))
        if turn < math.radians(0.5) or turn > math.radians(150.0):          # 곧거나, 되돌아 꺾이는 곳은 그대로 둔다
            out.append(b)
            continue
        h = turn / 2
        radius = max(floor, dev / (1.0 / math.cos(h) - 1.0))
        cut = min(radius * math.tan(h), lu * 0.5, lv * 0.5)
        r = cut / math.tan(h)
        t0, t1 = b + u * cut, b + v * cut
        bis = (u + v) / np.linalg.norm(u + v)
        center = b + bis * (r / math.cos(h))
        a0 = math.atan2(*(t0 - center)[::-1])
        a1 = math.atan2(*(t1 - center)[::-1])
        da = (a1 - a0 + math.pi) % (2 * math.pi) - math.pi
        n = max(1, int(math.ceil(abs(da) / math.radians(2.5))))
        for k in range(n + 1):
            ang = a0 + da * k / n
            q = center + r * np.array([math.cos(ang), math.sin(ang)])
            if np.linalg.norm(q - out[-1]) > 0.02:
                out.append(q)
    if np.linalg.norm(p[-1] - out[-1]) > 0.02:
        out.append(p[-1])
    return np.array(out)


def flow(route, zones):
    """인계 구역, 주차 로봇, 셔틀, 운전 작업자가 쓰는 자리와 길 (평면 좌표). 높이는 모델을 만들 때 붙인다."""
    c = np.asarray(route, float)
    d = (c[-1] - c[-2]) / np.linalg.norm(c[-1] - c[-2])
    right = np.array([d[1], -d[0]])
    road = np.vstack([c, _dense([c[-1], c[-1] + d * STUB])[1:]])                      # 도로 중심선: 입구를 지나 정류장까지
    out_lane, back_lane = _offset(road, LANE), _offset(road, -LANE)[::-1]
    gate = lambda t, n: c[-1] + d * t + right * n

    drive = []                                                                        # 인계 자리마다 차가 달리는 길
    head = np.vstack([[DOOR[:2], (DOOR[0] - 3.0, DOOR[1])], out_lane[np.argmax(out_lane[:, 0] < DOOR[0] - 11.0):]])
    for y in BAYS_Y:
        k = int(np.argmax((head[:, 0] > 3300.0) & (head[:, 1] > y - 6.5)))
        a, b = head[k - 1], head[k]
        corner = a + (b - a) * (y - a[1]) / (b[1] - a[1])
        drive.append(np.vstack([head[:k], _rounded([head[k - 1], corner, (BAY_X, y)], 5.0)[1:]]))

    # 셔틀이 도는 길: 야적장 정류장 -> 회차 -> 공장 정류장 -> 회차 -> 야적장 정류장
    k0 = int(np.argmax((out_lane[:, 0] > 3300.0) & ((out_lane - c[-1]) @ d > SHUTTLE_STOP)))
    turn_y = _rounded([gate(20.0, LANE), gate(30.0, 10.0), gate(42.0, 10.0), gate(42.0, -LANE), gate(30.0, -LANE)], 5.0)
    south = back_lane[(back_lane - c[-1]) @ d < 29.0]
    k1 = int(np.argmax((south[:, 0] < 0.0) & (south[:, 1] > FACTORY_STOP_Y + 6.0)))    # 공장 앞 남북 도로를 북쪽으로 오르다 멈춘다
    x_up, x_down = south[k1, 0], out_lane[np.argmax((out_lane[:, 0] < -20.0) & (out_lane[:, 1] < 60.0)), 0]
    turn_f = _rounded([(x_up, FACTORY_STOP_Y + 6.0), (x_up + 5.75, FACTORY_STOP_Y + 14.0), (x_up + 5.75, FACTORY_STOP_Y + 26.0),
                       (x_down, FACTORY_STOP_Y + 26.0), (x_down, FACTORY_STOP_Y + 14.0)], 4.5)
    north = out_lane[(out_lane[:, 0] > -20.0) | (out_lane[:, 1] < FACTORY_STOP_Y + 13.0)]
    north = north[np.argmax(north[:, 1] < FACTORY_STOP_Y + 13.0):]
    loop = np.vstack([out_lane[k0 - 1:k0], turn_y, south[1:k1], turn_f, north[:np.argmax((north - c[-1]) @ d > SHUTTLE_STOP - 0.5) + 1]])
    loop[0] = gate(SHUTTLE_STOP, LANE)
    loop = np.vstack([loop, loop[:1]])                                                # 닫힌 길
    loop = loop[np.r_[True, np.linalg.norm(np.diff(loop, axis=0), axis=1) > 0.3]]
    seg = np.r_[0.0, np.cumsum(np.linalg.norm(np.diff(loop, axis=0), axis=1))]
    kf = int(np.argmin(np.hypot(loop[:, 0] - x_up, loop[:, 1] - FACTORY_STOP_Y)))
    km = kf + int(np.argmax((np.abs(loop[kf:, 0] - x_down) < 0.05) & (loop[kf:, 1] < FACTORY_STOP_Y + 21.0)))   # 회차를 마치고 나가는 차로에 드는 곳
    stop_y, stop_f = gate(SHUTTLE_STOP, LANE), loop[kf]

    bands = []                                                                        # EV 공장용 띠와 그 위아래 통로
    for z in zones:
        zb = sorted(z["bands"], key=lambda b: min(col[1] for col in b["cols"]))
        edge = [(min(col[1] for col in b["cols"]) - PITCH / 2, max(col[1] + (col[2] - 1) * PITCH for col in b["cols"]) + PITCH / 2) for b in zb]
        for i, b in enumerate(zb):
            if b["use"] != "sim":
                continue
            lo = (edge[i - 1][1] + edge[i][0]) / 2 if i > 0 and edge[i][0] - edge[i - 1][1] > 4.0 else None
            hi = (edge[i][1] + edge[i + 1][0]) / 2 if i + 1 < len(zb) and edge[i + 1][0] - edge[i][1] > 4.0 else None
            bands.append(dict(zone=z["id"], band=b["id"], y0=round(edge[i][0], 2), y1=round(edge[i][1], 2),
                              south=None if lo is None else round(lo, 2), north=None if hi is None else round(hi, 2)))
    r2 = lambda p: [[round(float(x), 2), round(float(y), 2)] for x, y in p]
    walk_x = 3353.0

    load_ways, load_ships, first = [], [], None                                       # 선적 도로와, 배마다 로봇이 가고 오는 길
    for sid in [LOAD["ship"]] + [s for s, _, _ in BERTHS if s != LOAD["ship"]]:
        lr = load_road(sid)
        line = load_line(sid)
        on_quay = _seg_dist(line[:, 0], line[:, 1], *QUAY) < QUAY_STRIP + 0.5
        way = line[:int(np.argmax(on_quay)) if on_quay.any() else len(line)]
        if first is None:
            first = way
        else:                                                                         # 먼저 그린 길에서 갈라지는 데부터
            far = np.array([float(np.hypot(first[:, 0] - x, first[:, 1] - y).min()) for x, y in way]) > 0.5
            way = way[max(int(np.argmax(far)) - 2, 0):]
        load_ways.append(way)
        r4 = lambda v: [round(float(c), 4) for c in v]
        end = line[-1]
        deck = dict(at=r2([end])[0], fwd=r4(lr["fwd"]), side=r4(lr["side"]), yaw=round(math.degrees(math.atan2(lr["fwd"][1], lr["fwd"][0])), 3),
                    pitch=PITCH, levels=deck_levels(next(s for s in ships() if s["id"] == sid), float((end - lr["center"]) @ lr["fwd"]),
                                                    float((end - lr["center"]) @ lr["side"])))
        load_ships.append(dict(id=sid, line=r2(line), **{"in": r2(_offset(line, LOAD_LANE)), "out": r2(_offset(line[::-1], LOAD_LANE))},
                               ramp=dict(foot=r2([lr["foot"]])[0], top=r2([lr["top"]])[0], flap=3.0), deck=deck))
    return dict(
        lane=LANE, door=list(DOOR), drive_rule=DRIVE, robot=ROBOT,
        bays=[[BAY_X, y, 0.0] for y in BAYS_Y],
        service_x=SERVICE_X, corridor=list(CORRIDOR),
        homes=[[HOME_X, HOME_Y0 - HOME_PITCH * i, 0.0] for i in range(ROBOTS)],
        bands=bands,
        drive=[r2(p) for p in drive],
        shuttle=dict(count=SHUTTLES, seats=SEATS, speed=DRIVE["speed"], accel=1.0, dwell=12.0, path=r2(loop), length=round(float(seg[-1]), 1), factory_stop=round(float(seg[kf]), 1), merge=round(float(seg[km]), 1),
                     yard_side=[round(float(v), 3) for v in right], factory_side=[1.0, 0.0]),
        drivers=dict(
            count=DRIVERS, walk=1.4,
            # 공장: 출구 앞에서 기다리는 자리, 차에 타는 자리, 셔틀에서 내려 걸어오는 길
            # 두 줄로 마주 서고 그 사이가 통로다. 통로는 나가는 쪽과 들어오는 쪽으로 나눠 걷는다
            standby=[[round((-3.2 - 0.9 * (i % 12)) if i % 12 < 7 else (-10.6 - 0.9 * (i % 12 - 7)), 2), 94.6 if i < 12 else 92.2] for i in range(DRIVERS)],
            aisle=[93.7, 93.1],
            board=[DOOR[0] - 0.6, DOOR[1] - 1.5],
            home_walk=r2([stop_f + (1.5, 0.0), (-16.3, stop_f[1] + 1.5), (-16.3, 93.1)]),
            # 야적장: 차에서 내리는 자리(인계 자리 기준), 걸어가는 길의 꺾이는 x, 셔틀을 기다리는 자리와 타는 자리
            alight=[0.6, 1.5], walk_x=walk_x,
            wait=[[round(float(v), 2) for v in gate(SHUTTLE_STOP - 1.0 + 1.0 * (i % 3), LANE + 3.6 - 1.0 * (i // 3))] for i in range(SEATS)],     # 먼 줄부터 채운다
            ride=[round(float(v), 2) for v in gate(SHUTTLE_STOP, LANE + 1.5)]),
        # 도로로 그릴 길 (중심선, 차로 수)
        ways=[dict(p=r2(road[len(c) - 1:]), l=2), dict(p=r2(turn_f), l=1)] + [dict(p=r2(p), l=2, w=LOAD_WIDTH) for p in load_ways],
        load=dict(ship=LOAD["ship"], order=LOAD["order"], ships=load_ships),
        pad=dict(x0=3343.0, x1=3377.8, y0=-192.0, y1=-76.6),
    )


def ramp_of(ship):
    """선미 램프의 문턱 가운데, 안벽에 닿는 끝 가운데, 뱃머리 방향 (평면). siteship.py 의 램프와 같은 식이다."""
    q0, q1 = np.asarray(QUAY[0]), np.asarray(QUAY[1])
    u = (q1 - q0) / np.linalg.norm(q1 - q0)
    out = np.array([u[1], -u[0]])
    a = math.radians(ship["yaw"])
    fwd, left = np.array([math.cos(a), math.sin(a)]), np.array([-math.sin(a), math.cos(a)])
    q = -1.0 if float(left @ out) > 0 else 1.0                              # 안벽이 있는 쪽
    half, b, door = ship["length"] / 2, ship["beam"] / 2, ship["door"][0]
    top = np.array([ship["x"], ship["y"]]) - fwd * half + left * q * (b - 0.8 - door / 2)
    foot = top - fwd * ship["ramp_aft"] + left * q * (SHIP["gap"] + 3.0 + 0.8 + door)
    return top, foot, fwd


def load_road(ship_id):
    """야적장 통로 끝에서 그 운반선 주갑판의 가로 통로까지 가는 길의 꺾이는 점."""
    ship = next(s for s in ships() if s["id"] == ship_id)
    top, foot, fwd = ramp_of(ship)
    side = (top - (np.array([ship["x"], ship["y"]]) - fwd * ship["length"] / 2))
    side /= np.linalg.norm(side)                                             # 배 중심선에서 안벽 쪽
    unit = (foot - top) / np.linalg.norm(foot - top)
    za = next(z for z in ZONES if z["id"] == "A")
    a = math.radians(za["yaw"])
    v = np.array([-math.sin(a), math.cos(a)])
    aisle = float((np.asarray(za["polygon"], float) @ v).min()) + 2.0 + 2 * (DEPTH * PITCH + AISLE) - AISLE / 2      # 둘째와 셋째 띠 사이 통로
    cross = np.asarray(LOAD_CROSS, float)
    west = cross - v * float(cross @ v - aisle)
    join = foot + unit * LOAD["approach"]                                    # 램프와 일직선이 되는 곳
    east = join + v * float(aisle - join @ v)
    cx = (CORRIDOR[0] + CORRIDOR[1]) / 2
    inside = top - unit * (DECK["aisle"] / float(-unit @ fwd))               # 램프를 오르던 방향 그대로 가로 통로까지
    line = [np.array([cx, LOAD_START]), np.array([cx, LOAD_START - 18.0]), cross, west, east, join, inside]
    return dict(line=line, top=top, foot=foot, fwd=fwd, side=side, center=np.array([ship["x"], ship["y"]]))


def deck_levels(ship, x_at, c_at):
    """층마다 세우는 줄과, 주갑판의 가로 통로에서 그 층의 가로 통로까지 가는 길. 채우는 순서대로 준다.

    좌표는 주갑판 가로 통로의 기준점에서 뱃머리 쪽(u)과 안벽 쪽(v)으로 잰 거리이고, 높이는 주갑판에서 잰 것이다.
    경사로의 자리는 siteship.py 가 만드는 것과 같아야 한다: 층 i 에서 i+1 로 가는 경사로는 i 가 짝수면 x -46 에서 뱃머리 쪽으로,
    홀수면 x 40 에서 선미 쪽으로 오르고, 길이는 높이 차의 6배다.
    """
    d = DECK
    decks = ship["decks"]
    main = decks.index(ship["sill"])
    strip = -(ship["beam"] / 2 - 3.5)
    ramps = [(-46.0, -46.0 + (b - a) * 6.0) if i % 2 == 0 else (40.0, 40.0 - (b - a) * 6.0) for i, (a, b) in enumerate(zip(decks[:-1], decks[1:]))]
    rel = lambda k: round(decks[k] - ship["sill"], 3)
    pt = lambda x, c, k: [round(x - x_at, 3), round(c - c_at, 3), rel(k)]

    def route(k):
        """주갑판 가로 통로의 기준점에서 층 k 의 가로 통로(뱃전 쪽 끝)까지. 뱃머리를 본 채 앞뒤와 옆으로만 움직인다."""
        if k == main:
            return []
        p = [pt(x_at, strip, main)]
        x, at = x_at, main

        def reach(target, at):
            """층 at 의 뱃전 통로 x 에서 target 까지. 솟은 경사로나 뚫린 자리가 막고 있으면 옆길로 돌아간다."""
            sgn = 1.0 if target > x else -1.0
            walls = [tuple(sorted(ramps[i])) for i in (at, at - 1) if 0 <= i < len(ramps)]
            block = [w for w in walls if w[0] < max(x, target) - 1e-6 and w[1] > min(x, target) + 1e-6]
            if not block:
                return [pt(target, strip, at)], strip
            near = min(block, key=lambda w: min(abs(w[0] - x), abs(w[1] - x)))
            edge = near[0] if sgn > 0 else near[1]
            if (edge - x) * sgn < d["turn"]:                                # 막 나온 경사로가 뒤에 있다. 조금 더 나가서 돈다
                leave = x - sgn * d["turn"]
            else:
                leave = edge - sgn * (d["turn"] + 1.0)
            out = [pt(leave, strip, at)] if abs(leave - x) > 1e-6 else []
            return out + [pt(leave, d["bypass"], at), pt(target, d["bypass"], at)], d["bypass"]

        while at != k:
            up = k > at
            lo, hi = ramps[at] if up else ramps[at - 1]                     # lo: 아래층에 닿는 끝, hi: 위층에 닿는 끝
            a, b_ = (lo, hi) if up else (hi, lo)                            # 들어가는 끝, 나오는 끝
            ahead = 1.0 if b_ > a else -1.0
            if (a - x) * ahead < 0 or reach(a, at)[1] != strip:             # 들어가는 끝의 바깥쪽으로 돌아가서 들어간다
                pts, _ = reach(a - ahead * d["turn"], at)
                p += pts + [pt(a - ahead * d["turn"], strip, at)]
            p += [pt(a, strip, at), pt(b_, strip, at + 1 if up else at - 1)]
            x, at = b_, at + 1 if up else at - 1
        pts, _ = reach(d["mid"], at)
        return p + pts

    levels = []
    order = [main] + list(range(main + 1, len(decks))) + list(range(main - 1, -1, -1))
    for k in order:
        if k == main:
            lanes = [[round(c - c_at, 3), 0.0, 1, d["first"], d["count"]] for c in d["lanes"]]
        else:
            u0 = round(d["mid"] - x_at, 3)
            lanes = [[round(c - c_at, 3), u0, sgn, d["mid_first"], n] for sgn, n in ((1, d["fore"]), (-1, d["aft"])) for c in d["lanes"]]
        levels.append(dict(deck=k, z=rel(k), route=route(k), lanes=lanes))
    return levels


def load_line(ship_id):
    """선적 도로의 중심선 (둥글린 것). 램프 가까이는 촘촘하게 찍는다."""
    lr = load_road(ship_id)
    p = _dense(_rounded(lr["line"], 8.0), 3.0)
    near = np.hypot(*(p - lr["foot"]).T) < 40.0
    k = int(np.argmax(near))
    return np.vstack([p[:k], _dense(p[k:], 1.0)])


def ships():
    q0, q1 = np.asarray(QUAY[0]), np.asarray(QUAY[1])
    u = (q1 - q0) / np.linalg.norm(q1 - q0)
    out = np.array([u[1], -u[0]])                                           # 물 쪽
    yaw = math.degrees(math.atan2(-u[1], -u[0]))                            # 뱃머리를 상류로 두고 우현을 안벽에 댄다
    res = []
    for sid, along, livery in BERTHS:
        c = q0 + u * along + out * (SHIP["gap"] + SHIP["beam"] / 2)
        res.append(dict(id=sid, x=round(float(c[0]), 2), y=round(float(c[1]), 2), yaw=round(yaw, 3), length=SHIP["length"], beam=SHIP["beam"], livery=livery, **SHIP_IN))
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
    zones = [_zone(z, data) for z in ZONES]
    yard = dict(
        frame=dict(lat0=data["frame"]["lat0"], lon0=data["frame"]["lon0"], az=data["frame"]["az"]),
        slot=dict(width=SLOT_W, pitch=PITCH, depth=DEPTH),
        zones=zones,
        quay=dict(line=[list(q) for q in QUAY], strip=QUAY_STRIP),
        ships=ships(),
        gate=list(GATE),
        route=route,
        route_length=length,
        flow=flow(route, zones),
    )
    return yard


if __name__ == "__main__":
    y = build()
    for z in y["zones"]:
        for b in z["bands"]:
            print(z["id"], b["id"], b["use"], "열", len(b["cols"]), "칸", sum(c[2] for c in b["cols"]))
    print("전체 칸", sum(1 for _ in slots(y)), " 경로", y["route_length"], "m")
