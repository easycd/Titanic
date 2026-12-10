"""제네시스 GV90. 원점은 휠베이스 중앙의 지면, +X 가 전방, +Y 가 좌측.

차체 외판은 길이 방향 단면 고리를 이어 만든 뒤 세분화하고, 도어·유리·범퍼를 잘라 별도 부품으로 낸다.
고리의 윗줄은 앞뒤로 밀어 놓아 앞유리와 뒷유리가 평면에서 활처럼 휜다. 비율은 옆모습 사진에서 재고,
전장·전폭·전고·축거·윤거·타이어는 제원값(plant.py)에 맞춘다.
"""
import math

import numpy as np

import mesh as M
import plant as P
import tasks as TK
from asset import Asset, hull_of

XC = P.WHEELBASE / 2          # 축 위치
R_ARCH = 0.44
Y_WELL = 0.63                 # 휠 하우스 안쪽 벽
X_DOOR_F, X_DOOR_R = TK.X_DOOR["front"], TK.X_DOOR["rear"]
X_DASH = TK.X_DASH            # 크래시패드 앞끝
X_CONSOLE = X_DASH - 0.90
X_A = (0.77, 0.10)            # A 필러의 밑과 위 (옆면 기준)
GLASS_F = (-0.16, 0.77)       # 도어 유리 범위. 그 사이는 크롬 필러
GLASS_R = (-1.1825, -0.37)
X_C = -1.285                  # C 필러 크롬의 뒤끝. 뒷도어의 창틀은 여기까지다
GLASS_Q = (-2.155, X_C)
NOSE = (2.20, 2.29, 2.36, 2.45)                    # 앞뒤 끝의 고리. 끝으로 갈수록 폭이 줄어 평면에서 모서리가 둥글다
TAIL = (-2.33, -2.44, -2.52, -2.565, -2.595)
X_REAR_GLASS = (TAIL[3], TAIL[0])
X_FEM = NOSE[0]               # FEM 이 옆으로 감싸는 끝
X_FLOOR = (-1.38, 1.15)       # 낮은 실내 바닥의 앞뒤 끝
Z_REAR_FLOOR = 0.70           # 3열과 적재 공간 바닥 높이
NOSE_REF, TAIL_REF = 2.49, -2.625      # 앞뒤로 가장 나온 곳 (범퍼)
Z_CAMERA = 0.909              # 옆모습 사진을 찍은 높이

ARCH_D = (0.44, 0.40, 0.2775, 0.14)
XS = sorted({*NOSE, *TAIL, 1.02, 0.87, 0.77, 0.55, 0.33, 0.10, -0.03, -0.16, -0.26, -0.37, -0.63, -0.90, X_C,
             -2.155, XC, -XC}
            | {round(s * XC + t * d, 4) for s in (1, -1) for t in (1, -1) for d in ARCH_D}, reverse=True)


def _tab(x, pts):
    xs, ys = zip(*pts)
    return float(np.interp(x, xs, ys))


# 차 중심선의 윗선 (x, z). 옆모습 사진의 윤곽을 원근을 풀어 옮긴 것이다.
TOPC = [(-2.61, 1.037), (-2.60, 1.122), (-2.575, 1.208), (-2.54, 1.293), (-2.50, 1.379), (-2.45, 1.464),
        (-2.395, 1.549), (-2.327, 1.635), (-2.245, 1.698), (-2.162, 1.745), (-2.002, 1.765), (-1.842, 1.778),
        (-1.682, 1.788), (-1.522, 1.794), (-1.362, 1.799), (-1.214, 1.802), (-1.054, 1.804), (-0.894, 1.805),
        (-0.734, 1.804), (-0.574, 1.802), (-0.414, 1.797), (-0.254, 1.788), (-0.094, 1.776), (0.067, 1.754),
        (0.227, 1.706), (0.387, 1.629), (0.547, 1.542), (0.707, 1.446), (0.867, 1.345), (0.985, 1.275),
        (1.19, 1.269), (1.35, 1.26), (1.51, 1.254), (1.69, 1.243), (1.87, 1.228), (2.01, 1.21), (2.16, 1.181),
        (2.19, 1.168), (2.22, 1.147), (2.26, 1.11), (2.30, 1.07), (2.335, 1.04)]
# 앞뒤 끝면의 옆모습 (z, x). 앞은 범퍼 아랫단이 가장 나오고 위로 갈수록 뒤로 눕는다.
NOSE_X = [(0.28, 2.40), (0.33, 2.455), (0.40, 2.48), (0.47, 2.49), (0.60, 2.475), (0.75, 2.44), (0.87, 2.415),
          (0.98, 2.38), (1.04, 2.345), (1.10, 2.29)]
TAIL_X = [(0.35, -2.56), (0.40, -2.60), (0.46, -2.625), (0.60, -2.625), (0.75, -2.615), (1.04, -2.61), (1.122, -2.60),
          (1.208, -2.575), (1.25, -2.555)]
# 고리별 값 (x 기준). 앞뒤 끝의 고리는 폭이 줄어 평면에서 코가 둥글다.
Q_PLAN = [(TAIL[4], 0.86), (TAIL[3], 0.94), (TAIL[2], 0.975), (TAIL[1], 0.995), (TAIL[0], 1.0), (2.0625, 1.0), (NOSE[0], 0.965),
          (NOSE[1], 0.88), (NOSE[2], 0.72), (NOSE[3], 0.40)]
FADE = [(TAIL[4], 1.0), (TAIL[2], 1.0), (TAIL[1], 0.7), (TAIL[0], 0.3), (-2.155, 0.0), (2.0225, 0.0), (2.0625, 0.3), (NOSE[0], 0.8),
        (NOSE[1], 1.0), (NOSE[3], 1.0)]
Z_FLOOR = [(TAIL[4], 0.40), (TAIL[0], 0.37), (NOSE[0], 0.36), (NOSE[3], 0.33)]
Z_SILL = [(TAIL[4], 0.36), (TAIL[1], 0.33), (-2.0625, 0.27), (-1.1825, 0.24), (1.1825, 0.24), (2.0625, 0.27), (NOSE[3], 0.30)]
Z_SILL_TOP = [(TAIL[4], 0.47), (-2.0625, 0.46), (2.0625, 0.46), (NOSE[1], 0.43), (NOSE[3], 0.42)]
Z_WIDE = [(TAIL[4], 0.80), (TAIL[0], 0.84), (-2.0625, 0.88), (2.0625, 0.88), (NOSE[0], 0.82), (NOSE[1], 0.80), (NOSE[3], 0.78)]
Z_SHOULDER = [(TAIL[4], 0.93), (TAIL[2], 0.98), (TAIL[0], 1.03), (-2.0625, 1.05), (1.1825, 1.05), (1.6225, 1.04), (2.0625, 0.985), (NOSE[0], 0.95),
              (NOSE[1], 0.92), (NOSE[2], 0.90), (NOSE[3], 0.89)]
BELT = [(TAIL[4], 1.10), (TAIL[3], 1.17), (TAIL[2], 1.22), (TAIL[1], 1.25), (-2.155, 1.262), (-1.345, 1.255), (-0.26, 1.235),
        (0.10, 1.228), (0.77, 1.22), (0.87, 1.215), (1.1825, 1.195), (1.6225, 1.165), (2.0625, 1.125), (NOSE[0], 1.075),
        (NOSE[1], 1.035), (NOSE[2], 1.01), (NOSE[3], 1.0)]
D_BELT = [(TAIL[4], 0.08), (TAIL[2], 0.08), (TAIL[0], 0.06), (-2.0625, 0.05), (1.1825, 0.05), (1.6225, 0.06), (NOSE[1], 0.07), (NOSE[3], 0.05)]
W_MAX = [(TAIL[4], 0.985), (TAIL[0], 1.0), (-2.0625, 1.012), (-1.345, 1.015), (0.87, 1.015), (1.6225, 1.012), (2.0625, 1.005),
         (NOSE[1], 0.995), (NOSE[3], 0.985)]
W_BELT = [(TAIL[4], 0.93), (TAIL[1], 0.94), (-2.155, 0.955), (-1.345, 0.965), (0.77, 0.965), (0.87, 0.96), (1.1825, 0.95),
          (1.6225, 0.94), (2.0625, 0.93), (NOSE[3], 0.93)]
# 지붕(보닛) 모서리 줄: 폭, 높이, 앞뒤로 민 거리
Y_EDGE = [(TAIL[4], 0.77), (TAIL[3], 0.79), (TAIL[2], 0.80), (TAIL[1], 0.80), (0.10, 0.80), (0.33, 0.845), (0.55, 0.89),
          (0.77, 0.935), (0.87, 0.875), (1.02, 0.83), (1.1825, 0.80), (2.0625, 0.80), (NOSE[0], 0.79), (NOSE[1], 0.70), (NOSE[2], 0.576),
          (NOSE[3], 0.32)]
