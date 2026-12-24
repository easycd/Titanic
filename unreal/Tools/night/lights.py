"""밤 조명: 새 등의 자리, 기존 등의 자리, 바닥 빛 지도를 만든다.

  python Tools/night/lights.py            # 자리와 빛 지도를 만들고 간섭을 확인한다
결과
  Content/Data/lights.json                새 등과 기존 등의 자리 (공장 좌표, m)
  SourceArt/Night/LightMap.png            위에서 본 바닥 빛. R G = 빛이 오는 쪽(가로 방향), B = 밝기의 제곱근, A = 빛이 닿는 높이
layout.json 과 기존 GLB 는 읽기만 한다. 등이 닿으면 안 되는 자리는 GLB 의 삼각형을 그대로 뿌려서 찾는다.
"""
import csv, glob, json, math, os, struct, sys
import numpy as np
from PIL import Image
from scipy import ndimage as ndi
from scipy.spatial import cKDTree

ROOT = os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", ".."))
sys.path.insert(0, os.path.join(ROOT, "Tools", "layout"))
import yard as Y

MODELS = os.path.join(ROOT, "SourceArt", "Models")
AREA, STEP = (-150.0, -560.0, 3990.0, 350.0), 0.5               # 새 등을 세우는 곳
MAP0, MAPN, TEXEL = (-1400.0, -1450.0), (4096, 2048), 1.4        # 빛 지도: 왼쪽 아래 모서리, 화소 수, 화소 크기
Z0, ZSTEP = -10.0, 0.4                                           # A 채널의 높이 = Z0 + ZSTEP * 값
LUX = 120.0                                                      # B 채널 1.0 의 밝기 (lux). 실제 도로 등은 노면에서 10~30 lux
ROAD = dict(height=10.0, arm=2.4, spacing=35.0, flux=11000.0)
MAST = dict(height=38.0, base=1.2, want=38.0, peak=62.0)         # 경기장 조명탑. height: 등판 가운데, base: 기초의 반지름


# ---- GLB 읽기 ----------------------------------------------------------------
def triangles(name, skip=()):
    """(재질, 삼각형 꼭짓점 n x 3 x 3) 을 차례로 준다."""
    with open(os.path.join(MODELS, f"surroundings__{name}.glb"), "rb") as f:
        b = f.read()
    n = struct.unpack("<I", b[12:16])[0]
    j, body = json.loads(b[20:20 + n]), b[28 + n:]

    def acc(i):
        a = j["accessors"][i]
        v = j["bufferViews"][a["bufferView"]]
        k = {"SCALAR": 1, "VEC3": 3}[a["type"]]
        t = {5126: "<f4", 5125: "<u4", 5123: "<u2"}[a["componentType"]]
        return np.frombuffer(body, t, a["count"] * k, v.get("byteOffset", 0) + a.get("byteOffset", 0)).reshape(-1, k)
    for p in j["meshes"][0]["primitives"]:
        mat = j["materials"][p["material"]]["name"]
        if mat in skip:
            continue
        q = acc(p["attributes"]["POSITION"])
        q = np.c_[q[:, 0], -q[:, 2], q[:, 1]].astype(float)
        yield mat, q[acc(p["indices"]).ravel()].reshape(-1, 3, 3), acc(p["attributes"]["NORMAL"])[acc(p["indices"]).ravel()[::3]]


def sprinkle(t, step):
    """삼각형을 step 간격의 점으로 채운다."""
    area = np.linalg.norm(np.cross(t[:, 1] - t[:, 0], t[:, 2] - t[:, 0]), axis=1) / 2
    longest = np.max([np.linalg.norm(t[:, i] - t[:, i - 1], axis=1) for i in range(3)], axis=0)
    n = np.maximum(np.ceil(area / step ** 2 * 2.0), np.ceil(longest / step) + 1).astype(int)
    i = np.repeat(np.arange(len(t)), n)
    k = np.arange(len(i)) - np.repeat(np.cumsum(n) - n, n)
    a, b = np.modf((k + 0.5) * 0.7548776662466927)[0], np.modf((k + 0.5) * 0.5698402909980532)[0]     # 고르게 퍼지는 수열
    f = a + b > 1.0
    a[f], b[f] = 1.0 - a[f], 1.0 - b[f]
    return t[i, 0] + (t[i, 1] - t[i, 0]) * a[:, None] + (t[i, 2] - t[i, 0]) * b[:, None]


