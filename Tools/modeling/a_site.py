"""부지 밖 주변. 현대차 울산 EV 공장 조감도의 배치를 따른다.

하역장이 있는 남쪽으로 녹지, 간선도로, 강둑, 강이 차례로 놓이고 강은 동쪽 하류에서 바다와 만난다.
서쪽에는 고리 모양 진입로와 숲이 덮인 곶, 지류를 건너는 다리가 있고, 북쪽으로 EV 공장의 이웃 동,
청록 지붕의 기존 공장, 아파트 단지, 산이 이어진다. 하류 쪽 물가에는 수출 부두와 자동차 운반선이 있다.
건물과 구내 도로(바깥 연석까지)는 a_building 이 만들고, 여기서는 그 밖만 만든다. 전부 공장 좌표다.
"""
import math
import random

import numpy as np

import mesh as M
import plant as P
from a_building import SITE_OUT
from asset import Asset

B = M.box

# 높이
Z_BASE, Z_LAND, Z_ROAD, Z_WALK = -1.2, -0.20, -0.15, -0.03
Z_WATER, Z_BED = -3.2, -5.0

# 건물 부지 (바깥 연석 끝)
SX0, SY0, SX1, SY1 = -SITE_OUT, -SITE_OUT, P.BX + SITE_OUT, P.BY + SITE_OUT

# 땅과 물가
X_W, Y_N = -3000.0, 3600.0          # 땅의 서쪽, 북쪽 끝
Y_ART, ART_W = -62.0, 26.0          # 간선도로 중심과 폭 (편도 3차로)
Y_BELT = Y_ART + ART_W / 2 + 3.0    # 도로 북쪽 보도 끝
YS = Y_ART - ART_W / 2 - 5.0        # 강변 산책로 끝. 이 남쪽은 물가까지 띠 모양 녹지다
Y_SHORE = -92.0                     # 둑마루
CAPE_X, CAPE_HALF, CAPE_OUT = -160.0, 190.0, 150.0
X_TURN, Y_TURN, R_ROAD, R_COAST = 880.0, 18.0, 80.0, 110.0   # 하구에서 도로와 해안이 북으로 꺾이는 곳
X_COAST = X_TURN + R_COAST
INLET = (-372.0, -330.0)            # 지류 (x 범위)
Y_INLET = 620.0                     # 지류가 복개되는 곳
Y_FAR = -520.0                      # 강 건너 둑마루
FAR_BANK = [(680.0, -2600.0), (680.0, -700.0), (650.0, -600.0), (590.0, -545.0), (500.0, Y_FAR)]
QUAY = (560.0, -200.0, 820.0, -86.0)

# 이웃 건물
HALL_B = (40.0, 165.0, 220.0, 265.0, 30.0)
HALL_C = (250.0, -12.0, 520.0, 118.0, 16.5)
HALL_D = (580.0, 0.0, 845.0, 150.0, 15.0)
Y_STREET = 285.0
X_PERI_W, X_PERI_E = -60.0, 535.0
YARD = (-54.0, 50.0, SX0 - 0.6, 126.0)

CAR_PAINTS = ("paint_white", "paint_white", "paint_grey", "paint_dark", "paint_navy", "plastic_grey")


def shore(x):
    """북쪽 강기슭의 둑마루 y. 서쪽에서 곶으로 불룩 나오고, 동쪽 끝에서 북으로 꺾여 바다와 만난다."""
    if x > X_TURN:
        return Y_TURN - math.sqrt(max(R_COAST ** 2 - (x - X_TURN) ** 2, 0.0))
    u = (x - CAPE_X) / CAPE_HALF
    return Y_SHORE - (CAPE_OUT * (1.0 - u * u) ** 2 if abs(u) < 1.0 else 0.0)


# ---------------------------------------------------------------- 도구
class Bag:
    """메시를 모았다가 한 번에 파트에 붙인다. 하나씩 붙이면 그때마다 배열을 새로 만든다."""

    def __init__(self, part):
        self.part, self.items = part, []

    def add(self, m, hull=True):
        self.items.append(m)
        if hull is True:
            self.part.hull(m.v)
        elif hull is not False and hull is not None:
            self.part.hull(hull)

    def box(self, rect, z0, z1, mat, hull=True):
        x0, y0, x1, y1 = rect
        self.add(B(x1 - x0, y1 - y0, z1 - z0, mat, at=((x0 + x1) / 2, (y0 + y1) / 2, (z0 + z1) / 2)), hull)

    def flat(self, rect, z, mat, cell=250.0):
        """바닥에 깐 면. 넓으면 cell 크기로 나눈다."""
        x0, y0, x1, y1 = rect
        nx, ny = max(1, math.ceil((x1 - x0) / cell)), max(1, math.ceil((y1 - y0) / cell))
        v = [(x0 + (x1 - x0) * i / nx, y0 + (y1 - y0) * j / ny, z) for j in range(ny + 1) for i in range(nx + 1)]
        polys = [(j * (nx + 1) + i, j * (nx + 1) + i + 1, (j + 1) * (nx + 1) + i + 1, (j + 1) * (nx + 1) + i)
                 for j in range(ny) for i in range(nx)]
        self.add(M.from_polys(v, polys, mat), hull=False)

    def slab(self, rect, z0, z1, mat):
        """넓은 땅. 윗면은 나눠서 만들고 충돌체는 상자 하나로 둔다."""
        x0, y0, x1, y1 = rect
        self.flat(rect, z1, mat)
        for r in ((x0, y0, x1, y0), (x1, y0, x1, y1), (x1, y1, x0, y1), (x0, y1, x0, y0)):
            self.add(M.from_polys([(r[0], r[1], z0), (r[2], r[3], z0), (r[2], r[3], z1), (r[0], r[1], z1)], [(0, 1, 2, 3)], mat), hull=False)
        self.part.hull_box(x1 - x0, y1 - y0, z1 - z0, at=((x0 + x1) / 2, (y0 + y1) / 2, (z0 + z1) / 2))

    def prism(self, poly, z0, z1, mat, hull=True):
        """볼록 다각형 기둥."""
        self.add(M.extrude(poly, z1 - z0, mat, z0=z0), hull)

    def close(self):
        ms = [m for m in [self.part.mesh] + self.items if len(m.v)]
        off = np.cumsum([0] + [len(m.v) for m in ms[:-1]])
        out = M.Mesh()
        out.v, out.n, out.uv = (np.vstack([getattr(m, k) for m in ms]) for k in ("v", "n", "uv"))
        out.tri = np.vstack([m.tri + o for m, o in zip(ms, off)])
        out.mat = [t for m in ms for t in m.mat]
        self.part.mesh = out
        self.items = []