Z_EDGE = [(TAIL[4], 1.235), (TAIL[3], 1.335), (TAIL[2], 1.435), (TAIL[1], 1.535), (TAIL[0], 1.62), (-2.155, 1.638), (-2.0625, 1.644),
          (-1.90, 1.652), (-1.6225, 1.662), (-1.345, 1.667), (-0.37, 1.667), (-0.16, 1.662), (-0.03, 1.656), (0.10, 1.645),
          (0.33, 1.51), (0.55, 1.375), (0.77, 1.235), (1.1825, 1.228), (1.6225, 1.205), (2.0625, 1.178), (NOSE[0], 1.15),
          (NOSE[1], 1.10), (NOSE[2], 1.05), (NOSE[3], 1.02)]
DX_EDGE = [(TAIL[4], 0.075), (TAIL[3], 0.105), (TAIL[2], 0.125), (TAIL[1], 0.115), (TAIL[0], 0.09), (-2.155, 0.195),
           (-2.0625, 0.16), (-2.0225, 0.15), (-1.90, 0.11), (-1.7625, 0.07), (-1.6225, 0.04), (-1.4825, 0.02), (-1.345, 0.0),
           (1.90, 0.0), (2.0625, -0.0625), (NOSE[0], -0.13), (NOSE[1], -0.12), (NOSE[2], -0.12), (NOSE[3], -0.125)]
DX_TOP = [(TAIL[4], 0.045), (TAIL[3], 0.06), (TAIL[2], 0.075), (TAIL[1], 0.065), (TAIL[0], 0.03), (-2.155, -0.005),
          (-2.0625, 0.04), (-1.6225, 0.02), (-1.345, 0.0), (-0.37, 0.0), (-0.16, 0.02), (-0.03, 0.035), (0.10, 0.05),
          (0.33, 0.105), (0.55, 0.16), (0.77, 0.215), (0.87, 0.15), (1.02, 0.08), (1.1825, 0.02), (1.345, 0.0), (1.90, 0.0),
          (2.0625, -0.04), (NOSE[0], -0.08), (NOSE[1], -0.08), (NOSE[2], -0.09), (NOSE[3], -0.115)]
R_IN = [(TAIL[4], 0.80), (TAIL[3], 0.78), (TAIL[2], 0.76), (TAIL[1], 0.74), (TAIL[0], 0.72), (-2.155, 0.78), (-0.16, 0.78), (0.10, 0.90), (0.77, 0.90), (0.87, 0.80), (1.1825, 0.75),
        (NOSE[3], 0.75)]
P_CROWN = [(TAIL[4], 2.2), (TAIL[0], 2.5), (-2.155, 3.5), (-0.16, 3.5), (0.10, 2.4), (0.77, 2.0), (1.1825, 2.3), (NOSE[3], 2.3)]

NH = 16                       # 단면 반쪽의 점 수
NR = 2 * NH - 2
T_GLASS = (9, 10, 11)         # 창이 되는 면 줄. 벨트라인과 지붕 모서리 곁에 받침 줄을 두어 세분화해도 선이 밀리지 않는다


def _end_x(u, z):
    """앞뒤 끝 고리가 끝면의 옆모습을 따라 눕는 만큼."""
    f = _tab(u, FADE)
    if u > 0:
        return (_tab(z, NOSE_X) - NOSE_REF) * f
    return (_tab(z, TAIL_X) - TAIL_REF) * f


def _half(u):
    """고리 u 의 왼쪽 반 단면. 바닥 중앙에서 지붕 중앙까지 16점."""
    q = _tab(u, Q_PLAN)
    zf, z3, z4, z5 = _tab(u, Z_FLOOR), _tab(u, Z_SILL), _tab(u, Z_SILL_TOP), 0.62
    z6, z7, z9 = _tab(u, Z_WIDE), _tab(u, Z_SHOULDER), _tab(u, BELT)
    z8 = z9 - _tab(u, D_BELT)
    y6, y9 = _tab(u, W_MAX), _tab(u, W_BELT)
    y7 = y6 - 0.006
    y8 = y9 + (y7 - y9) * 0.6
    low = [(0.0, zf), (0.50, zf), (0.80, zf), (y6 - 0.075, z3), (y6 - 0.05, z4), (y6 - 0.025, z5), (y6, z6), (y7, z7),
           (y8, z8), (y9, z9)]
    for xc in (XC, -XC):                                   # 휠 아치
        d = abs(u - xc)
        if d < R_ARCH + 1e-6:
            inside = d < R_ARCH - 1e-6
            za = P.WHEEL_R + math.sqrt(R_ARCH ** 2 - d ** 2) if inside else z3 + 0.02
            low[1] = (Y_WELL, zf)
            low[2] = (Y_WELL, max(za, zf))
            low[3] = (y6 - 0.035, za)
            low[4] = (y6 + (0.003 if inside else -0.05), max(za + 0.025, z4))       # 아치 둘레가 살짝 부푼다
            low[5] = (y6 + (0.002 if inside else -0.025), max(za + 0.08, z5))
            low[6] = (y6, max(za + 0.15, z6))
            low[7] = (y7, max(za + 0.21, z7))
    pts = [np.array((u + _end_x(u, z), y * q, z)) for y, z in low]
    x12, y12, z12 = u + _tab(u, DX_EDGE), _tab(u, Y_EDGE), _tab(u, Z_EDGE)
    edge = np.array((x12, y12, z12))
    gap = edge - pts[9]
    a = min(0.05 / max(float(np.linalg.norm(gap)), 1e-6), 1.0 / 3.0)
    pts += [pts[9] + gap * a, edge - gap * a]
    x15 = u + _tab(u, DX_TOP)
    z15 = _tab(x15, TOPC)
    p = _tab(u, P_CROWN)
    for f in (1.0, _tab(u, R_IN), 0.43, 0.0):
        pts.append(np.array((x15 - (x15 - x12) * f * f, y12 * f, z12 + (z15 - z12) * (1.0 - f ** p))))
    return [tuple(float(c) for c in pt) for pt in pts]


def _seg_type(j):
    return j if j < NR // 2 else NR - 1 - j


def _tag(xm, t, side):
    """고리 사이 면의 부품 태그. t: 0~1 바닥, 2 로커 밑, 3 실, 4~8 옆면, 9~11 창, 12 필러와 지붕 옆, 13~14 윗면."""
    arch = abs(abs(xm) - XC) < R_ARCH
    if xm > XC + R_ARCH:
        if t <= 5:
            return "bumper_f" + (":low" if t <= 2 else "")
        if t <= 8 and xm > X_FEM:
            return "fem"
    if xm < -XC - R_ARCH and t <= 4:
        return "bumper_r" + (":low" if t <= 3 else "")
    if (5 if arch else 4) <= t <= T_GLASS[-1]:
        for key, span, glass in ((f"door_f{side}", X_DOOR_F, GLASS_F), (f"door_r{side}", X_DOOR_R, GLASS_R)):
            if span[1] < xm < span[0]:
                if t not in T_GLASS:
                    return key
                if xm > X_C:
                    return key + (":glass" if glass[0] < xm < glass[1] else ":chrome" if xm < X_A[0] else "")
    if t in T_GLASS and GLASS_Q[0] < xm < GLASS_Q[1]:
        return "glass_qtr"
    if t >= 13:
        if X_A[1] < xm < X_A[0]:
            return "windshield"
        if X_REAR_GLASS[0] < xm < X_REAR_GLASS[1]:
            return "glass_rear"
    if t <= 1 and not X_FLOOR[0] < xm < X_FLOOR[1]:
        return "open"                                      # 구동 모듈이 올라오는 자리는 밑이 뚫려 있다
    if t <= 2:
        return "body:under"
    if t == 3 and not arch:
        return "body:sill"
    return "body"


def body_cage():
    verts, polys, tags = [], [], []
    for u in XS:
        half = _half(u)
        verts += half + [(x, -y, z) for x, y, z in half[1:-1]][::-1]
    for i in range(len(XS) - 1):                           # 고리는 앞에서 뒤로, 고리 안에서는 왼쪽을 올라가 오른쪽으로 내려온다
        xm = (XS[i] + XS[i + 1]) / 2
        for j in range(NR):
            j2 = (j + 1) % NR
            polys.append((i * NR + j, (i + 1) * NR + j, (i + 1) * NR + j2, i * NR + j2))
            tags.append(_tag(xm, _seg_type(j), "l" if j < NH - 1 else "r"))
    # 앞뒤 끝면. 가운데 세로줄을 하나 더 두어 끝면이 평면에서 살짝 휜다.
    for end, base, prof in (("f", 0, NOSE_X), ("r", (len(XS) - 1) * NR, TAIL_X)):
        ring = verts[base:base + NR]
        col = {0: base, 9: base + NH - 1}                  # 벨트라인 위로는 지붕(보닛) 끝점에 모은다
        for k in range(1, 9):
            col[k] = len(verts)
            verts.append((_tab(ring[k][2], prof), 0.0, ring[k][2]))
        low_tag = f"bumper_{end}"
        mid_tag = "fem" if end == "f" else "body:tail"
        n_low, n_dark = (6, 3) if end == "f" else (5, 4)
        faces = []
        for k in range(9):
            tg = low_tag + (":low" if k < n_dark else "") if k < n_low else mid_tag
            faces.append(([base + k, col[k], col[k + 1], base + k + 1], tg))
            faces.append(([base + (NR - k) % NR, base + NR - k - 1, col[k + 1], col[k]], tg))
        for k in range(9, NH - 2):                         # 보닛(뒷유리 밑) 끝은 부채꼴로 닫는다
            tg = "body" if end == "f" else "body:tail"
            faces.append(([base + k, base + NH - 1, base + k + 1], tg))
            faces.append(([base + NR - k, base + NR - k - 1, base + NH - 1], tg))
        for poly, tg in faces:
            poly = tuple(dict.fromkeys(poly))
            polys.append(poly[::-1] if end == "f" else poly)
            tags.append(tg)
    return verts, polys, tags