class Grid:
    def __init__(self, x0, y0, nx, ny, step):
        self.x0, self.y0, self.nx, self.ny, self.step = x0, y0, nx, ny, step

    def index(self, x, y):
        i, j = np.floor((np.asarray(x) - self.x0) / self.step).astype(int), np.floor((np.asarray(y) - self.y0) / self.step).astype(int)
        return i, j, (i >= 0) & (i < self.nx) & (j >= 0) & (j < self.ny)

    def top(self, names, pick=lambda m: True, box=None):
        """그 자리의 가장 높은 면."""
        out = np.full((self.ny, self.nx), -np.inf, np.float32)
        for t in self.pieces(names, pick):
            i, j, ok = self.index(t[:, 0], t[:, 1])
            np.maximum.at(out, (j[ok], i[ok]), t[ok, 2].astype(np.float32))
        return out

    def pieces(self, names, pick=lambda m: True):
        x1, y1 = self.x0 + self.nx * self.step, self.y0 + self.ny * self.step
        for name in names:
            for mat, t, _ in triangles(name):
                if not pick(mat):
                    continue
                lo, hi = t.min(axis=1), t.max(axis=1)
                t = t[(hi[:, 0] > self.x0) & (lo[:, 0] < x1) & (hi[:, 1] > self.y0) & (lo[:, 1] < y1)]
                for k in range(0, len(t), 20000):
                    yield sprinkle(t[k:k + 20000], self.step)

    def at(self, a, x, y):
        i, j, ok = self.index(x, y)
        return np.where(ok, a[np.clip(j, 0, self.ny - 1), np.clip(i, 0, self.nx - 1)], np.nan)

    def disc(self, points, r, mask=None):
        m = np.zeros((self.ny, self.nx), bool) if mask is None else mask
        i, j, ok = self.index(points[:, 0], points[:, 1])
        m[j[ok], i[ok]] = True
        return ndi.distance_transform_edt(~m) * self.step < r


def names(*heads):
    out = [os.path.basename(f)[14:-4] for f in glob.glob(os.path.join(MODELS, "surroundings__*.glb"))]
    return sorted(n for n in out if n.startswith(heads) and not n.startswith("tree__"))


def dense(p, step=0.5):
    p = np.asarray(p, float)[:, :2]
    s = np.r_[0, np.cumsum(np.hypot(*np.diff(p, axis=0).T))]
    t = np.linspace(0, s[-1], max(int(s[-1] / step), 1) + 1)
    return np.c_[np.interp(t, s, p[:, 0]), np.interp(t, s, p[:, 1])]