def _arc(cx, cy, r, a0, a1, step=7.5):
    n = max(2, int(round(abs(a1 - a0) / step)))
    return [(cx + r * math.cos(math.radians(a0 + (a1 - a0) * k / n)), cy + r * math.sin(math.radians(a0 + (a1 - a0) * k / n)))
            for k in range(n + 1)]


def _seg(a, b, step=60.0):
    n = max(1, int(math.ceil(math.dist(a, b) / step)))
    return [(a[0] + (b[0] - a[0]) * k / n, a[1] + (b[1] - a[1]) * k / n) for k in range(n + 1)]


def _path(*pieces):
    out = []
    for pc in pieces:
        for q in pc:
            if not out or math.dist(out[-1], q) > 1e-6:
                out.append((float(q[0]), float(q[1])))
    return out


def _left(pts):
    """마디마다 진행 방향의 왼쪽 단위 벡터."""
    d = np.gradient(np.asarray(pts, float), axis=0)
    d /= np.linalg.norm(d, axis=1, keepdims=True)
    return np.stack([-d[:, 1], d[:, 0]], axis=1)


def _offset(pts, d):
    return np.asarray(pts, float) + _left(pts) * d


def _ribbon(bag, path, width, z0, z1, mat, off=0.0, hull=True):
    """path 를 따라가는 폭 width 의 판. 충돌체는 마디 사이마다 하나씩 준다."""
    c, n = _offset(path, off), _left(path)
    l, r = c + n * width / 2, c - n * width / 2
    k = len(c)
    v = [(x, y, z1) for x, y in l] + [(x, y, z1) for x, y in r] + [(x, y, z0) for x, y in l] + [(x, y, z0) for x, y in r]
    polys = [(0, 2 * k, 3 * k, k), (k - 1, 2 * k - 1, 4 * k - 1, 3 * k - 1)]
    for i in range(k - 1):
        polys += [(i, k + i, k + i + 1, i + 1), (i, i + 1, 2 * k + i + 1, 2 * k + i), (k + i + 1, k + i, 3 * k + i, 3 * k + i + 1)]
    bag.add(M.from_polys(v, polys, mat, crease=30.0), hull=False)
    if hull:
        va = np.asarray(v)
        for i in range(k - 1):
            bag.part.hull(va[[i, i + 1, k + i, k + i + 1, 2 * k + i, 2 * k + i + 1, 3 * k + i, 3 * k + i + 1]])


def _stripe(bag, path, off, w, mat, dash=None, z=Z_ROAD + 0.004):
    """노면 표시. dash=(길이, 간격) 이면 점선."""
    c = _offset(path, off)
    pieces = [c]
    if dash:
        s = np.concatenate([[0.0], np.cumsum(np.linalg.norm(np.diff(c, axis=0), axis=1))])
        ts = np.arange(dash[1] / 2, s[-1] - dash[0], dash[0] + dash[1])
        pieces = [np.stack([np.interp((t, t + dash[0]), s, c[:, 0]), np.interp((t, t + dash[0]), s, c[:, 1])], axis=1) for t in ts]
    v, polys = [], []
    for pc in pieces:
        n = _left(pc)
        l, r = pc + n * w / 2, pc - n * w / 2
        b, k = len(v), len(pc)
        v += [(x, y, z) for x, y in l] + [(x, y, z) for x, y in r]
        polys += [(b + i, b + k + i, b + k + i + 1, b + i + 1) for i in range(k - 1)]
    if polys:
        bag.add(M.from_polys(v, polys, mat), hull=False)


def _bank(bag, pts, mat, run=9.0):
    """둑마루에서 강바닥으로 내려가는 비탈. pts 를 따라 걸을 때 오른쪽이 물이다. mat 은 이름이나 x 의 함수."""
    c = np.asarray(pts, float)
    toe = c - _left(c) * run
    k = len(c)
    v = [(x, y, Z_LAND) for x, y in c] + [(x, y, Z_BED) for x, y in toe]
    polys = [(i, k + i, k + i + 1, i + 1) for i in range(k - 1)]
    mats = [mat if isinstance(mat, str) else mat((c[i][0] + c[i + 1][0]) / 2) for i in range(k - 1)]
    bag.add(M.from_polys(v, polys, mats=mats, crease=50.0), hull=False)
    for i in range(k - 1):
        bag.part.hull([(*c[i], Z_LAND), (*c[i + 1], Z_LAND), (*c[i], Z_BED), (*c[i + 1], Z_BED), (*toe[i], Z_BED), (*toe[i + 1], Z_BED)])