def _fit(v):
    """제원 전장·전고에 맞춘다. 옆모습 사진은 원근 때문에 카메라에서 먼 차 중심선 쪽이 작게 찍혀 있어,
    휠 면(y = 윤거의 반)은 그대로 두고 중심선으로 갈수록 키운다. 앞뒤 면이 뾰족해지지 않게 가운데는 고르게 민다."""
    v = np.array(v, float)
    w = 1.0 - np.clip(np.abs(v[:, 1]) / (P.TRACK_W / 2), 0.0, 1.0) ** 3
    x0, x1 = v[:, 0].min(), v[:, 0].max()
    k = (P.CAR_NOSE - P.CAR_TAIL) / (x1 - x0)
    xc = (P.CAR_NOSE - k * x1) / (1.0 - k)                 # 앞뒤 끝이 함께 제원에 닿는 중심
    v[:, 0] = xc + (v[:, 0] - xc) * (1.0 + (k - 1.0) * w)
    zc = Z_CAMERA
    kz = (P.CAR_H - zc) / (v[:, 2].max() - zc)
    up = v[:, 2] > zc
    v[up, 2] = zc + (v[up, 2] - zc) * (1.0 + (kz - 1.0) * w[up])
    v[:, 1] *= P.CAR_HALF_W / np.abs(v[:, 1]).max()        # 전폭 (미러 제외)
    return v


def _split(levels=2):
    verts, polys, tags = body_cage()
    for _ in range(levels):
        nv, nq = M.subdivide(verts, polys, 1)
        ntags = []
        for poly, tg in zip(polys, tags):
            ntags += [tg] * len(poly)
        verts, polys, tags = nv, nq, ntags
    return _fit(verts), polys, tags


def _panel(verts, polys, tags, pick, thickness, mat_of, crease=35.0):
    """태그가 pick 을 만족하는 면만 떼어 두께를 준 메시."""
    sel = [(p, t) for p, t in zip(polys, tags) if pick(t)]
    if not sel:
        return M.Mesh()
    v, p, t = M.solidify(verts, [s[0] for s in sel], thickness, [s[1] for s in sel])
    return M.from_polys(v, p, crease=crease, mats=[mat_of(tg) for tg in t])


def _body_mat(tag):
    if "under" in tag:
        return "car_underbody"
    if "sill" in tag and "#in" not in tag:
        return "car_trim"
    return "car_paint"


def _door_mat(tag):
    if "#in" in tag:
        return "car_interior"
    return "car_chrome" if ":chrome" in tag and "#" not in tag else "car_paint"


class Skin:
    """세분화한 외판에 반직선을 쏘아 면 위의 점과 법선을 찾는다. 장식 부품을 면에 붙일 때 쓴다."""

    def __init__(self, verts, polys, tags):
        self.v = np.asarray(verts, float)
        tri = np.array([(p[0], p[k], p[k + 1]) for p in polys for k in range(1, len(p) - 1)])
        self.tags = [t for p, t in zip(polys, tags) for _ in range(len(p) - 2)]
        self.hit_tag = None                                # 마지막으로 맞은 면의 태그
        self.tri = tri
        self.a = self.v[tri[:, 0]]
        self.e1 = self.v[tri[:, 1]] - self.a
        self.e2 = self.v[tri[:, 2]] - self.a
        corners = self.v[tri]
        self.lo, self.hi = corners.min(axis=1), corners.max(axis=1)
        fn = np.cross(self.e1, self.e2)
        vn = np.zeros_like(self.v)
        for k in range(3):
            np.add.at(vn, tri[:, k], fn)
        self.vn = vn / np.maximum(np.linalg.norm(vn, axis=1, keepdims=True), 1e-12)

    def cast(self, o, d):
        """o 에서 d 쪽으로 가다 처음 만나는 (점, 바깥 법선)."""
        o, d = np.asarray(o, float), np.asarray(d, float)
        d = d / np.linalg.norm(d)
        sel = np.ones(len(self.a), bool)
        for k in range(3):                                 # 축에 나란한 반직선은 그 축 범위로 먼저 거른다
            if abs(d[k]) < 1e-9:
                sel &= (self.lo[:, k] <= o[k] + 1e-9) & (self.hi[:, k] >= o[k] - 1e-9)
        idx = np.nonzero(sel)[0]
        a, e1, e2 = self.a[idx], self.e1[idx], self.e2[idx]
        h = np.cross(d, e2)
        det = (e1 * h).sum(axis=1)
        ok = np.abs(det) > 1e-12
        inv = 1.0 / np.where(ok, det, 1.0)
        s = o - a
        u = (s * h).sum(axis=1) * inv
        qv = np.cross(s, e1)
        w = (qv @ d) * inv
        t = (e2 * qv).sum(axis=1) * inv
        hit = ok & (u >= -1e-7) & (w >= -1e-7) & (u + w <= 1.0 + 1e-7) & (t > 1e-6)
        if not hit.any():
            raise ValueError(f"외판을 만나지 못했다: {o} {d}")
        k = int(np.argmin(np.where(hit, t, np.inf)))
        i0, i1, i2 = self.tri[idx[k]]
        self.hit_tag = self.tags[idx[k]]
        n = self.vn[i0] * (1.0 - u[k] - w[k]) + self.vn[i1] * u[k] + self.vn[i2] * w[k]
        return o + d * t[k], n / np.linalg.norm(n)

    def side(self, x, z):
        return self.cast((x, 3.0, z), (0, -1, 0))

    def front(self, y, z):
        return self.cast((6.0, y, z), (-1, 0, 0))

    def rear(self, y, z):
        return self.cast((-6.0, y, z), (1, 0, 0))

    def top(self, x, y):
        return self.cast((x, y, 4.0), (0, 0, -1))

    def around(self, cx, ang, z_of):
        """(cx, 0) 을 중심으로 ang(도) 방향의 차체 둘레 점. z_of(점) 이 높이를 준다."""
        d = np.array([math.cos(math.radians(ang)), math.sin(math.radians(ang)), 0.0])
        z = z_of(np.array([cx, 0.0, 0.0]) + d)
        for _ in range(3):
            hit = self.cast(np.array([cx, 0.0, z]) + d * 6.0, -d)
            z = z_of(hit[0])
        return self.cast(np.array([cx, 0.0, z]) + d * 6.0, -d)

    def loop(self, idx):
        return [(self.v[i], self.vn[i]) for i in idx]


def _ribbon(path, width, thick, mat, sink=0.004, closed=False):
    """면을 따라가는 띠. path 는 (점, 법선) 목록이고 띠는 법선 쪽으로 thick 만큼 솟는다. width 는 점마다 줄 수 있다."""
    pts = np.array([p for p, _ in path], float)
    nrm = np.array([n for _, n in path], float)
    n = len(pts)
    ws = np.full(n, width, float) if np.isscalar(width) else np.asarray(width, float)
    v = []
    for i in range(n):
        d = pts[(i + 1) % n] - pts[i - 1] if closed else pts[min(i + 1, n - 1)] - pts[max(i - 1, 0)]
        d = d / np.linalg.norm(d)
        up = nrm[i] - d * (nrm[i] @ d)
        up = up / np.linalg.norm(up)
        side = np.cross(up, d)
        for px, pz in ((-ws[i] / 2, thick), (ws[i] / 2, thick), (ws[i] / 2, -sink), (-ws[i] / 2, -sink)):
            v.append(pts[i] + side * px + up * pz)
    p = []
    for i in range(n if closed else n - 1):
        i2 = (i + 1) % n
        for j in range(4):
            j2 = (j + 1) % 4
            p.append((i * 4 + j, i2 * 4 + j, i2 * 4 + j2, i * 4 + j2))
    if not closed:
        p.append((3, 2, 1, 0))
        p.append(tuple(range((n - 1) * 4, n * 4)))
    return M.from_polys(v, p, mat, crease=40.0)


def _cut(poly, axis, bound, keep_above):
    """다각형을 축에 나란한 반평면으로 자른다."""
    out = []
    for i in range(len(poly)):
        a, b = poly[i], poly[(i + 1) % len(poly)]
        ia = (a[axis] >= bound) == keep_above
        ib = (b[axis] >= bound) == keep_above
        if ia:
            out.append(a)
        if ia != ib:
            t = (bound - a[axis]) / (b[axis] - a[axis])
            out.append((a[0] + (b[0] - a[0]) * t, a[1] + (b[1] - a[1]) * t))
    return out


