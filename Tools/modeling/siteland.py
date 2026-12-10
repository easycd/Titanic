"""외부 지형 자료. Tools/geo/ulsan.json.gz (실측 지도·고도) 를 읽어 물과 땅, 높이, 지면 종류를 격자로 만든다.

좌표는 공장 좌표(m). 격자는 둘이다: 공장 둘레를 1 m 로 담는 가까운 격자와 전체를 5 m 로 담는 먼 격자.
"""
import gzip
import json
import os

import numpy as np
from PIL import Image, ImageDraw
from scipy import ndimage

HERE = os.path.dirname(os.path.abspath(__file__))
DATA = os.path.join(HERE, "..", "geo", "ulsan.json.gz")

Z_WATER = -3.5                      # 수면. 공장 바닥(해발 약 4 m)이 0 이다
Z_LAND = -0.20                      # 공장 부지의 지면
BLD = (-14.0, -14.0, 194.0, 122.0)  # 의장 건물과 에이프런. 이 안은 건물 모델(bldg_floor)이 맡는다
SITE = (-150.0, -150.0, 1130.0, 335.0)       # EV 공장 부지 (옛 주행시험장). 지면을 평평하게 둔다
FAR = (-9000.0, -9000.0, 10000.0, 9000.0, 5.0)
NEAR = (-1600.0, -1300.0, 2600.0, 900.0, 1.0)
RIVER_SEED = (300.0, -450.0)        # 공장 앞 태화강 한가운데

# 지면 종류
URBAN, GRASS, WOOD, FARM, REED, BARE, SAND, ROCK, YARD, TOWN = range(10)
KIND_CLASS = dict(residential=TOWN, industrial=YARD, commercial=TOWN, rail_yard=BARE, farm=FARM, grass=GRASS, park=GRASS,
                  pitch=GRASS, wood=WOOD, scrub=WOOD, reed=REED, bare=BARE, sand=SAND, rock=ROCK)
ORDER = ["residential", "industrial", "commercial", "rail_yard", "farm", "bare", "grass", "park", "pitch", "scrub", "wood",
         "reed", "sand", "rock"]


def load():
    with gzip.open(DATA, "rt", encoding="utf-8") as f:
        return json.load(f)


class Grid:
    """축에 나란한 격자. 값은 칸 중심에 있고, at() 은 쌍선형 보간한다."""

    def __init__(self, box):
        self.x0, self.y0, self.x1, self.y1, self.step = box
        self.nx = int(round((self.x1 - self.x0) / self.step))
        self.ny = int(round((self.y1 - self.y0) / self.step))

    def image(self):
        return Image.new("L", (self.nx, self.ny), 0)

    def px(self, pts):
        """그림 좌표. 그림의 위쪽 줄이 y0 이다 (뒤집지 않는다)."""
        return [((x - self.x0) / self.step - 0.5, (y - self.y0) / self.step - 0.5) for x, y in pts]

    def inside(self, x, y):
        return (x >= self.x0) & (x < self.x1) & (y >= self.y0) & (y < self.y1)

    def centers(self):
        return (self.x0 + (np.arange(self.nx) + 0.5) * self.step, self.y0 + (np.arange(self.ny) + 0.5) * self.step)

    def at(self, a, x, y):
        u = np.clip((np.asarray(x, float) - self.x0) / self.step - 0.5, 0, self.nx - 1.001)
        v = np.clip((np.asarray(y, float) - self.y0) / self.step - 0.5, 0, self.ny - 1.001)
        iu, iv = u.astype(int), v.astype(int)
        fu, fv = u - iu, v - iv
        return (a[iv, iu] * (1 - fu) + a[iv, iu + 1] * fu) * (1 - fv) + (a[iv + 1, iu] * (1 - fu) + a[iv + 1, iu + 1] * fu) * fv

    def pick(self, a, x, y):
        iu = np.clip(((np.asarray(x, float) - self.x0) / self.step).astype(int), 0, self.nx - 1)
        iv = np.clip(((np.asarray(y, float) - self.y0) / self.step).astype(int), 0, self.ny - 1)
        return a[iv, iu]


def _smooth(t):
    t = np.clip(t, 0.0, 1.0)
    return t * t * (3 - 2 * t)