def _hill(bag, x, y, rx, ry, h, rng, mat="forest", z=Z_LAND - 0.5):
    """둘레가 고르지 않은 둥근 봉우리."""
    seg, ts = 14, (1.0, 0.82, 0.62, 0.42, 0.24, 0.10)
    f1, f2 = rng.uniform(0, 6.28), rng.uniform(0, 6.28)
    v = []
    for t in ts:
        for k in range(seg):
            a = 2 * math.pi * k / seg
            w = 1.0 + 0.16 * math.sin(3 * a + f1) + 0.09 * math.sin(5 * a + f2)
            v.append((x + rx * t * w * math.cos(a), y + ry * t * w * math.sin(a), z + h * math.cos(t * math.pi / 2) ** 1.4))
    v.append((x, y, z + h))
    polys = []
    for i in range(len(ts) - 1):
        polys += [(i * seg + k, i * seg + (k + 1) % seg, (i + 1) * seg + (k + 1) % seg, (i + 1) * seg + k) for k in range(seg)]
    top = (len(ts) - 1) * seg
    polys += [(top + k, top + (k + 1) % seg, len(v) - 1) for k in range(seg)]
    bag.add(M.from_polys(v, polys, mat, crease=70.0))


class Trees:
    """나무. 본 몇 개를 키와 방향만 바꿔 심는다. 충돌체는 수관을 덮는 상자다."""

    def __init__(self, part):
        self.bag, self.rng = Bag(part), random.Random(11)

        def trunk(h):
            return M.cyl(0.03, h, "bark", seg=5, at=(0, 0, h / 2))

        full = trunk(0.45)
        full.add(M.sphere(0.30, "leaf", seg=8, rings=5, at=(0, 0, 0.60), squash=(1, 1, 1.15)))
        full.add(M.sphere(0.22, "leaf_light", seg=7, rings=4, at=(0.10, 0.06, 0.80)))
        self.kinds = [full]                                 # 0: 가로수
        for leaf in ("leaf", "leaf_dark"):                  # 1, 2: 숲을 채우는 단순한 나무
            m = trunk(0.40)
            self.kinds.append(m.add(M.sphere(0.32, leaf, seg=7, rings=4, at=(0, 0, 0.64), squash=(1, 1, 1.2))))
        pine = trunk(0.30)
        self.kinds.append(pine.add(M.cone(0.24, 0.01, 0.74, "leaf_dark", seg=7, at=(0, 0, 0.63))))   # 3: 소나무

    def put(self, x, y, h, z=Z_LAND, kind=0):
        self.bag.add(self.kinds[kind].copy().scale(h).turn(yaw=self.rng.uniform(0, 360)).move(x, y, z), hull=False)
        self.bag.part.hull_box(h * 0.5, h * 0.5, h * 0.62, at=(x, y, z + h * 0.66))

    def wild(self, x, y, z=Z_LAND, lo=5.0, hi=9.0):
        self.put(x, y, self.rng.uniform(lo, hi), z, self.rng.choice((1, 1, 2, 2, 3)))


class Cars:
    """세워 둔 차. 상자 두세 개로 된 단순한 모양이다."""

    def __init__(self, part):
        self.bag, self.rng = Bag(part), random.Random(5)
        self.kinds = []
        for mat in CAR_PAINTS:
            m = B(4.6, 1.85, 0.62, mat, at=(0, 0, 0.60))
            m.add(B(2.6, 1.66, 0.50, "window_dark", at=(-0.25, 0, 1.16)))
            self.kinds.append(m.add(B(4.0, 1.87, 0.30, "rubber", at=(0, 0, 0.15))))

    def put(self, x, y, along_x, z=Z_ROAD):
        m = self.rng.choice(self.kinds).copy()
        if not along_x:
            m.turn(yaw=90.0)
        self.bag.add(m.turn(yaw=self.rng.choice((0.0, 180.0))).move(x, y, z), hull=False)
        sx, sy = (4.6, 1.87) if along_x else (1.87, 4.6)
        self.bag.part.hull_box(sx, sy, 1.41, at=(x, y, z + 0.705))


# ---------------------------------------------------------------- 길
def _roads():
    """도로 중심선. 이름: (점 목록, 폭)."""
    art = _path(_seg((X_W, Y_ART), (X_TURN, Y_ART)), _arc(X_TURN, Y_TURN, R_ROAD, -90, 0),
                _seg((X_TURN + R_ROAD, Y_TURN), (X_TURN + R_ROAD, Y_N)))
    gate = _path(_seg((SX0, 40.0), (-215.0, 40.0), 30.0), _arc(-215.0, 2.0, 38.0, 90, 270),
                 _seg((-215.0, -36.0), (-130.0, -36.0), 30.0), [(-110.0, -38.0), (-92.0, -43.0), (-76.0, -47.5), (-60.0, -49.5)])
    return dict(
        art=(art, ART_W),
        gate=(gate, 7.5),
        west=(_seg((X_PERI_W, 40.0), (X_PERI_W, Y_STREET)), 7.5),
        street=(_seg((INLET[1] + 10.0, Y_STREET), (X_TURN + R_ROAD - ART_W / 2, Y_STREET)), 7.5),
        east=(_path(_seg((SX1, SY0 + 0.18 + 4.5), (X_PERI_E - 30.0, SY0 + 0.18 + 4.5)),
                    _arc(X_PERI_E - 30.0, SY0 + 34.68, 30.0, -90, 0), _seg((X_PERI_E, SY0 + 34.68), (X_PERI_E, Y_STREET))), 7.5),
    )


def _near(roads, x, y, pad=2.5):
    """(x, y) 가 도로에 걸리는가."""
    q = np.array([x, y])
    for pts, w in roads.values():
        a = np.asarray(pts)
        ab = a[1:] - a[:-1]
        t = np.clip(((q - a[:-1]) * ab).sum(axis=1) / (ab * ab).sum(axis=1), 0.0, 1.0)
        if np.linalg.norm(a[:-1] + ab * t[:, None] - q, axis=1).min() < w / 2 + pad:
            return True
    return False