# ---- 자리 --------------------------------------------------------------------
class Site:
    """새 등을 세울 수 있는 곳."""

    def __init__(self):
        with open(os.path.join(ROOT, "Content", "Data", "layout.json"), encoding="utf-8") as f:
            self.yard = json.load(f)["yard"]
        with open(os.path.join(ROOT, "Content", "Data", "yard_ground.json"), encoding="utf-8") as f:
            g = json.load(f)
        x0, y0, x1, y1 = AREA
        G = self.G = Grid(x0, y0, int((x1 - x0) / STEP), int((y1 - y0) / STEP), STEP)
        z = G.top(["land", "roads", "yard"], lambda m: m not in ("t_metal", "t_lit"))
        bad = ~np.isfinite(z)
        self.water = ndi.binary_opening(bad, iterations=2)          # 땅이 없는 곳
        self.z = z = z[tuple(ndi.distance_transform_edt(bad, return_distances=False, return_indices=True))]
        low, high = np.zeros(z.shape, bool), np.zeros(z.shape, bool)
        self.solid_top = z.copy()
        for t in G.pieces(names("plant", "f", "factories", "town", "yardworks", "works", "covers", "port", "green", "cars", "roads"),
                          lambda m: m not in ("walk_l", "walk_r", "g_asphalt", "g_bare", "g_rock") and not m.startswith("road_")):
            i, j, ok = G.index(t[:, 0], t[:, 1])
            i, j, h = i[ok], j[ok], t[ok, 2]
            over = h - z[j, i]
            np.maximum.at(self.solid_top, (j, i), h.astype(z.dtype))
            k = (over > 0.35) & (over < ROAD["height"] + 1.0)
            low[j[k], i[k]] = True
            k = over > 0.35
            high[j[k], i[k]] = True
        road = np.isfinite(G.top(["roads", "yard"], lambda m: m.startswith("road_")))
        self.load = [dense(p, 2.0) for k, p in g["paths"].items() if k.startswith(("load", "link"))]
        self.paths = np.vstack([dense(p) for p in g["paths"].values()])
        r = self.yard["flow"]["robot"]
        rows = list(Y.slots(self.yard))
        self.slots = np.array([(r[5], r[6], r[7]) for r in rows])
        self.zone = np.array([r[8] for r in rows])
        a = np.radians(self.slots[:, 2])
        fw, sd = np.c_[np.cos(a), np.sin(a)], np.c_[-np.sin(a), np.cos(a)]
        w, d = self.yard["slot"]["width"] / 2, self.yard["slot"]["pitch"] / 2
        cells = np.vstack([self.slots[:, :2] + fw * u * d + sd * v * w for u in np.linspace(-1, 1, 13) for v in np.linspace(-1, 1, 7)])
        # 로봇이 차를 들고 다니는 곳: 띠 옆 통로, 인계장 둘레, 남북 길, 대기 자리
        lanes = [np.array([(x, y) for x in np.arange(p[0], p[2], 0.5) for y in np.arange(p[1], p[3], 0.5)]) for h in self.yard["flow"]["hubs"] for p in h["pad"]]
        for h in self.yard["flow"]["hubs"]:
            for x in h["corridor"]:
                lanes.append(dense([(x, h["pad"][0][1] - 8.0), (x, max(p[3] for p in h["pad"]) + 50.0)]))
            lanes.append(np.array(h["homes"])[:, :2])
        aisles = []
        for q in self.yard["zones"]:
            t = math.radians(q["yaw"])
            u, v = np.array([math.cos(t), math.sin(t)]), np.array([-math.sin(t), math.cos(t)])
            for b in q["bands"]:
                c = np.array([k[:2] for k in b["cols"]]) @ u
                for e in (b["south"], b["north"]):
                    if e is not None:
                        aisles.append(dense([u * (c.min() - 12.0) + v * e, u * (c.max() + 6.0) + v * e]))
        self.keep = dict(칸=(cells, 1.2), 길=(self.paths, 2.6), 로봇=(np.vstack(lanes), 2.4), 통로=(np.vstack(aisles), 3.9))
        self.no, far = self.water.copy(), self.water.copy()
        for p, r in self.keep.values():
            self.no |= G.disc(p, r)
            far |= G.disc(p, r + MAST["base"])
        self.road = road
        self.no |= ndi.distance_transform_edt(~road) * STEP < 0.8
        with open(os.path.join(ROOT, "SourceArt", "Env", "trees.csv"), encoding="utf-8") as f:
            self.trees = np.array([(float(r["x"]), float(r["y"])) for r in csv.DictReader(f)])
        self.no |= G.disc(self.trees, 3.0)
        self.free_low = ~(self.no | (ndi.distance_transform_edt(~low) * STEP < 0.9))
        self.free_high = ~(self.no | far | (ndi.distance_transform_edt(~high) * STEP < MAST["base"] + 1.0) | (ndi.distance_transform_edt(~road) * STEP < MAST["base"] + 1.0))
        self.low, self.high = low, high