def _decal(proj, poly, mat, out=0.002, cell=0.05):
    """평면 다각형을 차체 면에 눌러 붙인 얇은 판. proj(a, b) 는 면 위의 (점, 법선)을 준다."""
    a0, a1 = min(p[0] for p in poly), max(p[0] for p in poly)
    b0, b1 = min(p[1] for p in poly), max(p[1] for p in poly)
    na, nb = max(1, math.ceil((a1 - a0) / cell)), max(1, math.ceil((b1 - b0) / cell))
    verts, polys, index = [], [], {}

    def vert(p):
        key = (round(p[0], 5), round(p[1], 5))
        if key not in index:
            pt, n = proj(p[0], p[1])
            index[key] = (len(verts), n)
            verts.append(pt + n * out)
        return index[key]

    for i in range(na):
        for j in range(nb):
            piece = list(poly)
            for axis, bound, above in ((0, a0 + (a1 - a0) * i / na, True), (0, a0 + (a1 - a0) * (i + 1) / na, False),
                                       (1, b0 + (b1 - b0) * j / nb, True), (1, b0 + (b1 - b0) * (j + 1) / nb, False)):
                piece = _cut(piece, axis, bound, above) if len(piece) >= 3 else []
            if len(piece) < 3:
                continue
            got = [vert(p) for p in piece]
            ids = list(dict.fromkeys(g[0] for g in got))
            if len(ids) < 3:
                continue
            pts = np.array([verts[k] for k in ids])
            fn = np.cross(pts[1] - pts[0], pts[2] - pts[0])
            polys.append(tuple(ids if fn @ got[0][1] >= 0 else ids[::-1]))
    return M.from_polys(verts, polys, mat, crease=60.0)


def _outline(polys, tags, pick):
    """pick 을 만족하는 면 묶음의 테두리. 정점 번호를 이은 닫힌 줄들을 돌려준다."""
    edges = set()
    for p, t in zip(polys, tags):
        if pick(t):
            for k in range(len(p)):
                edges.add((p[k], p[(k + 1) % len(p)]))
    nxt = {a: b for a, b in edges if (b, a) not in edges}
    loops = []
    while nxt:
        start, b = next(iter(nxt.items()))
        loop = [start]
        del nxt[start]
        while b != start and b in nxt:
            loop.append(b)
            b = nxt.pop(b)
        loops.append(loop)
    return loops


def _both(m):
    """왼쪽 것에 오른쪽 거울상을 더한다."""
    return m.copy().add(m.mirrored("y"))


def _taper(n, w, lead=0, tail=0):
    """끝이 뾰족해지는 띠의 폭."""
    ws = np.full(n, w, float)
    for k in range(lead):
        ws[k] = w * (0.25 + 0.75 * k / lead)
    for k in range(tail):
        ws[n - 1 - k] = w * (0.25 + 0.75 * k / tail)
    return ws


# 두 줄 램프. 앞은 윗줄이 곧게 가로지르고 아랫줄만 가운데에서 V 로 내려간다.
LAMP_W = 0.017
Z_LAMP = (0.985, 0.905)
V_DIP, V_HALF = 0.095, 0.60
Z_FENDER = (1.013, 0.946)     # 앞 펜더의 두 줄과 그 앞끝 x
X_FENDER = ((1.41, 0.895), (1.25, 0.895))
Z_TAIL = (1.058, 0.983)
Y_GATE = 0.70                 # 테일게이트 옆 틈
GRILLE = [(-0.56, 0.40), (0.56, 0.40), (0.80, 0.615), (0.66, 0.735), (-0.66, 0.735), (-0.80, 0.615)]


def _lamp_z(k):
    def z_of(p):
        z = Z_LAMP[k] + 0.012 * float(np.clip((2.25 - p[0]) / 0.4, 0.0, 1.0))      # 옆으로 돌아가며 조금 올라간다
        if k == 1:
            z -= V_DIP * max(0.0, 1.0 - abs(p[1]) / V_HALF)
        return z
    return z_of


def _lamp(path, mat, w=LAMP_W, lead=0, tail=0):
    """검은 바탕 위의 빛나는 줄."""
    m = _ribbon(path, _taper(len(path), w + 0.014, lead, tail), 0.002, "car_gloss_black")
    m.add(_ribbon(path, _taper(len(path), w, lead, tail), 0.006, mat))
    return m


def _front_lines(sk, on_fem):
    """앞을 돌아가는 두 줄 램프. FEM 에 얹히는 구간과 펜더(x 1.83 까지)에 얹히는 구간을 따로 낸다."""
    m = M.Mesh()
    for k in (0, 1):
        run = []
        for a in list(np.linspace(-76.0, 76.0, 305)) + [None]:
            hit = sk.around(1.50, a, _lamp_z(k)) if a is not None else None
            if hit is not None and (sk.hit_tag == "fem") == on_fem and hit[0][0] > 1.83:
                run.append(hit)
                continue
            if len(run) >= 2:
                m.add(_lamp(run[::4] + ([run[-1]] if (len(run) - 1) % 4 else []), "lamp_white"))
            run = []
    return m


def _diamonds(sk, poly, cell=0.052, slope=0.62):
    """그릴의 마름모 격자."""
    m = M.Mesh()
    ys = [q[0] for q in poly]
    zs = [q[1] for q in poly]
    zc = (min(zs) + max(zs)) / 2
    k = int(((max(ys) - min(ys)) * slope + (max(zs) - min(zs))) / cell) + 2
    for sgn in (1, -1):
        for i in range(-k, k + 1):
            line = [(min(ys) - 0.1, zc + sgn * slope * (min(ys) - 0.1) + i * cell),
                    (max(ys) + 0.1, zc + sgn * slope * (max(ys) + 0.1) + i * cell),
                    (max(ys) + 0.1, zc + sgn * slope * (max(ys) + 0.1) + i * cell + 1e-4)]
            seg = line
            for a, b in zip(poly, poly[1:] + poly[:1]):   # 볼록 다각형의 변마다 안쪽만 남긴다
                nx, ny = -(b[1] - a[1]), b[0] - a[0]
                kept = []
                for j in range(len(seg)):
                    p0, p1 = seg[j], seg[(j + 1) % len(seg)]
                    s0 = nx * (p0[0] - a[0]) + ny * (p0[1] - a[1])
                    s1 = nx * (p1[0] - a[0]) + ny * (p1[1] - a[1])
                    if s0 >= 0:
                        kept.append(p0)
                    if (s0 >= 0) != (s1 >= 0):
                        t = s0 / (s0 - s1)
                        kept.append((p0[0] + (p1[0] - p0[0]) * t, p0[1] + (p1[1] - p0[1]) * t))
                seg = kept
                if len(seg) < 2:
                    break
            if len(seg) < 2:
                continue
            p0, p1 = min(seg), max(seg)
            n = max(2, int(math.hypot(p1[0] - p0[0], p1[1] - p0[1]) / 0.06) + 1)
            if math.hypot(p1[0] - p0[0], p1[1] - p0[1]) < 0.02:
                continue
            path = [sk.front(p0[0] + (p1[0] - p0[0]) * s, p0[1] + (p1[1] - p0[1]) * s) for s in np.linspace(0, 1, n)]
            m.add(_ribbon(path, 0.006, 0.009, "car_chrome", sink=0.0))
    return m


def fem_trim(sk):
    """FEM 앞면의 두 줄 램프."""
    return _front_lines(sk, True)


def bumper_trim(sk, front):
    """범퍼. 앞은 두 단 그릴과 번호판, 아래 크롬 립. 뒤는 크롬 띠와 립, 반사판."""
    m = M.Mesh()
    if front:
        m.add(_decal(sk.front, GRILLE, "car_gloss_black", out=0.003, cell=0.03))
        m.add(_diamonds(sk, GRILLE))
        for pa, pb in zip(GRILLE, GRILLE[1:] + GRILLE[:1]):                             # 크롬 테두리
            side = [sk.front(pa[0] + (pb[0] - pa[0]) * s, pa[1] + (pb[1] - pa[1]) * s) for s in np.linspace(0, 1, 9)]
            m.add(_ribbon(side, 0.014, 0.009, "car_chrome"))
        bar = [sk.front(y, 0.615) for y in np.linspace(-0.78, 0.78, 25)]                 # 두 단을 가르는 차체 색 띠
        m.add(_ribbon(bar, _taper(len(bar), 0.040, 4, 4), 0.014, "car_paint"))
        p, _ = sk.front(0.0, 0.505)
        m.add(M.box(0.010, 0.54, 0.125, "car_gloss_black", 0.003, at=(p[0] + 0.002, 0, 0.505)))       # 번호판
        m.add(M.box(0.006, 0.52, 0.110, "plastic_white", at=(p[0] + 0.008, 0, 0.505)))
        lip = [sk.around(1.50, a, lambda q: 0.365) for a in np.linspace(-66.0, 66.0, 45)]
        m.add(_ribbon(lip, 0.050, 0.008, "car_chrome"))
    else:
        band = [sk.around(-1.70, a, lambda q: 0.505) for a in np.linspace(180.0 - 66.0, 180.0 + 66.0, 45)]
        m.add(_ribbon(band, 0.11, 0.016, "car_chrome"))
        m.add(_ribbon([sk.around(-1.70, a, lambda q: 0.405) for a in np.linspace(180.0 - 56.0, 180.0 + 56.0, 39)], 0.030, 0.010,
                      "car_chrome"))
        for sy in (1, -1):                                 # 반사판
            m.add(_ribbon([sk.rear(sy * y, 0.575) for y in np.linspace(0.50, 0.72, 5)], 0.011, 0.004, "lamp_red"))
    return m