def _lamp(bag, x, y, h=10.0):
    """중앙분리대의 양팔 가로등."""
    bag.add(M.cone(0.12, 0.07, h, "galvanized", seg=6, at=(x, y, Z_WALK + h / 2)))
    for s in (-1, 1):
        bag.add(B(0.08, 2.4, 0.08, "galvanized", at=(x, y + s * 1.2, Z_WALK + h)), hull=False)
        bag.add(B(0.30, 0.70, 0.08, "lamp_white", at=(x, y + s * 2.3, Z_WALK + h - 0.07)), hull=False)


def build_roads(a, roads):
    bag = Bag(a.part("roads"))
    art, _ = roads["art"]
    near = [q for q in art if q[0] >= -900.0 and q[1] <= 900.0]     # 차선은 보이는 구간만 긋는다
    _ribbon(bag, art, ART_W, -0.60, Z_ROAD, "asphalt")
    _ribbon(bag, art, 1.2, Z_ROAD, Z_WALK, "concrete", hull=False)                      # 중앙분리대
    _ribbon(bag, art, 5.0, -0.60, Z_WALK, "concrete", off=-(ART_W / 2 + 2.5))           # 강변 산책로
    _stripe(bag, near, -(ART_W / 2 + 1.1), 1.8, "bike_path", z=Z_WALK + 0.004)
    merge = (-100.0, -52.0)                                 # 진입로가 붙는 곳은 보도와 가장자리 선을 끊는다
    for part in ([q for q in art if q[0] <= merge[0]] + [(merge[0], Y_ART)], [(merge[1], Y_ART)] + [q for q in art if q[0] >= merge[1]]):
        _ribbon(bag, part, 3.0, -0.60, Z_WALK, "concrete", off=ART_W / 2 + 1.5)
        _stripe(bag, [q for q in part if q[0] >= -900.0 and q[1] <= 900.0], ART_W / 2 - 0.9, 0.15, "line_white")
    _stripe(bag, near, -(ART_W / 2 - 0.9), 0.15, "line_white")
    for s in (-1, 1):
        _stripe(bag, near, s * 0.85, 0.15, "line_yellow")
        for lane in (1, 2):
            _stripe(bag, near, s * (0.6 + 3.5 * lane), 0.15, "line_white", dash=(3.0, 5.0))
    for x in np.arange(-600.0, X_TURN - 5.0, 45.0):
        _lamp(bag, float(x), Y_ART)
    for name in ("gate", "west", "street", "east"):
        pts, w = roads[name]
        _ribbon(bag, pts, w, -0.60, Z_ROAD, "asphalt")
        _stripe(bag, pts, 0.0, 0.12, "line_yellow", dash=(3.0, 3.0))

    # 지류를 건너는 다리: 거더, 교각, 난간
    x0, x1 = INLET[0] - 2.0, INLET[1] + 2.0
    bag.box((x0, YS - 0.5, x1, Y_BELT + 0.5), -1.6, -0.60, "concrete")
    bag.box(((x0 + x1) / 2 - 1.0, YS + 2.0, (x0 + x1) / 2 + 1.0, Y_BELT - 2.0), Z_BED, -1.6, "concrete")
    for y in (YS - 0.2, Y_BELT + 0.05):
        bag.box((x0 - 6.0, y, x1 + 6.0, y + 0.15), Z_WALK, Z_WALK + 1.1, "galvanized")

    # 직원 주차장 (건물 북쪽)
    px0, px1, py0 = P.BX * 0.15, P.BX * 0.85, SY1 + 3.82
    bag.flat((px0, SY1, px1, py0 + 17.0), Z_ROAD, "asphalt")
    n = int((px1 - px0 - 2.0) / 2.6)
    cars = Cars(a.part("cars"))
    for row in (py0, py0 + 11.0):
        bag.flat((px0 + 1.0, row + 2.45, px0 + 1.0 + n * 2.6, row + 2.55), Z_ROAD + 0.004, "line_white")
        for k in range(n + 1):
            xa = px0 + 1.0 + k * 2.6
            bag.flat((xa - 0.05, row, xa + 0.05, row + 5.0), Z_ROAD + 0.004, "line_white")
        for k in range(n):
            if cars.rng.random() < 0.7:
                cars.put(px0 + 1.0 + (k + 0.5) * 2.6, row + (1.3 if row == py0 else 3.7), False)

    # 서쪽 화물 마당과 세워 둔 트레일러
    bag.flat(YARD, Z_ROAD, "asphalt")
    for k in range(6):
        x, y = (YARD[0] + YARD[2]) / 2, YARD[1] + 9.0 + k * 11.5
        bag.flat((YARD[0] + 4.0, y - 5.8, YARD[2] - 4.0, y - 5.7), Z_ROAD + 0.004, "line_white")
        if k in (1, 4):
            continue
        bag.add(B(12.2, 2.5, 2.7, "paint_white", at=(x, y, Z_ROAD + 2.60)))
        bag.add(B(12.2, 2.4, 0.25, "paint_dark", at=(x, y, Z_ROAD + 1.12)), hull=False)
        bag.add(B(2.6, 2.5, 1.0, "rubber", at=(x - 4.2, y, Z_ROAD + 0.5)))
        bag.add(B(0.3, 2.0, 1.0, "steel_dark", at=(x + 4.4, y, Z_ROAD + 0.5)))

    # 정문: 경비실과 캐노피
    gx = -42.0
    bag.box((gx - 2.0, 46.5, gx + 2.0, 50.0), Z_LAND, 3.0, "paint_white")
    bag.box((gx - 2.05, 46.45, gx + 2.05, 50.05), 1.0, 2.2, "window_dark", hull=False)
    bag.box((gx - 5.0, 33.5, gx + 5.0, 51.0), 5.2, 5.55, "paint_white")
    for dx in (-4.5, 4.5):
        for y in (34.2, 45.8):
            bag.box((gx + dx - 0.15, y - 0.15, gx + dx + 0.15, y + 0.15), Z_LAND, 5.2, "paint_grey")
    bag.close()
    return cars