def road_lamps(S, old, mast):
    """완성차가 달리는 길과 선적 도로의 한쪽에 가로등을 세운다. 이미 등이 있는 곳은 건너뛴다."""
    G, flow = S.G, S.yard["flow"]
    ways = [(np.asarray(S.yard["route"], float), 2)] + [(np.asarray(w["p"], float), w["l"]) for w in flow["ways"]]
    out, missed = [], []
    have = old[:, :2].tolist()
    for n, (way, lanes) in enumerate(ways):
        p = dense(way, 0.5)
        if len(p) * 0.5 < 30.0:
            continue
        d = np.gradient(p, axis=0)
        d /= np.maximum(np.hypot(*d.T), 1e-9)[:, None]
        nl = np.c_[-d[:, 1], d[:, 0]]
        side, k = 1, int(10.0 / 0.5)
        while k < len(p) - 8:
            if sum(mast_light(p[k, 0] - m[0], p[k, 1] - m[1], math.radians(m[3])) for m in mast) > 12.0:      # 조명탑이 이미 비춘다
                k += 10
                continue
            if np.min(np.hypot(*(np.array(have) - p[k]).T)) < ROAD["spacing"] * 0.72:
                k += 6
                continue
            found = None
            for shift in sorted(range(-16, 17, 2), key=abs):         # 앞뒤로 8 m 까지 옮겨 본다
                i = min(max(k + shift, 0), len(p) - 1)
                for s in (side, -side):
                    for off in np.arange(2.8, 9.1, 0.4):
                        q = p[i] + nl[i] * s * off
                        z, zr = G.at(S.z, *q), G.at(S.z, *p[i])
                        if G.at(S.free_low, *q) == 1 and abs(z - zr) < 0.8:
                            found = (q, -nl[i] * s, z, s, i)
                            break
                    if found:
                        break
                if found:
                    break
            if found:
                q, to, z, side, i = found
                out.append((q[0], q[1], float(z), math.degrees(math.atan2(to[1], to[0]))))
                have.append((q + to * ROAD["arm"]).tolist())
                k = max(i, k) + int(ROAD["spacing"] / 0.5)
            else:
                missed.append((n, *p[k].round(0).tolist()))
                k += int(8.0 / 0.5)
    return np.array(out), missed


def mast_light(dx, dy, yaw):
    """조명탑 한 기의 수평면 밝기 (lux). 등판이 보는 쪽(yaw)으로 좌우 80도까지, 100 m 너머까지 고르게 던진다."""
    r = np.hypot(dx, dy)
    f = (dx * math.cos(yaw) + dy * math.sin(yaw)) / np.maximum(r, 0.1)
    side = np.clip((f + 0.05) / 0.75, 0.0, 1.0)
    side = side * side * (3.0 - 2.0 * side)
    near = 0.35 + 0.65 * np.clip(r / 30.0, 0.0, 1.0)                 # 발밑은 겨냥하지 않아 덜 밝다
    side = np.where(r < 14.0, np.maximum(side, 0.45 * (1.0 - r / 14.0)), side)
    return MAST["peak"] * near * side / (1.0 + (r / 105.0) ** 3.2)