class Land:
    def __init__(self, data=None):
        self.data = d = data or load()
        dem = d["dem"]
        self.dem_grid = Grid((dem["x0"] - dem["step"] / 2, dem["y0"] - dem["step"] / 2,
                              dem["x0"] + (dem["n"] - 0.5) * dem["step"], dem["y0"] + (dem["n"] - 0.5) * dem["step"], dem["step"]))
        raw = np.asarray(dem["z"], np.float32).reshape(dem["n"], dem["n"]) / 10.0
        self.far, self.near = Grid(FAR), Grid(NEAR)
        self.region = self._region()
        self.sd_far, self.sd_near = self._shore(self.far, raw), self._shore(self.near, raw)
        self.dem = self._ground(raw)
        self.cls_far, self.cls_near = self._classes(self.far), self._classes(self.near)

    # ------------------------------------------------------------ 물과 땅

    def _region(self):
        """지도 자료를 받은 범위(위경도 사각형)의 공장 좌표 꼭짓점."""
        pts = [p for line in self.data["coast"] for p in line] + [p for b in self.data["buildings"][::20] for p in b["p"]]
        a = np.asarray(pts)
        # 범위는 위경도 사각형이라 공장 좌표에서는 기울어진 사각형이다. 동서·남북 축으로 돌려 한계를 잡는다.
        import math
        az = math.radians(self.data["frame"]["az"])
        e = a[:, 0] * math.sin(az) - a[:, 1] * math.cos(az)
        n = a[:, 0] * math.cos(az) + a[:, 1] * math.sin(az)
        lo_e, hi_e, lo_n, hi_n = np.percentile(e, 0.5), np.percentile(e, 99.5), np.percentile(n, 0.5), np.percentile(n, 99.5)
        self._enu = (math.sin(az), math.cos(az), lo_e, hi_e, lo_n, hi_n)
        return [(ee * math.sin(az) + nn * math.cos(az), -ee * math.cos(az) + nn * math.sin(az))
                for ee, nn in ((lo_e, lo_n), (hi_e, lo_n), (hi_e, hi_n), (lo_e, hi_n))]

    def in_region(self, x, y):
        s, c, lo_e, hi_e, lo_n, hi_n = self._enu
        e, n = x * s - y * c, x * c + y * s
        return (e > lo_e) & (e < hi_e) & (n > lo_n) & (n < hi_n)

    def _shore(self, g, raw):
        """물가까지의 거리 (m). 땅은 양수, 물은 음수."""
        cx, cy = g.centers()
        gx, gy = np.meshgrid(cx, cy)
        out = ~self.in_region(gx, gy)                               # 지도 자료가 없는 바깥
        img = g.image()
        dr = ImageDraw.Draw(img)
        for line in self.data["coast"]:
            dr.line(g.px(line), fill=1, width=1)                    # 해안선은 벽
        free = ~out & (np.asarray(img) == 0)
        lab, _ = ndimage.label(free)
        seed = lab[int((RIVER_SEED[1] - g.y0) / g.step), int((RIVER_SEED[0] - g.x0) / g.step)]
        low = self.dem_grid.at(raw, gx[::4, ::4], gy[::4, ::4]) < 0.3 - self.data["frame"]["site_elev"]
        sub = lab[::4, ::4]
        n = int(lab.max()) + 1
        share = np.bincount(sub.ravel(), weights=low.ravel(), minlength=n) / np.maximum(np.bincount(sub.ravel(), minlength=n), 1)
        sea = share > 0.7                                           # 곶에 막혀 강과 이어지지 않는 바다 조각
        sea[0] = False
        sea[seed] = True
        water = sea[lab]
        img = g.image()
        dr = ImageDraw.Draw(img)
        for w in self.data["water"]:
            dr.polygon(g.px(w["p"]), fill=1)
            for h in w["holes"]:
                dr.polygon(g.px(h), fill=0)
        water |= np.asarray(img) > 0
        if out.any():                                               # 지도가 없는 먼 곳은 고도로 가른다 (바다는 0 이하)
            water[out] = self.dem_grid.at(raw, gx[out], gy[out]) < 0.2 - self.data["frame"]["site_elev"]
        d = ndimage.distance_transform_edt(~water) - ndimage.distance_transform_edt(water)
        return (np.where(d > 0, d - 0.5, d + 0.5) * g.step).astype(np.float32)

    def shore(self, x, y):
        x, y = np.asarray(x, float), np.asarray(y, float)
        return np.where(self.near.inside(x, y), self.near.at(self.sd_near, x, y), self.far.at(self.sd_far, x, y))

    # ------------------------------------------------------------ 높이

    def _ground(self, raw):
        """고도 자료에서 건물 높이를 걷어 내고 평지를 고른다. 위성 고도는 지붕과 나무 위를 잰 값이다."""
        g = self.dem_grid
        img = g.image()
        dr = ImageDraw.Draw(img)
        for b in self.data["buildings"]:
            dr.polygon(g.px(b["p"]), fill=1, outline=1)
        built = ndimage.binary_dilation(np.asarray(img) > 0, iterations=2)
        ok = (~built).astype(np.float32)
        fill = ndimage.gaussian_filter(raw * ok, 3.0) / np.maximum(ndimage.gaussian_filter(ok, 3.0), 1e-3)
        z = np.where(built, fill, raw)
        flat = ndimage.gaussian_filter(ndimage.grey_opening(z, size=7), 3.0)     # 150 m 보다 좁은 돌출을 지운다
        hill = _smooth((ndimage.gaussian_filter(z, 4.0) - 9.0) / 16.0)
        z = flat * (1 - hill) + ndimage.gaussian_filter(z, 0.8) * hill
        cx, cy = g.centers()
        gx, gy = np.meshgrid(cx, cy)
        dx = np.maximum(np.maximum(SITE[0] - gx, gx - SITE[2]), 0)
        dy = np.maximum(np.maximum(SITE[1] - gy, gy - SITE[3]), 0)
        w = _smooth(1.0 - np.hypot(dx, dy) / 120.0)                 # 부지 안은 평평하게
        return (z * (1 - w) + Z_LAND * w).astype(np.float32)

    def height(self, x, y):
        x, y = np.asarray(x, float), np.asarray(y, float)
        d = self.shore(x, y)
        z = np.maximum(self.dem_grid.at(self.dem, x, y), Z_WATER + 0.8)
        z = np.minimum(z, Z_WATER - 0.5 + np.maximum(d, 0) * 0.75)                # 둑 비탈
        return np.where(d > 0, z, Z_WATER - 0.5 + np.maximum(d, -40.0) * 0.12)    # 물 밑

    # ------------------------------------------------------------ 지면 종류

    def _classes(self, g):
        img = g.image()
        dr = ImageDraw.Draw(img)
        dr.rectangle([0, 0, g.nx, g.ny], fill=255)
        for kind in ORDER:
            for a in self.data["areas"]:
                if a["k"] == kind:
                    dr.polygon(g.px(a["p"]), fill=KIND_CLASS[kind])
        cls = np.asarray(img).copy()
        cx, cy = g.centers()
        gx, gy = np.meshgrid(cx, cy)
        unknown = cls == 255
        # 지도에 토지 이용이 없는 곳: 산은 숲, 건물·도로 가까이는 시가지, 나머지는 풀밭
        img = g.image()
        dr = ImageDraw.Draw(img)
        for b in self.data["buildings"]:
            dr.polygon(g.px(b["p"]), fill=1, outline=1)
        for r in self.data["roads"]:
            if r["c"] in ("residential", "service", "tertiary", "secondary", "primary", "trunk", "unclassified", "living_street"):
                dr.line(g.px(r["p"]), fill=1, width=1)
        near_built = ndimage.distance_transform_edt(np.asarray(img) == 0) * g.step < 110.0
        zg = self.dem_grid.at(self.dem, gx, gy)
        cls[unknown] = np.where(zg[unknown] > 11.0, WOOD, np.where(near_built[unknown], URBAN, GRASS))    # 이 일대의 산은 거의 숲이다
        d = self.near.at(self.sd_near, gx, gy) if g is self.near else self.far.at(self.sd_far, gx, gy)
        hard = (cls == URBAN) | (cls == YARD) | (cls == TOWN)
        cls[(d < 7.0) & hard] = ROCK                                 # 시가지 물가는 호안 사석
        cls[(d < 2.0) & ~hard] = BARE                                # 자연 물가는 뻘
        if g is self.near:
            cls = self._riverside(g, cls, d)
        sx = (gx > SITE[0] + 30) & (gx < SITE[2] - 30) & (gy > SITE[1] + 60) & (gy < SITE[3] - 20)
        cls[sx & (cls != ROCK)] = YARD
        return cls

    def _riverside(self, g, cls, d):
        """공장 서쪽, 간선도로와 강 사이의 둔치는 억새밭이다 (태화강 하구 억새 군락). 물가에서 큰 도로를 넘지 않고 닿는 땅을 찾는다."""
        img = g.image()
        dr = ImageDraw.Draw(img)
        for r in self.data["roads"]:
            if r["c"] in ("trunk", "primary", "secondary", "trunk_link", "primary_link"):
                dr.line(g.px(r["p"]), fill=1, width=int(9 / g.step))
        open_land = (np.asarray(img) == 0) & (d > 0) & (d < 420.0)
        lab, _ = ndimage.label(open_land)
        touch = np.unique(lab[(d > 0) & (d < 3.0) & open_land])
        side = np.isin(lab, touch[touch > 0])
        cx, cy = g.centers()
        side &= (cls == GRASS) | (cls == URBAN)
        side &= (cx[None, :] < 150.0) & (cy[:, None] < -125.0)
        out = cls.copy()
        out[side & (d > 2.0)] = REED
        return out

    def kind(self, x, y):
        x, y = np.asarray(x, float), np.asarray(y, float)
        return np.where(self.near.inside(x, y), self.near.pick(self.cls_near, x, y), self.far.pick(self.cls_far, x, y))