# ---------------------------------------------------------------- 땅과 물
def build_land(a, rng):
    bag = Bag(a.part("land"))
    for r in ((X_W, -100.0, INLET[0], Y_N), (INLET[0], Y_INLET, INLET[1], Y_N), (INLET[1], YS, SX0, Y_N),
              (SX0, YS, SX1, SY0), (SX0, SY1, SX1, Y_N), (SX1, YS, X_TURN, Y_N)):
        bag.slab(r, Z_BASE, Z_LAND, "turf")
    xs = np.linspace(INLET[1], X_TURN, 82)
    for xa, xb in zip(xs[:-1], xs[1:]):                     # 산책로 남쪽, 물가까지
        bag.prism([(xa, YS), (xa, shore(xa)), (xb, shore(xb)), (xb, YS)], Z_BASE, Z_LAND, "forest_floor" if xb < 70.0 else "turf")
    corner = _arc(X_TURN, Y_TURN, R_COAST, -90, 0)
    bag.prism(corner + [(X_COAST, Y_TURN), (X_TURN, Y_TURN)], Z_BASE, Z_LAND, "turf")
    bag.slab((X_TURN, Y_TURN, X_COAST, Y_N), Z_BASE, Z_LAND, "turf")
    coast = _path([(float(x), shore(float(x))) for x in xs], corner, _seg((X_COAST, Y_TURN), (X_COAST, Y_N), 400.0))
    _bank(bag, coast, lambda x: "sand" if INLET[1] < x < CAPE_X + CAPE_HALF else "riprap")
    _bank(bag, _seg((X_W, -100.0), (INLET[0], -100.0), 400.0), "riprap")

    # 지류의 옹벽. 다리 밑은 낮게 둔다
    for x in (INLET[0], INLET[1] - 0.8):
        for y0, y1, top in ((-110.0, YS - 0.6, 0.1), (YS - 0.6, Y_BELT + 0.6, -1.6), (Y_BELT + 0.6, Y_INLET, 0.1)):
            bag.box((x, y0, x + 0.8, y1), Z_BED, top, "concrete")
    bag.box((INLET[0], Y_INLET, INLET[1], Y_INLET + 0.8), Z_BED, 0.1, "concrete")
    bag.box((INLET[0] + 12.0, Y_INLET - 0.05, INLET[1] - 12.0, Y_INLET), Z_WATER, -0.9, "paint_dark", hull=False)

    # 강 건너
    bag.prism(FAR_BANK[1:] + [(500.0, FAR_BANK[1][1])], Z_BASE, Z_LAND, "turf")      # 하구 쪽 모서리
    bag.slab((X_W, FAR_BANK[0][1], 500.0, Y_FAR), Z_BASE, Z_LAND, "turf")
    bag.slab((500.0, FAR_BANK[0][1], FAR_BANK[0][0], FAR_BANK[1][1]), Z_BASE, Z_LAND, "turf")
    _bank(bag, _path(FAR_BANK, _seg(FAR_BANK[-1], (X_W, Y_FAR), 500.0)), "riprap")

    # 고리 진입로 안의 둔덕
    _hill(bag, -172.0, 2.0, 56.0, 22.0, 5.0, rng, mat="forest_floor", z=Z_LAND - 0.05)

    # 포장된 구역
    z = Z_LAND + 0.03
    for r, mat in (((INLET[1] + 4.0, 297.0, X_TURN + R_ROAD - ART_W / 2 - 4.0, 745.0), "ground_grey"),
                   ((-1600.0, -40.0, INLET[0] - 6.0, 745.0), "ground_grey"),
                   ((-2200.0, 745.0, X_COAST - 20.0, 1400.0), "ground_town"),
                   ((-1100.0, -1600.0, 660.0, -610.0), "ground_grey"),
                   ((HALL_B[0] - 10.0, HALL_B[1] - 6.0, HALL_B[2] + 10.0, HALL_B[3] + 6.0), "concrete"),
                   ((HALL_C[0] - 8.0, HALL_C[1] - 3.0, HALL_C[2] + 8.0, HALL_C[3] + 8.0), "concrete"),
                   ((HALL_D[0] - 8.0, HALL_D[1] - 6.0, HALL_D[2] + 8.0, HALL_D[3] + 8.0), "concrete")):
        bag.flat(r, z, mat)
    bag.close()

    w = Bag(a.part("water"))
    x0, y0, x1, y1, cell = X_W - 500.0, -4000.0, 7000.0, Y_N + 500.0, 500.0
    nx, ny = int((x1 - x0) / cell), int((y1 - y0) / cell)
    v = [(x0 + i * cell, y0 + j * cell, Z_WATER) for j in range(ny + 1) for i in range(nx + 1)]
    polys = [(j * (nx + 1) + i, j * (nx + 1) + i + 1, (j + 1) * (nx + 1) + i + 1, (j + 1) * (nx + 1) + i)
             for j in range(ny) for i in range(nx)]
    w.add(M.from_polys(v, polys, "river_water"), hull=False)
    w.part.hull_box(x1 - x0, y1 - y0, Z_WATER - Z_BED, at=((x0 + x1) / 2, (y0 + y1) / 2, (Z_WATER + Z_BED) / 2))
    w.close()


def mound_z(x, y):
    t = math.hypot((x + 172.0) / 56.0, (y - 2.0) / 22.0)
    return Z_LAND - 0.05 + 5.0 * math.cos(t * math.pi / 2) ** 1.4 if t < 1.0 else None