def body_trim(sk, polys, tags):
    """차체 장식: 펜더와 뒷면의 두 줄 램프, 쿼터 유리 크롬, 로커 크롬, 엠블럼, 레터링, 번호판."""
    m = M.Mesh()
    m.add(_front_lines(sk, False))                         # 앞 모서리 램프의 펜더 쪽
    for k, z in enumerate(Z_TAIL):                         # 테일램프: 테일게이트 가운데와 좌우 모서리
        path = [sk.around(-1.70, a, lambda q: z) for a in np.linspace(180.0 - 64.0, 180.0 + 64.0, 81)]
        for lo, hi in ((-9.0, -Y_GATE - 0.02), (-Y_GATE + 0.02, Y_GATE - 0.02), (Y_GATE + 0.02, 9.0)):
            run = [h for h in path if lo <= h[0][1] <= hi and h[0][0] < -2.20]
            m.add(_lamp(run, "lamp_red"))
    for sy in (1, -1):                                     # 테일게이트 틈
        m.add(_ribbon([sk.rear(sy * Y_GATE, z) for z in np.linspace(0.63, 1.24, 9)], 0.007, 0.001, "car_trim"))
    zc = Z_TAIL[0] + 0.062
    for k in range(7):                                     # GENESIS 레터링
        p, n = sk.rear((k - 3) * 0.062, zc)
        m.add(M.box(0.005, 0.034, 0.020, "car_chrome", at=(p[0] - 0.003, p[1], zc)))
    p, _ = sk.rear(0.0, 0.70)
    m.add(M.box(0.010, 0.54, 0.125, "car_gloss_black", 0.003, at=(p[0] - 0.004, 0, 0.70)))           # 번호판
    m.add(M.box(0.006, 0.52, 0.110, "plastic_white", at=(p[0] - 0.010, 0, 0.70)))
    left = M.Mesh()
    for z, (xa, xb) in zip(Z_FENDER, X_FENDER):            # 앞 펜더의 두 줄
        path = [sk.side(x, z) for x in np.linspace(xa, xb, 9)]
        left.add(_lamp(path, "lamp_white", lead=3))
    for loop in _outline(polys, tags, lambda t: t == "glass_qtr"):
        if sk.v[loop[0]][1] > 0:
            left.add(_ribbon(sk.loop(loop), 0.020, 0.006, "car_chrome", closed=True))
    left.add(_ribbon([sk.side(x, 0.435) for x in np.linspace(XC - R_ARCH - 0.045, -XC + R_ARCH + 0.045, 25)], 0.045, 0.010,
                     "car_chrome"))                        # 로커 크롬
    m.add(_both(left))
    for poly, mat in (([(-0.115, 2.235), (-0.06, 2.205), (-0.02, 2.200), (-0.02, 2.218)], "car_chrome"),      # 윙 엠블럼 (y, x)
                      ([(0.115, 2.235), (0.02, 2.218), (0.02, 2.200), (0.06, 2.205)], "car_chrome"),
                      ([(-0.02, 2.225), (0.0, 2.192), (0.02, 2.225), (0.0, 2.232)], "car_gloss_black")):
        m.add(_decal(lambda y, x: sk.top(x, y), poly, mat, out=0.004, cell=0.2))
    return m


def door_trim(sk, polys, tags, end, side_sign, x0, x1):
    """도어 장식: 유리창 크롬 테두리, 틈새 선, 손잡이, 미러, 안쪽 팔걸이. 왼쪽 것을 만들어 오른쪽은 뒤집는다."""
    left = M.Mesh()
    key = f"door_{end}l"
    for loop in _outline(polys, tags, lambda t: t == key + ":glass"):
        left.add(_ribbon(sk.loop(loop), 0.020, 0.006, "car_chrome", closed=True))
    for loop in _outline(polys, tags, lambda t: t.split(":")[0] == key):
        left.add(_ribbon(sk.loop(loop), 0.007, 0.001, "car_trim", sink=0.001, closed=True))
    xa, xb = max(x0, x1), min(x0, x1)
    xh = xb + 0.17 if end == "f" else xa - 0.17           # 손잡이는 B 필러 쪽에 마주 본다
    h = [sk.side(x, Z_FENDER[0] + 0.03) for x in np.linspace(xh - 0.12, xh + 0.12, 5)]
    left.add(_ribbon(h, 0.026, 0.012, "car_chrome"))
    if end == "f":                                         # 사이드 미러
        xm = X_A[0] - 0.17
        p, _ = sk.side(xm, _tab(xm, BELT) + 0.03)
        left.add(M.box(0.07, 0.10, 0.035, "car_gloss_black", 0.01, at=(xm, p[1] + 0.035, p[2] + 0.01)))
        cap = M.soft_box(0.12, 0.20, 0.12, 0.045, "car_paint", levels=2)
        left.add(cap.move(xm - 0.005, p[1] + 0.155, p[2] + 0.055))
        left.add(M.box(0.004, 0.15, 0.08, "chrome", at=(xm - 0.064, p[1] + 0.155, p[2] + 0.055)))
    # 실내 쪽
    xc = (xa + xb) / 2
    yi = sk.side(xc, 0.80)[0][1] - 0.10
    arm = M.soft_box((xa - xb) * 0.62, 0.07, 0.07, 0.02, "leather", levels=1)
    left.add(arm.move(xc - 0.02, yi - 0.03, 0.80))
    left.add(M.cyl(0.085, 0.012, "plastic_black", seg=20, axis="y", at=(xc + 0.22, yi - 0.004, 0.55)))
    left.add(M.cyl(0.07, 0.014, "aluminum", seg=20, axis="y", at=(xc + 0.22, yi - 0.006, 0.55)))
    left.add(M.box(0.16, 0.012, 0.03, "car_chrome", 0.004, at=(xc + 0.10, yi - 0.006, 0.93)))
    return left if side_sign > 0 else left.mirrored("y")


def wheel():
    """285/45 R22. 밝은 원판 가장자리에 초승달 구멍 다섯 개가 난 별 모양. 원점은 휠 중심, 차축은 Y(+Y 가 바깥)."""
    r, w, rr = P.WHEEL_R, 0.285, P.RIM_R + 0.016           # rr 은 림 플랜지 바깥
    a = Asset("gv90_wheel")
    p = a.part()
    hw = w / 2
    prof = [(rr, -hw + 0.030), (rr + 0.012, -hw + 0.008), (r - 0.036, -hw), (r - 0.014, -hw + 0.012), (r - 0.003, -hw + 0.040)]
    for k in range(4):                                     # 트레드 홈
        zc = -0.078 + 0.052 * k
        prof += [(r, zc - 0.018), (r, zc - 0.006), (r - 0.007, zc - 0.004), (r - 0.007, zc + 0.004), (r, zc + 0.006)]
    prof += [(r, 0.096), (r - 0.003, hw - 0.040), (r - 0.014, hw - 0.012), (r - 0.036, hw), (rr + 0.012, hw - 0.008),
             (rr, hw - 0.030)]
    tire = M.lathe(prof, seg=48, mat="tire", crease=35, cap=False)
    barrel = M.lathe([(rr, -hw + 0.03), (rr - 0.013, -hw + 0.05), (rr - 0.021, 0.0), (rr - 0.015, hw - 0.06), (rr, hw - 0.03)],
                     seg=40, mat="steel_dark", crease=60, cap=False)
    zf = hw - 0.030
    # 휠 면: 거의 평평한 원판. 가운데가 조금 솟고 림에서 한 번 꺾인다
    face = M.lathe([(0.0, zf + 0.014), (0.06, zf + 0.014), (0.10, zf + 0.008), (rr - 0.03, zf), (rr - 0.008, zf + 0.004),
                    (rr + 0.003, zf + 0.002), (rr + 0.004, zf - 0.012), (rr, hw - 0.030)],
                   seg=60, mat="aluminum", crease=40, cap=False)
    r1, depth, span = rr - 0.012, 0.080, math.radians(56.0)
    for k in range(5):                                     # 초승달 구멍 (어두운 판으로 표현). 한쪽이 뭉툭하고 한쪽이 뾰족하다
        base = math.radians(72.0 * k + 8.0)
        inner, outer = [], []
        for s in np.linspace(0.0, 1.0, 13):
            bump = (s ** 0.55) * (1.0 - s) ** 1.25 / 0.385
            ang = base + span * s
            inner.append(((r1 - depth * bump) * math.cos(ang), (r1 - depth * bump) * math.sin(ang)))
            outer.append((r1 * math.cos(ang), r1 * math.sin(ang)))
        for q in range(12):
            quad = [outer[q], outer[q + 1], inner[q + 1], inner[q]]
            quad = list(dict.fromkeys(quad))
            if len(quad) >= 3:
                face.add(M.extrude(quad, 0.003, "car_gloss_black", crease=30.0).move(0, 0, zf + 0.002))
    face.add(M.lathe([(0.0, zf + 0.024), (0.030, zf + 0.023), (0.042, zf + 0.018), (0.046, zf + 0.012)], seg=28, mat="car_chrome",
                     crease=50, cap=False))                # 센터 캡
    face.add(M.cyl(0.024, 0.004, "car_gloss_black", seg=20, at=(0, 0, zf + 0.025)))
    disc = M.cyl(0.215, 0.028, "brake_disc", seg=32, at=(0, 0, 0.02))
    disc.add(M.cyl(0.09, 0.05, "steel_dark", seg=20, at=(0, 0, 0.035)))
    for m in (tire, barrel, face, disc):
        m.turn(roll=-90.0)                                 # 축을 Z 에서 Y 로
        p.add(m, hull=False)
    ring = [(r * math.cos(t), sy, r * math.sin(t)) for t in np.linspace(0, 2 * math.pi, 14, endpoint=False)
            for sy in (-w / 2, w / 2)]
    p.hull(ring)
    return a