def masts(S):
    """칸이 고르게 밝아질 때까지, 가장 도움이 되는 자리와 방향의 조명탑을 하나씩 세운다."""
    G = S.G
    j, i = np.nonzero(S.free_high)
    pick = (i % 10 == 0) & (j % 10 == 0)
    c = np.c_[G.x0 + (i[pick] + 0.5) * STEP, G.y0 + (j[pick] + 0.5) * STEP]
    dist, _ = cKDTree(S.slots[:, :2]).query(c)
    c = c[dist < 22.0]
    yaws = np.radians(np.arange(0.0, 360.0, 15.0))
    want = MAST["want"]
    quay = np.vstack([p[::4] for p in S.load])                      # 선적 도로와 배 경사로 앞도 비춘다
    pts = np.vstack([S.slots[::7, :2], quay])
    e = np.zeros(len(pts), np.float32)
    dx, dy = pts[None, :, 0] - c[:, 0, None], pts[None, :, 1] - c[:, 1, None]
    gain = np.stack([mast_light(dx, dy, a) for a in yaws]).astype(np.float32)        # 방향 x 자리 x 칸
    ok = np.ones(len(c), bool)
    out = []
    while ok.any() and len(out) < 40:
        g = np.stack([(np.minimum(e + q, want) - np.minimum(e, want)).sum(axis=1) for q in gain]) * ok
        a, k = np.unravel_index(int(np.argmax(g)), g.shape)
        if g[a, k] < want * len(pts) * 0.003:
            break
        out.append((*c[k], float(G.at(S.z, *c[k])), math.degrees(yaws[a])))
        e += gain[a, k]
        ok &= np.hypot(*(c - c[k]).T) > 40.0
    out = np.array(out)
    full = sum(mast_light(S.slots[:, 0] - m[0], S.slots[:, 1] - m[1], math.radians(m[3])) for m in out)
    for z in "ABC":
        v = full[S.zone == z]
        print(f"  주차장 {z}: 칸 {len(v)}, 밝기 최소 {v.min():.1f} 하위 5% {np.percentile(v, 5):.1f} 중간 {np.median(v):.1f} 최대 {v.max():.1f} lux")
    v = sum(mast_light(quay[:, 0] - m[0], quay[:, 1] - m[1], math.radians(m[3])) for m in out)
    print(f"  선적 도로와 부두 길: 최소 {v.min():.1f} 중간 {np.median(v):.1f} lux")
    return out


# ---- 기존 등 -----------------------------------------------------------------
def lin(h):
    v = np.array([int(h[i:i + 2], 16) / 255.0 for i in (0, 2, 4)])
    return np.where(v <= 0.04045, v / 12.92, ((v + 0.055) / 1.055) ** 2.4)