# ---------------------------------------------------------------- 나무
def _in(rect, x, y, pad=0.0):
    return rect[0] - pad < x < rect[2] + pad and rect[1] - pad < y < rect[3] + pad


def build_trees(a, roads):
    t = Trees(a.part("trees"))
    rng = t.rng
    keep_out = (HALL_B[:4], HALL_C[:4], HALL_D[:4], YARD, (-49.0, 32.0, -35.0, 52.0), (SX0, SY0, SX1, SY1),
                (P.BX * 0.15 - 2.0, SY1, P.BX * 0.85 + 2.0, SY1 + 23.0))

    def free(x, y, pad=3.0):
        return not _near(roads, x, y, pad) and not any(_in(r, x, y, 2.5) for r in keep_out)

    def row(x0, x1, y, step, along_x=True, h=(6.0, 7.6)):
        for s in np.arange(x0, x1, step):
            x, yy = (float(s), y) if along_x else (y, float(s))
            if free(x, yy):
                t.put(x, yy, rng.uniform(*h))

    row(SX0 + 4.0, SX1 - 2.0, SY0 - 5.5, 9.0)                         # 구내 도로 남쪽
    row(-300.0, X_TURN - 10.0, Y_BELT + 5.0, 10.0)                    # 간선도로 북쪽 보도
    row(INLET[1] + 10.0, X_TURN - 10.0, YS - 4.0, 11.0, h=(5.0, 6.5)) # 강변 산책로
    for x in (SX1 + 12.0, HALL_C[0] - 14.0):                          # 이웃 동과의 사이
        row(SY0 + 12.0, SY1 - 6.0, x, 10.0, along_x=False)
    row(HALL_B[0] - 8.0, HALL_B[2] + 8.0, HALL_B[1] - 6.5, 10.0)
    row(X_PERI_W + 12.0, X_PERI_E - 8.0, Y_STREET - 8.0, 12.0)
    row(SY1 + 6.0, Y_STREET - 14.0, X_PERI_W + 8.0, 11.0, along_x=False)
    for x in (X_PERI_E + 9.0, HALL_D[2] + 14.0):
        row(HALL_D[1], Y_STREET - 14.0, x, 11.0, along_x=False)
    scatter_later = ((60, HALL_D[2] + 20.0, X_TURN + R_ROAD - ART_W / 2 - 8.0, Y_BELT + 12.0, Y_STREET - 12.0),
                     (50, HALL_D[0], HALL_D[2], HALL_D[3] + 14.0, Y_STREET - 12.0))

    def scatter(n, x0, x1, y_lo, y_hi, pad=4.0, **kw):
        k = tries = 0
        while k < n and tries < n * 30:
            tries += 1
            x = rng.uniform(x0, x1)
            lo, hi = (y_lo(x) if callable(y_lo) else y_lo), (y_hi(x) if callable(y_hi) else y_hi)
            if hi <= lo:
                continue
            y = rng.uniform(lo, hi)
            if free(x, y, pad) and mound_z(x, y) is None:
                t.wild(x, y, **kw)
                k += 1

    scatter(850, INLET[1] + 4.0, 70.0, lambda x: shore(x) + 4.0, YS - 9.0, lo=7.0, hi=12.0)   # 곶의 숲
    scatter(120, INLET[1] + 6.0, X_PERI_W - 8.0, 52.0, 150.0)                      # 진입로 북쪽
    scatter(70, INLET[1] + 6.0, SX0 - 4.0, Y_BELT + 3.0, 34.0)                     # 진입로 둘레
    for n, x0, x1, y0, y1 in scatter_later:                                        # 동쪽 동 둘레
        scatter(n, x0, x1, y0, y1)
    k = 0
    while k < 110:                                                                 # 둔덕
        x, y = rng.uniform(-228.0, -116.0), rng.uniform(-20.0, 24.0)
        z = mound_z(x, y)
        if z is not None and z > Z_LAND + 0.6:
            t.wild(x, y, z=z - 0.3)
            k += 1
    for x in np.arange(-2000.0, 480.0, 14.0):                                      # 강 건너 둑길
        t.put(float(x), Y_FAR - 8.0, rng.uniform(6.0, 8.0), kind=rng.choice((1, 2)))
    scatter(80, -1500.0, 480.0, Y_FAR - 85.0, Y_FAR - 16.0)
    t.bag.close()


# ---------------------------------------------------------------- 건물
def _hall(bag, rect, rng):
    """EV 공장의 이웃 동. 흰 패널 벽과 띠창, 옥상 설비."""
    x0, y0, x1, y1, h = rect
    bag.box((x0, y0, x1, y1), Z_LAND, h, "paint_white")
    bag.box((x0 - 0.04, y0 - 0.04, x1 + 0.04, y1 + 0.04), Z_LAND, 1.2, "panel_grey", hull=False)
    for y in (y0 - 0.05, y1):
        bag.box((x0 + 4.0, y, x1 - 4.0, y + 0.05), h * 0.45, h * 0.45 + 3.0, "window_dark", hull=False)
    bag.box((x0 + 0.8, y0 + 0.8, x1 - 0.8, y1 - 0.8), h, h + 0.2, "roof_metal", hull=False)
    for _ in range(8):
        x, y = rng.uniform(x0 + 10.0, x1 - 10.0), rng.uniform(y0 + 10.0, y1 - 10.0)
        bag.box((x - 3.0, y - 1.5, x + 3.0, y + 1.5), h + 0.2, h + 2.2, "paint_grey")