def chassis():
    """배터리, 앞뒤 구동 모듈, 서스펜션을 한 번에 올리는 풀 섀시 모듈."""
    a = Asset("gv90_chassis")
    p = a.part()
    p.hull(M.box(2.30, 1.56, 0.15, at=(0, 0, 0.28)).v)
    p.add(M.box(2.30, 1.56, 0.11, "battery_case", 0.015, at=(0, 0, 0.262)), hull=False)             # 배터리 팩
    p.add(M.soft_box(2.22, 1.48, 0.04, 0.015, "steel_dark", at=(0, 0, 0.335), levels=1), hull=False)  # 상부 커버
    for k in range(9):                                     # 커버 비드와 하판 리브
        x = -0.96 + 0.24 * k
        p.add(M.box(0.05, 1.36, 0.008, "battery_case", 0.003, at=(x, 0, 0.358)), hull=False)
        p.add(M.box(0.04, 1.50, 0.010, "steel_dark", at=(x, 0, 0.203)), hull=False)
    for sy in (1, -1):                                     # 사이드 실 압출재와 체결 볼트
        p.add(M.box(2.26, 0.05, 0.07, "car_underbody", 0.01, at=(0, sy * 0.765, 0.25)), hull=False)
        for k in range(8):
            p.add(M.cyl(0.011, 0.008, "steel", seg=6, at=(-0.98 + 0.28 * k, sy * 0.765, 0.289)), hull=False)
    p.add(M.box(0.18, 0.26, 0.06, "hv_orange", 0.012, at=(1.10, 0.30, 0.345)), hull=False)           # 고전압 정션
    for sy in (0.26, 0.34):
        cable = [(1.14, sy, 0.36), (1.25, sy, 0.40), (1.40, sy * 0.6, 0.52), (XC - 0.1, sy * 0.4, 0.62)]
        p.add(M.pipe(cable, 0.014, "hv_orange", seg=8), hull=False)
        cable_r = [(-1.14, sy, 0.345), (-1.24, sy, 0.38), (-1.40, sy * 0.6, 0.52), (-XC + 0.1, sy * 0.4, 0.62)]
        p.add(M.pipe(cable_r, 0.014, "hv_orange", seg=8), hull=False)
    for xc, sign in ((XC, 1), (-XC, -1)):
        p.hull(M.box(0.95, 1.10, 0.09, at=(xc, 0, 0.27)).v)
        for sx in (-0.40, 0.40):                           # 서브프레임: 가로 빔 둘과 세로 빔 둘
            p.add(M.box(0.10, 1.10, 0.08, "steel_dark", 0.02, at=(xc + sx, 0, 0.27)), hull=False)
        for sy in (-0.42, 0.42):
            p.add(M.box(0.90, 0.09, 0.07, "steel_dark", 0.02, at=(xc, sy, 0.275)), hull=False)
        motor = M.cyl(0.19, 0.44, "aluminum", seg=28, axis="y", at=(xc, 0, 0.44), bevel=0.025)
        p.add(motor)
        for k in range(7):                                 # 모터 냉각 핀
            p.add(M.tube(0.198, 0.185, 0.012, "aluminum", seg=28, axis="y", at=(xc, -0.15 + 0.05 * k, 0.44)), hull=False)
        p.add(M.cyl(0.15, 0.10, "steel_dark", seg=24, axis="y", at=(xc - sign * 0.10, 0.27, 0.40), bevel=0.02), hull=False)  # 감속기
        p.hull(M.box(0.36, 0.40, 0.07, at=(xc + sign * 0.02, 0, 0.645)).v)
        p.add(M.soft_box(0.36, 0.40, 0.07, 0.015, "aluminum", at=(xc + sign * 0.02, 0, 0.645), levels=1), hull=False)  # 인버터
        for k in range(5):
            p.add(M.box(0.30, 0.012, 0.012, "steel", at=(xc + sign * 0.02, -0.12 + 0.06 * k, 0.686)), hull=False)
        p.add(M.cyl(0.022, 1.40, "steel", seg=10, axis="y", at=(xc, 0, P.WHEEL_R)), hull=False)      # 구동축
        for sy in (1, -1):
            p.add(M.cone(0.05, 0.028, 0.10, "rubber", seg=14, axis="y", at=(xc, sy * 0.30, P.WHEEL_R)).scale(1, sy, 1)
                  if False else M.cyl(0.045, 0.09, "rubber", seg=14, axis="y", at=(xc, sy * 0.30, P.WHEEL_R)), hull=False)  # 등속 조인트 부트
            p.add(M.cyl(0.205, 0.028, "brake_disc", seg=32, axis="y", at=(xc, sy * 0.70, P.WHEEL_R)), hull=False)
            p.add(M.cyl(0.085, 0.10, "steel_dark", seg=16, axis="y", at=(xc, sy * 0.745, P.WHEEL_R)), hull=False)
            p.add(M.soft_box(0.11, 0.085, 0.20, 0.02, "safety_red", at=(xc + 0.17, sy * 0.70, P.WHEEL_R + 0.05), levels=1),
                  hull=False)                                                                       # 캘리퍼
            p.add(M.box(0.09, 0.07, 0.16, "steel_dark", 0.02, at=(xc, sy * 0.66, P.WHEEL_R)), hull=False)       # 너클
            for dx in (-0.14, 0.14):                       # 로어 암, 어퍼 암
                p.add(M.pipe([(xc + dx, sy * 0.40, 0.29), (xc + dx * 0.3, sy * 0.66, 0.32)], 0.022, "steel_dark", seg=8), hull=False)
                p.add(M.pipe([(xc + dx, sy * 0.46, 0.60), (xc + dx * 0.3, sy * 0.66, 0.56)], 0.016, "steel_dark", seg=8), hull=False)
            xs_ = xc - sign * 0.02                         # 에어 스프링과 댐퍼
            p.add(M.cyl(0.032, 0.36, "steel", seg=12, at=(xs_, sy * 0.665, 0.56)), hull=False)
            p.add(M.lathe([(0.06, 0.60), (0.078, 0.63), (0.078, 0.74), (0.066, 0.78), (0.05, 0.80)], seg=18, mat="rubber",
                          crease=60).move(xs_, sy * 0.665, 0), hull=False)
            p.add(M.cyl(0.07, 0.02, "steel_dark", seg=16, at=(xs_, sy * 0.665, 0.81)), hull=False)
            p.hull_box(0.42, 0.20, 0.66, at=(xc, sy * 0.72, 0.52))
        if sign > 0:                                       # 조향 랙
            p.add(M.cyl(0.028, 1.20, "steel", seg=10, axis="y", at=(xc + 0.30, 0, 0.36)), hull=False)
            p.add(M.cyl(0.05, 0.22, "aluminum", seg=14, axis="y", at=(xc + 0.30, 0.20, 0.36)), hull=False)
    return a