def old_street():
    """a_site.build_street 가 works 에 새겨 넣은 가로등 455개의 머리 (x, y, 밑면 높이, 길이 방향 각)."""
    with open(os.path.join(MODELS, "surroundings__works.glb"), "rb") as f:
        b = f.read()
    n = struct.unpack("<I", b[12:16])[0]
    j, body = json.loads(b[20:20 + n]), b[28 + n:]
    out = []
    for p in j["meshes"][0]["primitives"]:
        if j["materials"][p["material"]]["name"] != "t_metal":
            continue

        def acc(k):
            a = j["accessors"][p["attributes"][k]]
            v = j["bufferViews"][a["bufferView"]]
            return np.frombuffer(body, "<f4", a["count"] * int(a["type"][-1]), v.get("byteOffset", 0) + a.get("byteOffset", 0)).reshape(a["count"], -1)
        q, nn, c = acc("POSITION"), acc("NORMAL"), acc("COLOR_0")
        m = (np.abs(c[:, :3] - lin("c9ccce")).max(axis=1) < 2e-3) & (nn[:, 1] > 0.9)
        v = np.c_[q[m][:, 0], -q[m][:, 2], q[m][:, 1]]
        v = v[:len(v) // 4 * 4].reshape(-1, 4, 3)
        e, g = v[:, 1] - v[:, 0], v[:, 2] - v[:, 1]
        le, lg = np.linalg.norm(e, axis=1), np.linalg.norm(g, axis=1)
        k = (np.abs(np.maximum(le, lg) - 0.75) < 0.02) & (np.abs(np.minimum(le, lg) - 0.28) < 0.02)
        ax = np.where((le > lg)[:, None], e, g)[k]
        out += np.c_[v[k].mean(axis=1) - (0, 0, 0.14), np.degrees(np.arctan2(ax[:, 1], ax[:, 0]))].tolist()
    return np.array(out)


def old_flood():
    """plant_kit 의 구내 투광등 363개 (x, y, 렌즈 가운데 높이, 비추는 쪽 각). 등 하나에 렌즈가 셋이다."""
    found = []
    for name in names("yardworks"):
        for mat, t, n in triangles(name):
            if mat != "t_lit":
                continue
            e = np.ptp(t, axis=1)
            n = np.c_[n[:, 0], -n[:, 2], n[:, 1]]
            k = (np.abs(np.hypot(e[:, 0], e[:, 1]) - 0.4) < 0.02) & (np.abs(e[:, 2] - 0.19) < 0.02) & (np.abs(n[:, 2]) < 0.2)
            found += np.unique(np.c_[(t[k].max(axis=1) + t[k].min(axis=1)) / 2, n[k, :2]].round(2), axis=0).tolist()
    f = np.array(found)
    out, used = [], np.zeros(len(f), bool)
    tree = cKDTree(f[:, :3])
    for i in range(len(f)):
        near = [k for k in tree.query_ball_point(f[i, :3], 0.8) if not used[k]]
        if len(near) == 3:                                          # 가운데 렌즈
            used[near] = True
            out.append((*f[i, :3], math.degrees(math.atan2(f[i, 4], f[i, 3]))))
    assert used.all(), f"짝이 안 맞는 투광등 렌즈 {(~used).sum()}"
    return np.array(out)


# ---- 빛 지도 -----------------------------------------------------------------
def light_map(road, mast, street, flood, ships):
    nx, ny = MAPN
    G = Grid(*MAP0, nx, ny, TEXEL)
    solid = G.top(names("plant", "f", "factories", "town"))                 # 지붕 높이. 빛을 가리고, 건물 안에는 빛을 두지 않는다
    land = G.top(["land", "roads"], lambda m: m != "t_metal")
    land = np.where(np.isfinite(land), land, -5.0)
    solid = np.where(solid > land + 2.5, solid, -np.inf)
    E = np.zeros((ny, nx), np.float32)
    D = np.zeros((ny, nx, 2), np.float32)
    H = np.zeros((ny, nx), np.float32)

    def add(x, y, z, reach, h, value):
        """등 하나. value(dx, dy, r2) = 바닥의 밝기."""
        i, j, _ = G.index(x, y)
        k = int(reach / TEXEL) + 1
        i0, i1, j0, j1 = max(i - k, 0), min(i + k + 1, nx), max(j - k, 0), min(j + k + 1, ny)
        if i0 >= i1 or j0 >= j1:
            return
        gx, gy = np.meshgrid(G.x0 + (np.arange(i0, i1) + 0.5) * TEXEL, G.y0 + (np.arange(j0, j1) + 0.5) * TEXEL)
        dx, dy = gx - x, gy - y
        r = np.hypot(dx, dy)
        e = value(dx, dy, r) * np.clip((reach - r) / (reach * 0.25), 0.0, 1.0)
        for t in np.linspace(0.08, 0.97, max(6, min(int(reach / 4.0), 26))):      # 등과 바닥 사이를 건물이 가리는가
            a, b, ok = G.index(x + dx * t, y + dy * t)
            top = np.where(ok, solid[np.clip(b, 0, ny - 1), np.clip(a, 0, nx - 1)], -np.inf)
            e = np.where(top > z - (h - 0.5) * t, 0.0, e)
        s = np.sqrt(r * r + h * h)
        E[j0:j1, i0:i1] += e
        D[j0:j1, i0:i1, 0] -= e * dx / s
        D[j0:j1, i0:i1, 1] -= e * dy / s
        H[j0:j1, i0:i1] += e * (z - 0.4 * h)                       # 등 높이의 60% 위로는 빛을 올리지 않는다. 배 갑판과 지붕이 밝아지지 않는다

    def street_light(x, y, z, yaw, h, flux):
        """길을 따라 길게 퍼지는 배광. yaw = 팔이 뻗은 쪽."""
        c, s = math.cos(math.radians(yaw)), math.sin(math.radians(yaw))

        def value(dx, dy, r):
            a, b = dx * c + dy * s, -dx * s + dy * c                # a: 길을 가로질러, b: 길을 따라
            q = (a / 0.75) ** 2 + (b / 1.55) ** 2 + h * h
            return flux / math.pi * h * h / (0.75 * 1.55) / q ** 2 * np.where(a < 0, np.exp(a / 5.0), 1.0)
        add(x, y, z, 42.0, h, value)

    for x, y, z, yaw in road:
        c, s = math.cos(math.radians(yaw)), math.sin(math.radians(yaw))
        street_light(x + c * ROAD["arm"], y + s * ROAD["arm"], z + ROAD["height"], yaw, ROAD["height"], ROAD["flux"])
    for x, y, z, yaw in street:
        # 머리의 긴 쪽이 팔 방향이다. 팔이 어느 쪽인지는 대칭으로 둔다
        q = 7500.0 / math.pi * 81.0

        def value(dx, dy, r):
            return q / (r * r / 1.5 + 81.0) ** 2 / 1.5
        add(x, y, z, 34.0, 9.2, value)
    for x, y, z, yaw in flood:
        c, s = math.cos(math.radians(yaw)), math.sin(math.radians(yaw))

        def value(dx, dy, r):
            f = (dx * c + dy * s) / np.maximum(r, 0.1)              # 앞쪽 반만 비춘다
            d2 = r * r + 144.0
            return 26000.0 / math.pi * 12.0 / d2 ** 1.5 * np.clip(f * 1.2 + 0.25, 0.0, 1.0) * np.minimum(np.sqrt(d2) / 12.0, 2.2)
        add(x, y, z, 46.0, 12.0, value)
    for m in mast:
        add(m[0], m[1], m[2] + MAST["height"], 230.0, MAST["height"], lambda dx, dy, r, a=math.radians(m[3]): mast_light(dx, dy, a))

    lit = np.maximum(E, 1e-6)
    d, h = D / lit[..., None], H / lit
    inside = ndi.binary_opening(np.isfinite(solid), iterations=2)     # 처마나 배관처럼 가는 것은 지붕으로 치지 않는다
    for s in ships:                                                 # 배 안의 갑판에도 새지 않게 배가 있는 자리를 비운다
        gx, gy = np.meshgrid(G.x0 + (np.arange(nx) + 0.5) * TEXEL - s["x"], G.y0 + (np.arange(ny) + 0.5) * TEXEL - s["y"])
        c, k = math.cos(math.radians(s["yaw"])), math.sin(math.radians(s["yaw"]))
        inside |= (np.abs(gx * c + gy * k) < s["length"] / 2) & (np.abs(gy * c - gx * k) < s["beam"] / 2)
    E = np.where(inside, 0.0, E)                                    # 지붕 밑
    # 빛이 없는 화소의 방향과 높이는 가까운 밝은 화소의 값으로 채운다. 화소 사이를 이어 읽을 때 튀지 않는다
    k = tuple(ndi.distance_transform_edt(E < 0.02, return_distances=False, return_indices=True))
    d, h = d[k], h[k]
    rgba = np.dstack([d * 0.5 + 0.5, np.sqrt(np.clip(E / LUX, 0.0, 1.0)), np.clip((h - Z0) / ZSTEP / 255.0, 0.0, 1.0)])
    img = np.round(rgba * 255.0).astype(np.uint8)[::-1]             # 그림의 위쪽이 +Y
    os.makedirs(os.path.join(ROOT, "SourceArt", "Night"), exist_ok=True)
    Image.fromarray(img, "RGBA").save(os.path.join(ROOT, "SourceArt", "Night", "LightMap.png"))
    return G, E


def check(S, road, mast):
    """세운 등을 실제 모양의 거리로 다시 확인한다. 자리를 고를 때 쓴 격자와 따로 잰다."""
    ok = True
    foot = np.vstack([np.c_[road[:, :2], np.full(len(road), 0.30)], np.c_[mast[:, :2], np.full(len(mast), MAST["base"])]])
    need = dict(칸=0.15, 길=1.9, 로봇=1.6, 통로=2.9)                   # 길·로봇: 차 폭의 절반 1.0 + 여유
    for name, (p, _) in S.keep.items():
        d, _ = cKDTree(p).query(foot[:, :2])
        gap = d - foot[:, 2]
        ok &= bool(gap.min() > need[name])
        print(f"  {name}: 가장 가까운 거리 {gap.min():.2f} m (기준 {need[name]})")
    for name, m in (("찻길", S.road), ("낮은 물체", S.low)):
        d = S.G.at(ndi.distance_transform_edt(~m) * STEP, foot[:, 0], foot[:, 1]) - foot[:, 2]
        ok &= bool(d.min() > 0.0)
        print(f"  {name}: {d.min():.2f} m")
    head = road[:, :2] + np.c_[np.cos(np.radians(road[:, 3])), np.sin(np.radians(road[:, 3]))] * ROAD["arm"]
    d, _ = cKDTree(S.trees).query(np.vstack([head, foot[:, :2]]))
    print(f"  나무: {d.min():.2f} m")
    ok &= bool(d.min() > 1.5)
    # 조명탑 등판(z 34 m 위, 앞뒤 -1.75~2.65 m, 좌우 4.7 m)이 배나 높은 건물에 닿지 않는지
    u, v = [a.ravel() for a in np.meshgrid(np.linspace(-1.75, 2.65, 10), np.linspace(-4.7, 4.7, 20))]
    c, k = np.cos(np.radians(mast[:, 3:4])), np.sin(np.radians(mast[:, 3:4]))
    hx, hy = mast[:, 0:1] + u * c - v * k, mast[:, 1:2] + u * k + v * c
    ship = min(np.hypot(np.maximum(np.abs((hx - q["x"]) * a + (hy - q["y"]) * b) - q["length"] / 2, 0),
                        np.maximum(np.abs((hy - q["y"]) * a - (hx - q["x"]) * b) - q["beam"] / 2, 0)).min()
               for q in S.yard["ships"] for a, b in [(math.cos(math.radians(q["yaw"])), math.sin(math.radians(q["yaw"])))])
    room = (mast[:, 2:3] + 34.0 - S.G.at(S.solid_top, hx, hy)).min()
    print(f"  조명탑 등판: 배까지 {ship:.1f} m, 아래 물체와의 높이 차 {room:.1f} m")
    return ok and ship > 5.0 and room > 3.0


def main():
    S = Site()
    street, flood = old_street(), old_flood()
    print("기존 가로등", len(street), "투광등", len(flood))
    old = np.vstack([street[:, :2], flood[:, :2]])
    mast = masts(S)
    road, missed = road_lamps(S, old, mast)
    print("새 가로등", len(road), "조명탑", len(mast), "자리를 못 찾은 곳", len(missed), missed[:12])
    good = check(S, road, mast)
    G, E = light_map(road, mast, street, flood, S.yard["ships"])
    p = dense(S.yard["route"], 4.0)
    v = G.at(E, p[:, 0], p[:, 1])
    v = v[np.isfinite(v)]
    print(f"완성차 도로 밝기 중간 {np.median(v):.1f}, 하위 10% {np.percentile(v, 10):.1f} lux")
    r = lambda a: [[round(float(x), 2) for x in q] for q in a]
    with open(os.path.join(ROOT, "Content", "Data", "lights.json"), "w", encoding="utf-8") as f:
        f.write(json.dumps(dict(
            map=dict(x=MAP0[0], y=MAP0[1], w=MAPN[0] * TEXEL, h=MAPN[1] * TEXEL, lux=LUX, z0=Z0, z1=Z0 + ZSTEP * 255.0),
            road=r(road), mast=r(mast), street=r(street), flood=r(flood)), separators=(",", ":")))
    print("조명탑 (x, y, 바닥 높이, 보는 쪽)")
    for m in mast:
        print("  ", *np.round(m, 1))
    print("확인", "통과" if good else "실패")
    return 0 if good else 1


if __name__ == "__main__":
    sys.exit(main())