def _shed(bag, x0, y0, x1, y1, h, roof="roof_teal", bay=18.0, rise=1.6):
    """박공지붕이 여러 줄 이어진 기존 공장."""
    bag.box((x0, y0, x1, y1), Z_LAND, h, "wall_old", hull=False)
    bag.part.hull_box(x1 - x0, y1 - y0, h + rise - Z_LAND, at=((x0 + x1) / 2, (y0 + y1) / 2, (h + rise + Z_LAND) / 2))
    n = max(1, int(round((y1 - y0) / bay)))
    v, polys = [], []
    for j in range(n):
        ya, yb = y0 + (y1 - y0) * j / n, y0 + (y1 - y0) * (j + 1) / n
        b = len(v)
        v += [(x0, ya, h), (x1, ya, h), (x0, (ya + yb) / 2, h + rise), (x1, (ya + yb) / 2, h + rise), (x0, yb, h), (x1, yb, h)]
        polys += [(b, b + 1, b + 3, b + 2), (b + 2, b + 3, b + 5, b + 4), (b, b + 2, b + 4), (b + 1, b + 5, b + 3)]
    bag.add(M.from_polys(v, polys, roof, crease=10.0), hull=False)


def build_plant(a, rng, cars):
    bag = Bag(a.part("plant"))
    _hall(bag, HALL_B, rng)
    _hall(bag, HALL_C, rng)
    _hall(bag, HALL_D, rng)
    bag.close()

    bag = Bag(a.part("works"))
    lot = (490.0, 310.0)                                    # 이 칸은 완성차 야적장이다
    for y0 in (310.0, 450.0, 590.0):                        # 북쪽
        for x0 in np.arange(-310.0, 701.0, 200.0):
            if (x0, y0) == lot or rng.random() < 0.08:
                continue
            _shed(bag, x0, y0, x0 + rng.uniform(150.0, 172.0), y0 + rng.uniform(95.0, 112.0), rng.uniform(11.0, 16.0),
                  roof="roof_metal" if rng.random() < 0.2 else "roof_teal")
    for y0 in (40.0, 180.0, 320.0, 460.0, 600.0):           # 지류 서쪽
        for x0 in np.arange(-1560.0, -559.0, 200.0):
            if rng.random() < 0.1:
                continue
            _shed(bag, x0, y0, x0 + rng.uniform(150.0, 170.0), y0 + rng.uniform(95.0, 112.0), rng.uniform(11.0, 16.0),
                  roof="roof_metal" if rng.random() < 0.2 else "roof_teal")
    _shed(bag, -300.0, 165.0, X_PERI_W - 30.0, 262.0, 13.0)
    for y0 in (-1060.0, -1230.0, -1400.0):                  # 강 건너
        for x0 in np.arange(-900.0, 301.0, 240.0):
            if rng.random() < 0.3:
                continue
            _shed(bag, x0, y0, x0 + rng.uniform(140.0, 200.0), y0 + rng.uniform(90.0, 120.0), rng.uniform(12.0, 18.0),
                  roof="roof_metal" if rng.random() < 0.5 else "roof_teal")
    bag.flat((lot[0] - 4.0, lot[1] - 4.0, lot[0] + 172.0, lot[1] + 112.0), Z_ROAD, "asphalt")
    for row in range(10):
        for k in range(32):
            if cars.rng.random() < 0.92:
                cars.put(lot[0] + 4.0 + k * 5.1, lot[1] + 3.0 + row * 10.5 + (row % 2) * 2.4 - (1 - row % 2) * 1.0, True)
    bag.close()


def build_town(a, rng):
    bag = Bag(a.part("town"))
    blocks = []
    for cx, cy, nx, ny in ((-700, 900, 4, 2), (-250, 960, 3, 3), (250, 915, 4, 2), (640, 985, 3, 3), (-1200, 1000, 3, 3),
                           (0, 1160, 4, 2), (-900, 1250, 3, 2), (500, 1250, 4, 2), (-1750, 1100, 3, 3)):
        blocks.append((cx - nx * 38.0, cy - ny * 32.0, cx + nx * 38.0, cy + ny * 32.0))
        for i in range(nx):
            for j in range(ny):
                x, y = cx + (i - (nx - 1) / 2) * 72.0, cy + (j - (ny - 1) / 2) * 58.0
                h = rng.randint(17, 28) * 2.9
                bag.box((x - 23.0, y - 6.0, x + 23.0, y + 6.0), Z_LAND, h, "apartment")
                for k in range(5):                          # 층마다 이어진 창을 세로 띠로 줄였다
                    xa = x - 20.5 + k * 9.1
                    bag.box((xa, y - 6.06, xa + 4.6, y + 6.06), 3.0, h - 2.0, "window_dark", hull=False)
                bag.box((x - 4.0, y - 3.0, x + 4.0, y + 3.0), h, h + 3.0, "apartment")
    for x0 in np.arange(-2150.0, X_COAST - 80.0, 50.0):     # 낮은 건물
        for y0 in np.arange(770.0, 1360.0, 50.0):
            if rng.random() < 0.5 or any(_in(b, x0 + 20.0, y0 + 18.0, 25.0) for b in blocks):
                continue
            w, d = rng.uniform(14.0, 34.0), rng.uniform(12.0, 26.0)
            x, y = x0 + rng.uniform(0.0, 10.0), y0 + rng.uniform(0.0, 10.0)
            bag.box((x, y, x + w, y + d), Z_LAND, rng.uniform(6.0, 18.0), rng.choice(("apartment", "wall_old", "concrete", "paint_grey")))
    bag.close()

    bag = Bag(a.part("hills"))
    for y, h, r in ((1750.0, (160.0, 300.0), 430.0), (2500.0, (280.0, 460.0), 540.0)):
        for x in np.arange(X_W + 300.0, 801.0, 330.0):
            _hill(bag, x + rng.uniform(-60, 60), y + rng.uniform(-120, 120), r * rng.uniform(0.85, 1.15),
                  r * rng.uniform(0.8, 1.1), rng.uniform(*h), rng)
    for x in np.arange(X_W + 300.0, 301.0, 380.0):          # 강 건너 먼 산
        _hill(bag, x + rng.uniform(-60, 60), -2150.0 + rng.uniform(-100, 100), 430.0, 380.0, rng.uniform(110.0, 220.0), rng)
    bag.close()