def seat(kind):
    """시트. 원점은 바닥 중심, +X 가 앞. 3열은 바닥이 높아 등받이가 낮다."""
    width = {"front": 0.56, "second": 0.58, "third": 1.24}[kind]
    hb = 0.46 if kind == "third" else 0.66
    a = Asset(f"gv90_seat_{kind}")
    p = a.part()
    lean = -14.0
    bx = -0.27 + (0.66 - hb) * 0.12
    # 충돌체는 단순한 상자 셋 (베이스, 쿠션, 등받이)과 헤드레스트
    p.hull(M.box(0.50, width * 0.86, 0.10, at=(0, 0, 0.07)).v)
    p.hull(M.box(0.54, width, 0.15, at=(0.02, 0, 0.21)).v)
    p.hull(M.box(0.14, width, hb).turn(pitch=lean).move(bx, 0, 0.23 + hb / 2).v)
    n_seat = 3 if kind == "third" else 1
    for sy in (1, -1):                                     # 레일
        p.add(M.box(0.48, 0.035, 0.03, "steel_dark", 0.006, at=(0, sy * width * 0.36, 0.035)), hull=False)
    p.add(M.soft_box(0.48, width * 0.84, 0.07, 0.02, "plastic_black", at=(0, 0, 0.09), levels=1), hull=False)
    sw = width / n_seat
    for k in range(n_seat):
        yc = (k - (n_seat - 1) / 2) * sw
        cush = M.soft_box(0.50, sw - 0.13, 0.11, 0.035, "leather", levels=2)
        p.add(cush.turn(pitch=-4.0).move(0.03, yc, 0.225), hull=False)
        for q in range(3):                                 # 퀼팅 선
            p.add(M.box(0.36, 0.006, 0.004, "car_interior", at=(0.03, yc + (q - 1) * (sw - 0.13) / 3.2, 0.283)).turn(pitch=0), hull=False)
        for sy in (1, -1):                                 # 쿠션 볼스터
            bol = M.soft_box(0.50, 0.075, 0.13, 0.03, "leather", levels=1)
            p.add(bol.turn(pitch=-4.0).move(0.03, yc + sy * (sw / 2 - 0.045), 0.235), hull=False)
        back = M.soft_box(0.115, sw - 0.12, hb, 0.04, "leather", levels=2)
        back.v[:, 1] *= 1.0 - 0.16 * np.clip((back.v[:, 2] - hb * 0.15) / (hb * 0.35), 0, 1)      # 어깨 쪽이 좁다
        p.add(back.turn(pitch=lean).move(bx + 0.005, yc, 0.24 + hb / 2), hull=False)
        for sy in (1, -1):                                 # 등받이 볼스터
            bol = M.soft_box(0.15, 0.07, hb * 0.78, 0.03, "leather", levels=1)
            p.add(bol.turn(pitch=lean).move(bx + 0.03, yc + sy * (sw / 2 - 0.05), 0.20 + hb / 2), hull=False)
        hx, hz = -0.37 + (0.66 - hb) * 0.2, 0.33 + hb
        head = M.soft_box(0.10, 0.25, 0.17, 0.04, "leather", levels=2).turn(pitch=-10.0).move(hx, yc, hz)
        p.add(head, hull=hull_of(M.box(0.11, 0.24, 0.18).turn(pitch=-10.0).move(hx, yc, hz).v))
        for sy in (1, -1):
            p.add(M.cyl(0.006, 0.12, "chrome", seg=6, at=(hx + 0.012, yc + sy * 0.06, hz - 0.11)), hull=False)
    if kind != "third":
        for sy in (1, -1):
            arm = M.soft_box(0.34, 0.06, 0.06, 0.02, "leather", levels=1)
            p.add(arm.move(-0.06, sy * (width / 2 + 0.01), 0.42), hull=False)
            p.add(M.box(0.05, 0.03, 0.14, "plastic_black", 0.008, at=(-0.20, sy * (width / 2 + 0.01), 0.34)), hull=False)
    return a


def crashpad():
    """크래시패드. 원점은 차량 원점."""
    a = Asset("gv90_crashpad")
    p = a.part()
    secs = []
    ys = (-0.86, -0.70, -0.5, -0.25, 0.0, 0.25, 0.5, 0.70, 0.86)
    for y in ys:
        nose = X_DASH - 0.12 * (abs(y) / 0.86) ** 2
        secs.append([(nose, y, 0.86), (nose, y, 1.10), (nose - 0.10, y, 1.145), (nose - 0.22, y, 1.15),
                     (nose - 0.33, y, 1.12), (nose - 0.36, y, 1.07), (nose - 0.35, y, 0.98), (nose - 0.34, y, 0.90),
                     (nose - 0.18, y, 0.80)])
    hull_secs = [[s[0], s[1], s[3], s[5], s[7], s[8]] for s in secs[::2]]
    p.add(M.loft(secs, "car_interior", crease=40), hull=False)
    p.hull(np.array([q for s in hull_secs for q in s]))
    p.add(M.soft_box(0.02, 1.60, 0.05, 0.008, "leather", at=(X_DASH - 0.355, 0, 1.03), levels=1), hull=False)         # 가죽 띠
    p.add(M.box(0.012, 1.50, 0.022, "aluminum", at=(X_DASH - 0.358, 0, 0.985)), hull=False)                        # 송풍구 띠
    scr = M.soft_box(0.018, 0.74, 0.145, 0.006, "car_gloss_black", levels=1)
    scr.add(M.box(0.004, 0.70, 0.115, "screen", at=(-0.011, 0, 0)))
    p.add(scr.turn(pitch=-8).move(X_DASH - 0.34, 0.14, 1.17), hull=False)
    p.add(M.box(0.30, 0.08, 0.05, "steel_dark", at=(X_DASH - 0.18, 0.40, 0.86)), hull=False)      # 스티어링 컬럼 자리
    p.add(M.box(0.012, 0.42, 0.16, "car_interior", 0.004, at=(X_DASH - 0.345, -0.45, 0.90)), hull=False)             # 글러브 박스
    p.add(M.box(0.014, 0.10, 0.012, "car_chrome", at=(X_DASH - 0.35, -0.45, 0.955)), hull=False)
    return a


def steering():
    a = Asset("gv90_steering")
    p = a.part()
    ring = [(0.185 * math.cos(t), 0.185 * math.sin(t), 0.0) for t in np.linspace(0, 2 * math.pi, 32, endpoint=False)]
    wheel_m = M.pipe(ring, 0.017, "leather", seg=10, closed=True)
    hull_src = wheel_m.copy()
    hull_src.add(M.cyl(0.06, 0.05, "plastic_black", seg=14, at=(0, 0, -0.02)))
    hull_src.add(M.cyl(0.03, 0.22, "steel_dark", seg=10, at=(0, 0, -0.14)))
    hub = M.soft_box(0.13, 0.15, 0.045, 0.02, "plastic_black", at=(0, 0, -0.018), levels=1)
    wheel_m.add(hub)
    wheel_m.add(M.cyl(0.022, 0.004, "car_chrome", seg=14, at=(0, 0, 0.007)))
    for ang in (0, 180):                                   # 좌우 스포크와 버튼
        wheel_m.add(M.box(0.12, 0.036, 0.016, "plastic_black", 0.004, at=(0.115, 0, -0.012)).turn(yaw=ang + 90))
        wheel_m.add(M.box(0.05, 0.028, 0.004, "aluminum", at=(0.11, 0, -0.002)).turn(yaw=ang + 90))
    wheel_m.add(M.box(0.11, 0.03, 0.016, "plastic_black", 0.004, at=(-0.12, 0, -0.014)))
    wheel_m.add(M.cyl(0.028, 0.22, "steel_dark", seg=12, at=(0, 0, -0.14)))
    wheel_m.add(M.soft_box(0.09, 0.11, 0.10, 0.02, "plastic_black", at=(0, 0, -0.10), levels=1))
    for sy in (1, -1):                                     # 레버
        wheel_m.add(M.cyl(0.008, 0.13, "plastic_black", seg=8, axis="y", at=(0, sy * 0.115, -0.085)))
    t = M.xform((X_DASH - 0.48, 0.40, 1.02), M.rpy(pitch=-68.0))
    wheel_m.transform(t)
    hull_src.transform(t)
    p.add(wheel_m, hull=hull_of(hull_src.v))
    return a


def console():
    """센터 콘솔. 원점은 차량 원점."""
    xc = X_CONSOLE
    m = M.soft_box(1.15, 0.26, 0.30, 0.03, "car_interior", at=(xc, 0, 0.56), levels=1)
    m.add(M.soft_box(0.42, 0.22, 0.05, 0.02, "leather", at=(xc - 0.32, 0, 0.725), levels=1))         # 팔걸이 덮개
    m.add(M.box(0.50, 0.20, 0.006, "car_gloss_black", at=(xc + 0.20, 0, 0.713)))
    for dx in (0.04, 0.16):                                # 컵홀더
        m.add(M.tube(0.042, 0.036, 0.008, "car_chrome", seg=20, at=(xc + dx, 0.04, 0.718)))
    m.add(M.sphere(0.032, "glass", seg=16, rings=10, at=(xc + 0.32, -0.03, 0.735)))                  # 크리스털 변속 다이얼
    m.add(M.cyl(0.040, 0.012, "car_chrome", seg=20, at=(xc + 0.32, -0.03, 0.719)))
    m.add(M.cyl(0.028, 0.014, "aluminum", seg=20, at=(xc + 0.42, 0.04, 0.722)))
    return m


def fem_core():
    """FEM 안쪽의 냉각 모듈과 범퍼 빔."""
    m = M.box(0.07, 1.30, 0.50, "aluminum", 0.01, at=(2.20, 0, 0.66))
    m.add(M.box(0.10, 1.20, 0.12, "steel_dark", 0.02, at=(2.28, 0, 0.52)))
    m.add(M.box(0.05, 1.30, 0.05, "plastic_black", at=(2.20, 0, 0.93)))
    return m


def vehicle_assets():
    verts, polys, tags = _split(2)
    sk = Skin(verts, polys, tags)
    out = []
    comps = []

    def emit(name, m, origin=(0.0, 0.0, 0.0), hull_cell=(0.55, 0.5, 0.45), skin=None):
        """skin=(면 선택 함수, 두께) 를 주면 충돌체를 바깥 면에서 만든다."""
        m.move(-origin[0], -origin[1], -origin[2])
        a = Asset(f"gv90_{name}")
        p = a.part()
        p.add(m, hull=False)
        if skin is None:
            groups = M.grid_hulls(m.v, hull_cell)
        else:
            sel = [q for q, t in zip(polys, tags) if skin[0](t)]
            groups = [g - np.asarray(origin) for g in M.poly_hulls(verts, sel, hull_cell, skin[1])]
        for g in groups:
            p.hulls.append(hull_of(g, 16))
        out.append(a)
        comps.append(dict(name=name, asset=a.name, pos=[round(float(c), 4) for c in origin], rpy=[0, 0, 0]))
        return a

    is_body = lambda t: t.startswith("body")
    body = _panel(verts, polys, tags, is_body, 0.035, _body_mat)
    body.add(body_trim(sk, polys, tags))
    # 실내 바닥. 뒤 구동 모듈 위는 한 단 높고, 앞 구동 모듈 위(후드 밑)는 비어 있다.
    floors = [M.box(X_FLOOR[1] - X_FLOOR[0], 1.56, 0.02, "car_paint", at=((X_FLOOR[0] + X_FLOOR[1]) / 2, 0, 0.385)),
              M.box(X_FLOOR[0] + 2.45, 1.20, 0.02, "car_paint", at=((X_FLOOR[0] - 2.45) / 2, 0, Z_REAR_FLOOR)),
              M.box(0.02, 1.20, Z_REAR_FLOOR - 0.385, "car_paint", at=(X_FLOOR[0], 0, (Z_REAR_FLOOR + 0.385) / 2))]
    for f in floors:
        body.add(f)
    a = emit("body", body, hull_cell=(0.2, 0.45, 0.25), skin=(is_body, 0.035))
    for f in floors[:2]:
        a.parts[0].hulls.append(hull_of(f.v))

    for end, x0, x1 in (("f", *X_DOOR_F), ("r", *X_DOOR_R)):
        for side, sy in (("l", 1), ("r", -1)):
            key = f"door_{end}{side}"
            pick = lambda t, key=key: t.split("#")[0].split(":")[0] == key
            panel = _panel(verts, polys, tags, lambda t: pick(t) and ":glass" not in t, 0.10, _door_mat)
            glass = _panel(verts, polys, tags, lambda t: pick(t) and ":glass" in t, 0.008, lambda t: "glass_dark")
            panel.add(glass)
            panel.add(door_trim(sk, polys, tags, end, sy, x0, x1))
            emit(key, panel, origin=((x0 + x1) / 2, sy * 0.95, 0.75), hull_cell=(0.6, 0.4, 0.5), skin=(pick, 0.10))

    for key, mat, th in (("windshield", "glass_dark", 0.008), ("glass_rear", "glass_dark", 0.008),
                         ("glass_qtr", "glass_dark", 0.008)):
        pick = lambda t, key=key: t.split("#")[0] == key
        emit(key, _panel(verts, polys, tags, pick, th, lambda t, mat=mat: mat), skin=(pick, th))
    for key in ("bumper_f", "bumper_r"):
        pick = lambda t, key=key: t.split("#")[0].split(":")[0] == key
        bm = _panel(verts, polys, tags, pick, 0.03, lambda t: "car_trim" if ":low" in t else "car_paint")
        bm.add(bumper_trim(sk, key.endswith("f")))
        emit(key, bm, skin=(pick, 0.03))
    pick = lambda t: t.split("#")[0] == "fem"
    fem = _panel(verts, polys, tags, pick, 0.03, lambda t: "car_paint")
    core = fem_core()
    hull_pts = np.vstack([fem.v, core.v])
    fem.add(core)
    fem.add(fem_trim(sk))
    a = emit("fem", fem, hull_cell=(0.6, 0.9, 0.6))
    a.parts[0].hulls = [hull_of(g, 16) for g in M.grid_hulls(hull_pts, (0.6, 0.9, 0.6))]

    simple = [
        ("carpet", M.box(X_FLOOR[1] - X_FLOOR[0] - 0.06, 1.50, 0.025, "fabric_grey",
                         at=((X_FLOOR[0] + X_FLOOR[1]) / 2, 0, 0.41))),
        ("headliner", M.slab(TK.HEADLINER["length"], TK.HEADLINER["width"], TK.HEADLINER["t"], 0.12, "headliner",
                             at=(TK.HEADLINER["x"], 0, TK.HEADLINER["z"]))),
        ("console", console()),
    ]
    for name, m in simple:
        a = emit(name, m, hull_cell=(4.0, 2.0, 1.0))
        if name == "console":
            a.parts[0].hulls = [hull_of(M.box(1.15, 0.26, 0.34, at=(X_CONSOLE, 0, 0.58)).v)]

    for a, name in ((crashpad(), "crashpad"), (steering(), "steering"), (chassis(), "chassis")):
        out.append(a)
        comps.append(dict(name=name, asset=a.name, pos=[0, 0, 0], rpy=[0, 0, 0]))
    for a in (seat("front"), seat("second"), seat("third"), wheel()):
        out.append(a)
    xs = TK.X_SEAT
    for name, kind, x, y in (("seat_fl", "front", xs["front"], 0.43), ("seat_fr", "front", xs["front"], -0.43),
                             ("seat_2l", "second", xs["second"], 0.44), ("seat_2r", "second", xs["second"], -0.44),
                             ("seat_3", "third", xs["third"], 0.0)):
        comps.append(dict(name=name, asset=f"gv90_seat_{kind}", pos=[x, y, 0.42 if kind != "third" else Z_REAR_FLOOR + 0.035],
                          rpy=[0, 0, 0]))
    for name, x, y in (("wheel_fl", XC, P.TRACK_F / 2), ("wheel_fr", XC, -P.TRACK_F / 2),
                       ("wheel_rl", -XC, P.TRACK_R / 2), ("wheel_rr", -XC, -P.TRACK_R / 2)):
        comps.append(dict(name=name, asset="gv90_wheel", pos=[x, y, P.WHEEL_R], rpy=[0, 0, 0 if y > 0 else 180]))

    car = Asset("gv90", kind="vehicle", components=comps,
                dims=dict(length=P.CAR_NOSE - P.CAR_TAIL, width=2 * P.CAR_HALF_W, height=P.CAR_H,
                          wheelbase=P.WHEELBASE))
    out.append(car)
    return out


def yard_car():
    """야적장에 수백 대씩 세우는 GV90. 같은 차체를 한 단계 덜 나눈 겉면 한 장이고 실내와 하부는 없다."""
    verts, polys, tags = _split(1)

    def mat_of(t):
        key = t.split("#")[0].split(":")[0]
        if ":glass" in t or key in ("windshield", "glass_rear", "glass_qtr"):
            return "glass_dark"
        if key.startswith("door"):
            return _door_mat(t)
        if key.startswith("bumper"):
            return "car_trim" if ":low" in t else "car_paint"
        return "car_paint" if key == "fem" else _body_mat(t)

    keep = [(p, t) for p, t in zip(polys, tags) if "#in" not in t]
    m = M.from_polys(verts, [k[0] for k in keep], crease=35.0, mats=[mat_of(k[1]) for k in keep])
    lo, hi = m.bounds()
    m.add(M.box(hi[0] - lo[0] - 1.5, hi[1] - lo[1] - 0.5, 0.03, "car_underbody", at=((lo[0] + hi[0]) / 2, 0, 0.27)))
    sk = Skin(verts, polys, tags)
    for x, half in ((XC, P.TRACK_F / 2), (-XC, P.TRACK_R / 2)):
        for sy in (-1, 1):
            m.add(M.cyl(P.WHEEL_R, 0.285, "tire", seg=16, axis="y", at=(x, sy * half, P.WHEEL_R), bevel=0.02))
            m.add(M.cyl(P.RIM_R, 0.02, "aluminum", seg=12, axis="y", at=(x, sy * (half + 0.135), P.WHEEL_R)))
            m.add(M.cyl(0.10, 0.03, "car_gloss_black", seg=8, axis="y", at=(x, sy * (half + 0.14), P.WHEEL_R)))
    for x0, d, z0, mat in ((hi[0] + 1.0, -1.0, 0.80, "lamp_white"), (lo[0] - 1.0, 1.0, 0.94, "lamp_red")):   # 두 줄 램프: 겉면을 따라 붙인다
        for sy in (-1, 1):
            for dz in (0.0, 0.075):
                hit = [sk.cast((x0, sy * y, z0 + dz), (d, 0.0, 0.0)) for y in (0.42, 0.56, 0.70, 0.82)]
                pts = [h[0] for h in hit if h is not None]
                for a_, b_ in zip(pts[:-1], pts[1:]):
                    ln = float(np.hypot(b_[0] - a_[0], b_[1] - a_[1]))
                    seg = M.box(0.03, ln + 0.01, 0.026, mat).turn(yaw=math.degrees(math.atan2(b_[1] - a_[1], b_[0] - a_[0])) - 90.0)
                    m.add(seg.move((a_[0] + b_[0]) / 2 - d * 0.004, (a_[1] + b_[1]) / 2, z0 + dz))
    a = Asset("gv90_yard", kind="vehicle")
    p = a.part()
    p.add(m, hull=False)
    p.hull_box(hi[0] - lo[0], hi[1] - lo[1], 0.84, at=((lo[0] + hi[0]) / 2, 0, 0.70))
    p.hull_box(3.50, 1.80, hi[2] - 1.12, at=(-0.70, 0, (hi[2] + 1.12) / 2))
    return a


_CACHE = []


def assets():
    if not _CACHE:
        _CACHE.extend(vehicle_assets())
        _CACHE.append(yard_car())
    return _CACHE