# ---------------------------------------------------------------- 부두와 하구
def _ship(bag, x, y):
    """자동차 운반선. 뱃머리가 +X 다."""
    def ring(s, b, z0, z1):
        return [(x + s, y - b, z0), (x + s, y + b, z0), (x + s, y + b, z1), (x + s, y - b, z1)]

    beam = ((-100.0, 14.5), (-92.0, 16.0), (62.0, 16.0), (82.0, 12.5), (95.0, 6.0), (100.0, 1.2))
    bag.add(M.loft([ring(s, b, Z_BED, 9.0) for s, b in beam], "ship_blue"), hull=False)
    bag.add(M.loft([ring(s + (2.0 if s > 90 else 0.0), b, 9.0, 31.0) for s, b in beam], "paint_white"), hull=False)
    bag.part.hull_box(162.0, 32.0, 31.0 - Z_BED, at=(x - 19.0, y, (31.0 + Z_BED) / 2))
    bag.part.hull([q for s, b in beam[2:] for q in ring(s, b, Z_BED, 31.0)])
    bag.box((x + 58.0, y - 17.5, x + 72.0, y + 17.5), 31.0, 34.5, "paint_white")             # 조타실
    bag.box((x + 71.95, y - 17.0, x + 72.05, y + 17.0), 32.6, 33.8, "window_dark", hull=False)
    bag.box((x - 82.0, y - 5.0, x - 72.0, y + 5.0), 31.0, 38.0, "ship_blue")                 # 굴뚝
    bag.box((x - 96.0, y + 16.0, x - 78.0, y + 16.4), 4.0, 22.0, "paint_grey", hull=False)   # 선미 램프 문


def _lighthouse(bag, x, y, z, mat, h):
    bag.add(M.cone(h * 0.19, h * 0.13, h, mat, seg=12, at=(x, y, z + h / 2)))
    bag.add(M.cyl(h * 0.18, 0.25, "paint_grey", seg=12, at=(x, y, z + h + 0.12)), hull=False)
    bag.add(M.cyl(h * 0.09, h * 0.16, "lamp_white", seg=10, at=(x, y, z + h * 1.08 + 0.25)), hull=False)
    bag.add(M.cone(h * 0.12, 0.02, h * 0.10, "safety_red", seg=10, at=(x, y, z + h * 1.21 + 0.25)), hull=False)


def build_harbor(a, rng, cars):
    bag = Bag(a.part("harbor"))
    bag.box(QUAY, Z_BED, Z_ROAD, "concrete")
    bag.flat((QUAY[0] + 1.0, QUAY[1] + 1.0, QUAY[2] - 1.0, QUAY[1] + 1.3), Z_ROAD + 0.004, "line_yellow")
    for x in np.arange(QUAY[0] + 10.0, QUAY[2] - 5.0, 20.0):
        bag.add(M.cyl(0.28, 0.6, "steel_dark", seg=8, at=(float(x), QUAY[1] + 0.6, Z_ROAD + 0.3)))
    for y in (-100.0, -106.0, -118.0, -124.0, -136.0, -142.0, -154.0, -160.0):          # 선적을 기다리는 차
        for x0 in (QUAY[0] + 12.0, QUAY[0] + 140.0):
            for k in range(40):
                cars.put(x0 + k * 2.6, y, False)
    _ship(bag, (QUAY[0] + QUAY[2]) / 2, QUAY[1] - 19.0)
    _lighthouse(bag, QUAY[2] - 6.0, QUAY[1] + 6.0, Z_ROAD, "safety_red", 7.0)

    # 강 건너: 저장 탱크, 굴뚝, 방파제와 등대
    for x in np.arange(-900.0, 421.0, 75.0):
        for y in (-640.0, -715.0, -790.0, -865.0):
            if rng.random() < 0.35:
                continue
            r, h = rng.uniform(18.0, 26.0), rng.uniform(12.0, 18.0)
            bag.add(M.cyl(r, h, "paint_white", seg=18, at=(float(x), y, Z_LAND + h / 2)))
            bag.add(M.cone(r, 0.5, 2.2, "paint_grey", seg=18, at=(float(x), y, Z_LAND + h + 1.1)), hull=False)
    for x, y, h in ((-200.0, -980.0, 120.0), (150.0, -1010.0, 100.0), (-650.0, -990.0, 110.0)):
        for k in range(5):
            r0, r1 = 4.2 - 0.36 * k, 4.2 - 0.36 * (k + 1)
            bag.add(M.cone(r0, r1, h / 5, "paint_white" if k % 2 else "safety_red", seg=12, at=(x, y, Z_LAND + h / 5 * (k + 0.5))))
    mole = _seg((648.0, -606.0), (770.0, -520.0), 40.0)
    _ribbon(bag, mole, 9.0, Z_BED, 1.2, "riprap")
    _lighthouse(bag, mole[-1][0] - 3.0, mole[-1][1] - 2.0, 1.2, "paint_white", 12.0)
    bag.close()


def assets():
    a = Asset("surroundings")
    rng = random.Random(3)
    roads = _roads()
    build_land(a, rng)
    cars = build_roads(a, roads)
    build_trees(a, roads)
    build_plant(a, rng, cars)
    build_town(a, rng)
    build_harbor(a, rng, cars)
    cars.bag.close()
    return [a]
