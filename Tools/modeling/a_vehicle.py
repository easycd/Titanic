"""제네시스 GV90. 원점은 휠베이스 중앙의 지면, +X 가 전방, +Y 가 좌측.

차체 외판은 길이 방향 단면을 이어 만든 뒤 세분화하고, 도어·유리·범퍼를 잘라 별도 부품으로 낸다.
"""
import math

import numpy as np

import mesh as M
import plant as P
import tasks as TK
from asset import Asset, hull_of

XC = P.WHEELBASE / 2          # 축 위치
R_ARCH = 0.48
Y_WELL = 0.63                 # 휠 하우스 안쪽 벽
X_DOOR_F = (1.05, -0.10)
X_DOOR_R = (-0.10, -XC + R_ARCH)
X_COWL, X_ROOF_F, X_ROOF_R, X_GLASS_R = XC - R_ARCH, 0.30, -2.32, -2.64     # 긴 보닛: 앞유리 밑이 앞 아치 뒤끝이다

XS = sorted({P.CAR_NOSE, P.CAR_NOSE - 0.022, 2.47, 2.30, XC + R_ARCH, 1.98, 1.80, XC, 1.445, X_COWL, 1.05, 0.75, 0.52,
             X_ROOF_F, 0.15, -0.04, -0.10, -0.16, -0.45, -0.80, -1.06, -XC + R_ARCH, -1.265, -1.445, -XC, -1.80, -1.98,
             -XC - R_ARCH, X_ROOF_R, -2.50, X_GLASS_R, P.CAR_TAIL + 0.022, P.CAR_TAIL}, reverse=True)
GLASS_F = (-0.04, 1.05)       # 도어 유리 범위. 나머지는 필러
GLASS_R = (-1.06, -0.16)
GLASS_Q = (-1.98, -1.265)


def _tab(x, pts):
    xs, ys = zip(*pts)
    return float(np.interp(x, xs, ys))


# 옆모습과 평면 윤곽. 사진의 비례를 따른다: 거의 수평인 긴 보닛과 곧게 선 앞얼굴, 평평한 지붕, 곧게 선 뒷면.
TOP = [(-2.7425, 1.20), (-2.64, 1.235), (-2.32, 1.72), (-1.98, 1.785), (-0.30, 1.815), (0.30, 1.765),
       (X_COWL, 1.215), (1.6225, 1.185), (2.30, 1.14), (2.47, 1.115), (2.5425, 1.06)]
CROWN = [(-2.7425, 0.03), (-2.64, 0.03), (-2.50, 0.05), (-2.32, 0.07), (0.30, 0.07), (X_COWL, 0.03), (2.5425, 0.03)]
W_EDGE = [(-2.7425, 0.80), (-2.64, 0.80), (-2.32, 0.775), (-0.30, 0.80), (0.30, 0.775), (X_COWL, 0.87), (2.30, 0.87),
          (2.47, 0.84), (2.5425, 0.78)]
BELT = [(-2.7425, 1.14), (-2.64, 1.20), (-2.32, 1.235), (-1.14, 1.24), (1.05, 1.225), (X_COWL, 1.185), (1.6225, 1.15),
        (2.30, 1.105), (2.47, 1.08), (2.5425, 1.02)]
W_BELT = [(-2.7425, 0.875), (-2.64, 0.93), (-2.10, 0.98), (1.05, 0.99), (X_COWL, 0.985), (2.30, 0.955), (2.47, 0.915),
          (2.5425, 0.83)]
W_MAX = [(-2.7425, 0.90), (-2.64, 0.955), (-2.50, 0.985), (-2.10, 1.008), (-1.14, 1.015), (1.05, 1.015), (2.10, 1.0),
         (2.30, 0.985), (2.47, 0.945), (2.5425, 0.86)]
Z_MID = [(-2.7425, 0.80), (-2.50, 0.74), (2.30, 0.74), (2.5425, 0.80)]
Z_SILL = [(-2.7425, 0.36), (-2.50, 0.30), (-1.14, 0.24), (1.14, 0.24), (2.30, 0.30), (2.5425, 0.36)]
Z_FLOOR = [(-2.7425, 0.38), (-2.30, 0.36), (2.20, 0.36), (2.5425, 0.38)]


def _edge_z(x):
    """지붕(보닛) 가장자리 높이."""
    return _tab(x, TOP) - _tab(x, CROWN)


def _win(sk, x, s, out=0.004):
    """옆 유리면 위의 점. s=0 이 벨트라인, 1 이 지붕 모서리 바로 아래. 유리면은 평면에 가까워 두 점으로 잡는다."""
    z0 = _tab(x, BELT)
    h = _edge_z(x) - z0
    za, zb = z0 + h * 0.15, z0 + h * 0.55
    ya, yb = sk.y(x, za), sk.y(x, zb)
    z = z0 + h * 0.90 * s
    return (x, ya + (yb - ya) * (z - za) / (zb - za) + out, z)


NR = 20                       # 단면 고리의 점 수
W_SHOULDER = 0.012            # 어깨선이 벨트라인보다 바깥으로 나온 폭


def _ring(x):
    """x 위치 단면의 고리 점 20개. 순서: 바닥 중앙, 좌측 아래에서 위로, 지붕 중앙, 우측 위에서 아래로."""
    top = _tab(x, TOP)
    crown = _tab(x, CROWN)
    we, wm, wb = _tab(x, W_EDGE), _tab(x, W_MAX), _tab(x, W_BELT)
    zs, zf, zm, zb = _tab(x, Z_SILL), _tab(x, Z_FLOOR), _tab(x, Z_MID), _tab(x, BELT)
    half = [
        (0.0, zf),
        (0.50, zf),
        (0.80, zf),
        (wm - 0.03, zs),
        (wm - 0.004, zs + 0.07),                           # 로커 윗모서리
        (wm, zm),
        (wb + W_SHOULDER, zb - 0.075),                     # 어깨선
        (wb, zb),
        (we, top - crown),
        (we * 0.82, top - 0.012),
        (0.0, top),
    ]
    for xc in (XC, -XC):                                   # 휠 아치
        d = abs(x - xc)
        if d < R_ARCH + 1e-6:
            za = P.WHEEL_R + math.sqrt(max(R_ARCH ** 2 - d ** 2, 0.0))
            za = max(za, zs)
            half[1] = (Y_WELL, zf)
            half[2] = (Y_WELL, max(za, zf))
            half[3] = (wm - 0.03, za)
            half[4] = (wm - 0.004, za + 0.025)
            half[5] = (wm, max(half[5][1], za + 0.09))
    if x > 2.40 or x < -2.60:                              # 앞뒤 끝은 바닥을 좁힌다
        half[1] = (0.35, zf)
        half[2] = (0.60, zf)
    left = [(x, y, z) for y, z in half]
    right = [(x, -y, z) for y, z in half[1:-1]][::-1]
    return left + right


def _seg_type(j):
    return j if j < NR // 2 else NR - 1 - j


def _tag(xm, t, side):
    """단면 사이 면의 부품 태그. t: 0~1 바닥, 2 로커 밑, 3~6 옆면, 7 창, 8~9 윗면."""
    if 3 <= t <= 7:
        if X_DOOR_F[1] < xm < X_DOOR_F[0]:
            return f"door_f{side}" + (":glass" if t == 7 and GLASS_F[0] < xm < GLASS_F[1] else "")
        if X_DOOR_R[1] < xm < X_DOOR_R[0]:
            return f"door_r{side}" + (":glass" if t == 7 and GLASS_R[0] < xm < GLASS_R[1] else "")
    if t == 7 and GLASS_Q[0] < xm < GLASS_Q[1]:
        return "glass_qtr"
    if t == 7 and GLASS_Q[0] < xm < X_COWL:              # D 필러는 차체 색이다
        return "body:pillar"
    if t == 9:                                             # 바깥쪽 띠(t=8)는 필러로 남긴다
        if X_ROOF_F < xm < X_COWL:
            return "windshield"
        if X_GLASS_R < xm < X_ROOF_R:
            return "glass_rear"
        if -1.80 < xm < 0.15:
            return "body:roofglass"
    if xm > XC + R_ARCH and t <= 4:
        return "bumper_f"
    if xm < -XC - R_ARCH and t <= 4:
        return "bumper_r"
    if t <= 1 and not X_FLOOR[0] < xm < X_FLOOR[1]:
        return "open"                                      # 구동 모듈이 올라오는 자리는 밑이 뚫려 있다
    if t <= 2:
        return "body:under"
    return "body"


X_FLOOR = (-1.22, 1.15)       # 낮은 실내 바닥의 앞뒤 끝
Z_REAR_FLOOR = 0.70           # 3열과 적재 공간 바닥 높이


def body_cage():
    verts, polys, tags = [], [], []
    h = NR // 2
    for x in XS:
        verts += _ring(x)
    for i in range(len(XS) - 1):
        xm = (XS[i] + XS[i + 1]) / 2
        for j in range(NR):
            j2 = (j + 1) % NR
            polys.append((i * NR + j, (i + 1) * NR + j, (i + 1) * NR + j2, i * NR + j2))
            tags.append(_tag(xm, _seg_type(j), "l" if j < h else "r"))
    for end, base in (("f", 0), ("r", (len(XS) - 1) * NR)):
        cap = [(0, 1, NR - 1)] + [(k, k + 1, NR - 1 - k, NR - k) for k in range(1, h - 1)] + [(h - 1, h, h + 1)]
        cap_tags = ["bumper"] * 5 + ["face"] * 2 + ["body"] * 3
        for poly, tg in zip(cap, cap_tags):
            poly = tuple(base + k for k in poly)
            if end == "f":
                poly = poly[::-1]
            polys.append(poly)
            tags.append({"bumper": f"bumper_{end}", "face": "fem" if end == "f" else "body:tail", "body": "body"}[tg])
    # 바깥을 향하도록 면 방향을 맞춘다
    v = np.asarray(verts)
    fixed = []
    for poly in polys:
        pts = v[list(poly)]
        c = pts.mean(axis=0)
        n = np.cross(pts[1] - pts[0], pts[2] - pts[0])
        out = c - np.array([np.clip(c[0], -2.2, 2.0), 0.0, 0.95])
        fixed.append(poly if n @ out >= 0 else poly[::-1])
    return verts, fixed, tags


def _split(levels=2):
    verts, polys, tags = body_cage()
    for _ in range(levels):
        nv, nq = M.subdivide(verts, polys, 1)
        ntags = []
        for poly, tg in zip(polys, tags):
            ntags += [tg] * len(poly)
        verts, polys, tags = nv, nq, ntags
    return np.asarray(verts), polys, tags


def _panel(verts, polys, tags, pick, thickness, mat_of, crease=35.0):
    """태그가 pick 을 만족하는 면만 떼어 두께를 준 메시."""
    sel = [(p, t) for p, t in zip(polys, tags) if pick(t)]
    if not sel:
        return M.Mesh()
    v, p, t = M.solidify(verts, [s[0] for s in sel], thickness, [s[1] for s in sel])
    return M.from_polys(v, p, crease=crease, mats=[mat_of(tg) for tg in t])


def _body_mat(tag):
    if "roofglass" in tag and "#" not in tag:
        return "glass_dark"
    if "under" in tag:
        return "car_underbody"
    if "pillar" in tag and "#in" not in tag:
        return "car_gloss_black"
    return "car_paint"


class Skin:
    """세분화한 외판 위의 점을 찾는다. 장식 부품을 면에 붙일 때 쓴다."""

    def __init__(self, verts):
        from scipy.interpolate import LinearNDInterpolator, NearestNDInterpolator
        v = np.asarray(verts)

        def fit(sel, a, b, c):
            pts = v[sel]
            lin = LinearNDInterpolator(pts[:, [a, b]], pts[:, c])
            near = NearestNDInterpolator(pts[:, [a, b]], pts[:, c])

            def f(p, q):
                r = lin(p, q)
                return float(near(p, q)) if np.isnan(r) else float(r)
            return f

        self.y = fit((v[:, 1] > 0.84) & (v[:, 2] > 0.2), 0, 2, 1)          # (x, z) -> 왼쪽 옆면 y
        self.xf = fit(v[:, 0] > 2.36, 1, 2, 0)                              # (y, z) -> 앞면 x
        self.xr = fit(v[:, 0] < -2.50, 1, 2, 0)                             # (y, z) -> 뒷면 x
        self.z = fit(v[:, 2] > 0.9, 0, 1, 2)                                # (x, y) -> 윗면 z

    def side(self, x, z, out=0.0):
        return (x, self.y(x, z) + out, z)

    def side_path(self, xs, z_of, out=0.003):
        return [self.side(x, z_of(x) if callable(z_of) else z_of, out) for x in xs]


def _both(m):
    """왼쪽 것에 오른쪽 거울상을 더한다."""
    return m.copy().add(m.mirrored("y"))


def _plate_x(poly_yz, x, thick, mat):
    """YZ 평면의 다각형을 +X 로 thick 만큼 민 판."""
    m = M.extrude([(y, z) for y, z in poly_yz], thick, mat, crease=30.0)
    return m.transform(np.array([[0, 0, 1, x], [1, 0, 0, 0], [0, 1, 0, 0], [0, 0, 0, 1.0]]))


def _inside(poly, y, z):
    n, hit = len(poly), False
    for i in range(n):
        (y0, z0), (y1, z1) = poly[i], poly[(i + 1) % n]
        if (z0 > z) != (z1 > z) and y < y0 + (z - z0) * (y1 - y0) / (z1 - z0):
            hit = not hit
    return hit


# 앞 범퍼의 크레스트 그릴. 사진처럼 낮고 넓다 (y, z).
CREST = [(-0.70, 0.765), (0.70, 0.765), (0.72, 0.70), (0.54, 0.455), (-0.54, 0.455), (-0.72, 0.70)]
Z_LAMP = (0.985, 0.925)       # 두 줄 램프 높이
Z_TAIL = (1.040, 0.970)
V_DIP, V_HALF = 0.055, 0.30   # 앞 램프 가운데가 V 로 꺾이는 깊이와 반폭
LINE_W = 0.022


def _vz(z, y):
    """앞 램프 줄의 높이. 가운데에서 V 로 내려간다."""
    return z - V_DIP * max(0.0, 1.0 - abs(y) / V_HALF)


def _clip(poly, p0, p1):
    """볼록 다각형 안에 든 선분 구간. 없으면 None."""
    t0, t1 = 0.0, 1.0
    d = (p1[0] - p0[0], p1[1] - p0[1])
    n = len(poly)
    area = sum(poly[k][0] * poly[(k + 1) % n][1] - poly[(k + 1) % n][0] * poly[k][1] for k in range(n))
    sgn = 1.0 if area > 0 else -1.0
    for k in range(n):
        a, b = poly[k], poly[(k + 1) % n]
        nx, ny = -(b[1] - a[1]) * sgn, (b[0] - a[0]) * sgn            # 안쪽 법선
        num = nx * (p0[0] - a[0]) + ny * (p0[1] - a[1])
        den = nx * d[0] + ny * d[1]
        if abs(den) < 1e-12:
            if num < 0:
                return None
            continue
        t = -num / den
        if den > 0:
            t0 = max(t0, t)
        else:
            t1 = min(t1, t)
    if t1 - t0 < 1e-6:
        return None
    return ((p0[0] + d[0] * t0, p0[1] + d[1] * t0), (p0[0] + d[0] * t1, p0[1] + d[1] * t1))


def _mesh_grille(poly, x, cell=0.075, mat="car_chrome"):
    """다각형 안을 마름모 격자로 채운다 (YZ 평면, +X 가 앞)."""
    m = M.Mesh()
    ys = [q[0] for q in poly]
    zs = [q[1] for q in poly]
    span = (max(ys) - min(ys)) + (max(zs) - min(zs)) * 2
    slope = 0.62                                           # 마름모가 옆으로 눕는다
    k = int(span / cell) + 2
    for sgn in (1, -1):
        for i in range(-k, k + 1):
            c = i * cell
            p0 = (min(ys) - 0.1, sgn * slope * (min(ys) - 0.1) + c + 0.6)
            p1 = (max(ys) + 0.1, sgn * slope * (max(ys) + 0.1) + c + 0.6)
            seg = _clip(poly, p0, p1)
            if seg:
                (y0, z0), (y1, z1) = seg
                m.add(M.strip([(x, y0, z0), (x, y1, z1)], 0.011, 0.008, mat, up=(1, 0, 0)))
    return m


def _face_line(xs, z_of, y0, y1, n, sgn, w, t, mat, out=0.003):
    """앞면이나 뒷면을 따라 가로로 가는 띠."""
    pts = [(xs(y, z_of(y)) + sgn * out, y, z_of(y)) for y in np.linspace(y0, y1, n)]
    return M.strip(pts if sgn > 0 else pts[::-1], w, t, mat, up=(sgn, 0, 0))


def fem_trim(sk):
    """FEM 앞면: 차폭을 가로지르다 가운데에서 V 로 꺾이는 두 줄 램프와 엠블럼."""
    m = M.Mesh()
    ys = sorted(set(np.round(np.concatenate([np.linspace(-0.84, 0.84, 15), [-V_HALF, 0.0, V_HALF]]), 4)))
    for z in Z_LAMP:
        pts = [(sk.xf(y, _vz(z, y)) + 0.002, y, _vz(z, y)) for y in ys]
        m.add(M.strip(pts, LINE_W + 0.020, 0.004, "car_gloss_black", up=(1, 0, 0)))
        pts = [(x + 0.003, y, zz) for x, y, zz in pts]
        m.add(M.strip(pts, LINE_W, 0.008, "lamp_white", up=(1, 0, 0)))
    ze = Z_LAMP[0] + 0.012                                 # 윙 엠블럼
    xe = sk.xf(0.0, ze) + 0.004
    m.add(_plate_x([(-0.105, ze + 0.018), (-0.02, ze - 0.006), (0.02, ze - 0.006), (0.105, ze + 0.018), (0.02, ze + 0.012),
                    (-0.02, ze + 0.012)], xe, 0.006, "car_chrome"))
    m.add(_plate_x([(-0.022, ze + 0.020), (0.022, ze + 0.020), (0.022, ze + 0.002), (0.0, ze - 0.014), (-0.022, ze + 0.002)],
                   xe + 0.002, 0.007, "car_gloss_black"))
    return m


def bumper_trim(sk, front):
    """범퍼. 앞은 크레스트 그릴과 번호판, 크롬 립. 뒤는 크롬 띠와 디퓨저, 번호판, 반사판."""
    m = M.Mesh()
    xs = sk.xf if front else sk.xr
    sgn = 1 if front else -1
    line = lambda z, y1, w, t, mat, n=9: _face_line(xs, lambda y: z, -y1, y1, n, sgn, w, t, mat)
    if front:
        x0 = xs(0.0, 0.60)
        m.add(_plate_x(CREST, x0 - 0.004, 0.008, "car_gloss_black"))
        m.add(_mesh_grille(CREST, x0 + 0.004))
        ring = [(x0 + 0.010, y, z) for y, z in CREST]
        m.add(M.pipe(ring, 0.010, "car_chrome", seg=6, closed=True))
        m.add(M.strip([(x0 + 0.006, -0.655, 0.615), (x0 + 0.006, 0.655, 0.615)], 0.030, 0.014, "car_chrome", up=(1, 0, 0)))
        m.add(M.box(0.010, 0.54, 0.125, "car_gloss_black", 0.003, at=(x0 + 0.018, 0, 0.545)))       # 번호판
        m.add(M.box(0.006, 0.52, 0.110, "plastic_white", at=(x0 + 0.025, 0, 0.545)))
        for sy in (1, -1):                                 # 그릴 옆 크롬 꺾쇠와 에어 커튼
            y = sy * 0.80
            m.add(_plate_x([(y - 0.022, 0.48), (y + 0.022, 0.50), (y + 0.022, 0.70), (y - 0.022, 0.72)], xs(y, 0.6) - 0.004, 0.008,
                           "car_gloss_black"))
        m.add(line(0.418, 0.66, 0.045, 0.010, "car_chrome"))                                      # 아래 립
    else:
        m.add(line(0.560, 0.80, 0.040, 0.010, "car_chrome", 11))                                  # 범퍼 크롬 띠
        xd = xs(0.0, 0.47)
        m.add(_plate_x([(-0.72, 0.40), (0.72, 0.40), (0.76, 0.53), (-0.76, 0.53)], xd - 0.006, 0.006, "car_trim"))   # 디퓨저
        m.add(line(0.405, 0.60, 0.030, 0.010, "car_chrome"))
        x0 = xs(0.0, 0.68)
        m.add(M.box(0.010, 0.54, 0.125, "car_gloss_black", 0.003, at=(x0 - 0.003, 0, 0.68)))
        m.add(M.box(0.006, 0.52, 0.110, "plastic_white", at=(x0 - 0.010, 0, 0.68)))
        for sy in (1, -1):
            m.add(M.box(0.008, 0.20, 0.022, "lamp_red", at=(xs(sy * 0.70, 0.62) - 0.004, sy * 0.70, 0.62)))
    return m


def _side_lines(sk, zs, x_from, x_to, mat):
    """옆면을 따라가는 두 줄 램프 (왼쪽)."""
    m = M.Mesh()
    for z, (xa, xb) in zip(zs, zip(x_from, x_to)):
        pts = [sk.side(x, z, 0.0025) for x in np.linspace(xa, xb, 10)]
        m.add(M.strip(pts, LINE_W + 0.016, 0.003, "car_gloss_black", up=(0, 1, 0)))
        m.add(M.strip([(x, y + 0.003, zz) for x, y, zz in pts], LINE_W, 0.006, mat, up=(0, 1, 0)))
    return m


def body_trim(sk):
    """차체 장식: 펜더와 뒷면의 두 줄 램프, 유리창 크롬 테두리, 스포일러, 와이퍼."""
    m = M.Mesh()
    for z in Z_TAIL:                                       # 테일램프: 차폭을 가로지른다
        m.add(_face_line(sk.xr, lambda y: z, -0.85, 0.85, 13, -1, LINE_W + 0.016, 0.003, "car_gloss_black"))
        m.add(_face_line(sk.xr, lambda y: z, -0.85, 0.85, 13, -1, LINE_W, 0.007, "lamp_red", out=0.005))
    zc = Z_TAIL[0] + 0.055
    xl = sk.xr(0.0, zc) - 0.003
    for k in range(7):                                     # GENESIS 레터링
        m.add(M.box(0.005, 0.030, 0.020, "car_chrome", at=(xl, (k - 3) * 0.052, zc)))
    left = M.Mesh()
    left.add(_side_lines(sk, Z_LAMP, (2.50, 2.50), (X_DOOR_F[0] + 0.07, X_DOOR_F[0] + 0.24), "lamp_white"))
    left.add(_side_lines(sk, Z_TAIL, (-2.70, -2.70), (-2.30, -2.38), "lamp_red"))
    # 유리창 크롬 테두리: 도어 밖 구간의 벨트라인, 지붕선, 쿼터 유리 뒤끝
    for xa, xb in ((X_DOOR_R[1] - 0.004, GLASS_Q[0] - 0.02),):
        left.add(M.strip([_win(sk, x, 0.0, 0.004) for x in np.linspace(xa, xb, 6)], 0.022, 0.007, "car_chrome", up=(0, 1, 0.2)))
    top = [_win(sk, x, 1.0, 0.008) for x in np.linspace(X_DOOR_F[0] - 0.04, GLASS_Q[0] - 0.02, 26)]
    left.add(M.strip(top, 0.024, 0.008, "car_chrome", up=(0, 1, 0.5)))
    xq = GLASS_Q[0] - 0.02
    left.add(M.strip([_win(sk, xq, s, 0.006) for s in np.linspace(1.0, 0.0, 5)], 0.024, 0.007, "car_chrome", up=(0, 1, 0.2)))
    left.add(M.strip([_win(sk, GLASS_Q[1] + 0.045, s, 0.006) for s in np.linspace(1.0, 0.0, 5)], 0.075, 0.006, "car_chrome",
                     up=(0, 1, 0.2)))                                                             # C 필러 크롬
    zr = lambda x: _tab(x, Z_SILL) + 0.10                  # 로커 크롬 (도어 밖 구간)
    for xa, xb in ((X_DOOR_F[0] + 0.004, XC - R_ARCH - 0.03), (X_DOOR_R[1] - 0.004, -XC + R_ARCH + 0.03)):
        if abs(xa - xb) > 0.03:
            left.add(M.strip(sk.side_path(np.linspace(xb, xa, 4) if xb < xa else np.linspace(xa, xb, 4), zr), 0.055, 0.008,
                             "car_chrome", up=(0, 1, 0)))
    m.add(_both(left))
    xs_sp = X_ROOF_R - 0.035                               # 루프 스포일러
    zsp = sk.z(xs_sp + 0.05, 0.0)
    sp = M.soft_box(0.13, 1.30, 0.026, 0.010, "car_paint", levels=1)
    m.add(sp.turn(pitch=3.0).move(xs_sp, 0, zsp - 0.006))
    m.add(M.box(0.008, 0.60, 0.010, "lamp_red", at=(xs_sp - 0.066, 0, zsp - 0.008)))                              # 보조 제동등
    fin = M.loft([[(-2.02, -0.025, 0), (-1.80, -0.025, 0), (-1.80, 0.025, 0), (-2.02, 0.025, 0)],
                  [(-2.02, -0.006, 0.055), (-1.93, -0.006, 0.035), (-1.93, 0.006, 0.035), (-2.02, 0.006, 0.055)]],
                 "car_paint", crease=30.0)
    m.add(fin.move(0, 0, sk.z(-1.95, 0.0) - 0.004))
    for sy in (1, -1):                                     # 와이퍼
        w = M.box(0.52, 0.018, 0.014, "car_trim").turn(yaw=sy * 84.0).move(X_COWL + 0.02, sy * 0.30, sk.z(X_COWL + 0.02, 0.3) + 0.010)
        m.add(w)
    return m


def door_trim(sk, end, side_sign, x0, x1):
    """도어 장식: 유리창 크롬 테두리, 필러 크롬, 손잡이, 틈새 선, 로커 크롬, 미러, 안쪽 팔걸이."""
    left = M.Mesh()
    xa, xb = max(x0, x1) - 0.004, min(x0, x1) + 0.004
    gx = GLASS_F if end == "f" else GLASS_R
    left.add(M.strip([_win(sk, x, 0.0, 0.004) for x in np.linspace(xb, xa, 8)], 0.022, 0.007, "car_chrome", up=(0, 1, 0.2)))
    for xe in ((gx[0] - 0.012,) if end == "f" else (gx[1] + 0.012, gx[0] - 0.045)):          # B, C 필러 크롬 띠
        left.add(M.strip([_win(sk, xe, s, 0.006) for s in np.linspace(1.0, 0.0, 5)], 0.075, 0.006, "car_chrome", up=(0, 1, 0.2)))
    zs = lambda x: _tab(x, Z_SILL) + 0.10
    left.add(M.strip(sk.side_path(np.linspace(xb + 0.004, xa - 0.004, 6), zs), 0.055, 0.008, "car_chrome", up=(0, 1, 0)))
    for xe in (xa, xb):                                    # 도어 틈
        zt = _tab(xe, BELT) - 0.01
        pts = [sk.side(xe, z, 0.0015) for z in np.linspace(_tab(xe, Z_SILL) + 0.04, zt, 6)]
        left.add(M.strip(pts, 0.007, 0.001, "car_trim", up=(0, 1, 0)))
    xh = xb + 0.22 if end == "f" else xa - 0.22           # 손잡이는 B 필러 쪽, 램프 줄 높이
    zh = Z_LAMP[0] + 0.07
    h = M.soft_box(0.22, 0.014, 0.026, 0.006, "car_chrome", levels=1)
    left.add(h.move(xh, sk.y(xh, zh) + 0.005, zh))
    if end == "f":                                         # 사이드 미러
        xm = xa - 0.16
        _, ym, zm = _win(sk, xm, 0.0, 0.0)
        zm += 0.03
        left.add(M.box(0.05, 0.10, 0.022, "car_gloss_black", 0.006, at=(xm, ym + 0.04, zm)))
        cap = M.soft_box(0.10, 0.19, 0.10, 0.03, "car_paint", levels=2)
        left.add(cap.move(xm - 0.005, ym + 0.16, zm + 0.045))
        left.add(M.box(0.004, 0.16, 0.075, "chrome", at=(xm - 0.055, ym + 0.16, zm + 0.045)))
    # 실내 쪽
    xc, yi = (xa + xb) / 2, sk.y((xa + xb) / 2, 0.80) - 0.10
    arm = M.soft_box(abs(xa - xb) * 0.62, 0.07, 0.07, 0.02, "leather", levels=1)
    left.add(arm.move(xc - 0.02, yi - 0.03, 0.80))
    left.add(M.cyl(0.085, 0.012, "plastic_black", seg=20, axis="y", at=(xc + 0.22, yi - 0.004, 0.55)))
    left.add(M.cyl(0.07, 0.014, "aluminum", seg=20, axis="y", at=(xc + 0.22, yi - 0.006, 0.55)))
    left.add(M.box(0.16, 0.012, 0.03, "car_chrome", 0.004, at=(xc + 0.10, yi - 0.006, 0.93)))
    return left if side_sign > 0 else left.mirrored("y")


def wheel():
    """23인치 휠. 넓은 원판에 물방울 구멍 다섯 개가 난 꽃잎 모양. 원점은 휠 중심, 차축은 Y(+Y 가 바깥)."""
    r, w, rr = P.WHEEL_R, 0.285, 0.335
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
    zf = hw - 0.028
    # 휠 면: 가운데가 살짝 솟고 림 앞에서 접시처럼 들어간다
    face = M.lathe([(0.0, zf + 0.012), (0.085, zf + 0.012), (0.105, zf + 0.004), (rr - 0.050, zf - 0.004), (rr - 0.026, zf - 0.014),
                    (rr - 0.012, zf + 0.004), (rr + 0.002, zf + 0.006), (rr + 0.004, zf - 0.010), (rr, hw - 0.030)],
                   seg=60, mat="aluminum", crease=40, cap=False)
    r0, r1 = 0.125, rr - 0.036
    for k in range(5):                                     # 꽃잎 사이의 물방울 구멍 (어두운 판으로 표현)
        pts = []
        for u in np.linspace(0.0, 1.0, 9):                 # 안쪽 꼭짓점에서 림 쪽으로 벌어진다
            rad = r0 + (r1 - r0) * u
            pts.append((rad, math.radians(3.0 + 19.0 * u ** 0.8)))
        outline = [(rad, -ang) for rad, ang in pts] + [(r1 + 0.008, 0.0)] + [(rad, ang) for rad, ang in pts[::-1]]
        base = math.radians(72.0 * k + 36.0)
        poly = [(rad * math.cos(base + ang + 0.10 * (rad - r0) / (r1 - r0)), rad * math.sin(base + ang + 0.10 * (rad - r0) / (r1 - r0)))
                for rad, ang in outline]
        hole = M.extrude(poly, 0.004, "car_gloss_black", crease=30.0)
        face.add(hole.move(0, 0, zf + 0.002))
        for q0, q1 in zip(poly, poly[1:] + poly[:1]):       # 구멍 테두리
            face.add(M.pipe([(q0[0], q0[1], zf + 0.006), (q1[0], q1[1], zf + 0.006)], 0.0035, "car_chrome", seg=4))
    face.add(M.lathe([(0.0, zf + 0.026), (0.040, zf + 0.025), (0.058, zf + 0.018), (0.064, zf + 0.010)], seg=28, mat="car_chrome",
                     crease=50, cap=False))                # 센터 캡
    face.add(M.cyl(0.034, 0.004, "car_gloss_black", seg=20, at=(0, 0, zf + 0.027)))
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
        p.add(M.box(2.26, 0.05, 0.07, "aluminum", 0.01, at=(0, sy * 0.765, 0.25)), hull=False)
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
        nose = 1.20 - 0.10 * (abs(y) / 0.86) ** 2
        secs.append([(nose, y, 0.86), (nose, y, 1.10), (nose - 0.10, y, 1.145), (nose - 0.22, y, 1.15),
                     (nose - 0.33, y, 1.12), (nose - 0.36, y, 1.07), (nose - 0.35, y, 0.98), (nose - 0.34, y, 0.90),
                     (nose - 0.18, y, 0.80)])
    hull_secs = [[s[0], s[1], s[3], s[5], s[7], s[8]] for s in secs[::2]]
    p.add(M.loft(secs, "car_interior", crease=40), hull=False)
    p.hull(np.array([q for s in hull_secs for q in s]))
    p.add(M.soft_box(0.02, 1.60, 0.05, 0.008, "leather", at=(0.845, 0, 1.03), levels=1), hull=False)         # 가죽 띠
    p.add(M.box(0.012, 1.50, 0.022, "aluminum", at=(0.842, 0, 0.985)), hull=False)                        # 송풍구 띠
    scr = M.soft_box(0.018, 0.74, 0.145, 0.006, "car_gloss_black", levels=1)
    scr.add(M.box(0.004, 0.70, 0.115, "screen", at=(-0.011, 0, 0)))
    p.add(scr.turn(pitch=-8).move(0.86, 0.14, 1.17), hull=False)
    p.add(M.box(0.30, 0.08, 0.05, "steel_dark", at=(1.02, 0.40, 0.86)), hull=False)      # 스티어링 컬럼 자리
    p.add(M.box(0.012, 0.42, 0.16, "car_interior", 0.004, at=(0.855, -0.45, 0.90)), hull=False)             # 글러브 박스
    p.add(M.box(0.014, 0.10, 0.012, "car_chrome", at=(0.850, -0.45, 0.955)), hull=False)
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
    t = M.xform((0.72, 0.40, 1.02), M.rpy(pitch=-68.0))
    wheel_m.transform(t)
    hull_src.transform(t)
    p.add(wheel_m, hull=hull_of(hull_src.v))
    return a


def console():
    """센터 콘솔. 원점은 차량 원점."""
    m = M.soft_box(1.15, 0.26, 0.30, 0.03, "car_interior", at=(0.30, 0, 0.56), levels=1)
    m.add(M.soft_box(0.42, 0.22, 0.05, 0.02, "leather", at=(-0.02, 0, 0.725), levels=1))             # 팔걸이 덮개
    m.add(M.box(0.50, 0.20, 0.006, "car_gloss_black", at=(0.50, 0, 0.713)))
    for dx in (0.34, 0.46):                                # 컵홀더
        m.add(M.tube(0.042, 0.036, 0.008, "car_chrome", seg=20, at=(dx, 0.04, 0.718)))
    m.add(M.sphere(0.032, "glass", seg=16, rings=10, at=(0.62, -0.03, 0.735)))                       # 크리스털 변속 다이얼
    m.add(M.cyl(0.040, 0.012, "car_chrome", seg=20, at=(0.62, -0.03, 0.719)))
    m.add(M.cyl(0.028, 0.014, "aluminum", seg=20, at=(0.72, 0.04, 0.722)))
    return m


def fem_core():
    """FEM 안쪽의 냉각 모듈과 범퍼 빔."""
    m = M.box(0.07, 1.30, 0.50, "aluminum", 0.01, at=(2.26, 0, 0.66))
    m.add(M.box(0.10, 1.70, 0.12, "steel_dark", 0.02, at=(2.36, 0, 0.52)))
    m.add(M.box(0.05, 1.50, 0.05, "plastic_black", at=(2.26, 0, 0.94)))
    return m


def vehicle_assets():
    verts, polys, tags = _split(2)
    sk = Skin(verts)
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
    body.add(body_trim(sk))
    # 실내 바닥. 뒤 구동 모듈 위는 한 단 높고, 앞 구동 모듈 위(후드 밑)는 비어 있다.
    floors = [M.box(X_FLOOR[1] - X_FLOOR[0], 1.56, 0.02, "car_paint", at=((X_FLOOR[0] + X_FLOOR[1]) / 2, 0, 0.385)),
              M.box(X_FLOOR[0] + 2.1, 1.20, 0.02, "car_paint", at=((X_FLOOR[0] - 2.1) / 2, 0, Z_REAR_FLOOR)),
              M.box(0.02, 1.20, Z_REAR_FLOOR - 0.385, "car_paint", at=(X_FLOOR[0], 0, (Z_REAR_FLOOR + 0.385) / 2))]
    for f in floors:
        body.add(f)
    a = emit("body", body, hull_cell=(0.4, 0.45, 0.35), skin=(is_body, 0.035))
    for f in floors[:2]:
        a.parts[0].hulls.append(hull_of(f.v))

    for end, x0, x1 in (("f", *X_DOOR_F), ("r", *X_DOOR_R)):
        for side, sy in (("l", 1), ("r", -1)):
            key = f"door_{end}{side}"
            pick = lambda t, key=key: t.split("#")[0].split(":")[0] == key
            panel = _panel(verts, polys, tags, lambda t: pick(t) and ":glass" not in t, 0.10,
                           lambda t: "car_interior" if "#in" in t else "car_paint")
            glass = _panel(verts, polys, tags, lambda t: pick(t) and ":glass" in t, 0.008, lambda t: "glass_dark")
            panel.add(glass)
            panel.add(door_trim(sk, end, sy, x0, x1))
            emit(key, panel, origin=((x0 + x1) / 2, sy * 0.95, 0.75), hull_cell=(0.6, 0.4, 0.5), skin=(pick, 0.10))

    for key, mat, th in (("windshield", "glass_dark", 0.008), ("glass_rear", "glass_dark", 0.008),
                         ("glass_qtr", "glass_dark", 0.008)):
        pick = lambda t, key=key: t.split("#")[0] == key
        emit(key, _panel(verts, polys, tags, pick, th, lambda t, mat=mat: mat), skin=(pick, th))
    for key in ("bumper_f", "bumper_r"):
        pick = lambda t, key=key: t.split("#")[0] == key
        bm = _panel(verts, polys, tags, pick, 0.03, lambda t: "car_paint")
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
        ("headliner", M.slab(2.55, TK.HEADLINER["width"], TK.HEADLINER["t"], 0.12, "headliner", at=(-0.935, 0, TK.HEADLINER["z"]))),
        ("console", console()),
    ]
    for name, m in simple:
        a = emit(name, m, hull_cell=(4.0, 2.0, 1.0))
        if name == "console":
            a.parts[0].hulls = [hull_of(M.box(1.15, 0.26, 0.34, at=(0.30, 0, 0.58)).v)]

    for a, name in ((crashpad(), "crashpad"), (steering(), "steering"), (chassis(), "chassis")):
        out.append(a)
        comps.append(dict(name=name, asset=a.name, pos=[0, 0, 0], rpy=[0, 0, 0]))
    for a in (seat("front"), seat("second"), seat("third"), wheel()):
        out.append(a)
    for name, kind, x, y in (("seat_fl", "front", 0.22, 0.43), ("seat_fr", "front", 0.22, -0.43),
                             ("seat_2l", "second", -0.78, 0.44), ("seat_2r", "second", -0.78, -0.44),
                             ("seat_3", "third", -1.78, 0.0)):
        comps.append(dict(name=name, asset=f"gv90_seat_{kind}", pos=[x, y, 0.42 if kind != "third" else Z_REAR_FLOOR + 0.035],
                          rpy=[0, 0, 0]))
    for name, x, y in (("wheel_fl", XC, P.TRACK_W / 2), ("wheel_fr", XC, -P.TRACK_W / 2),
                       ("wheel_rl", -XC, P.TRACK_W / 2), ("wheel_rr", -XC, -P.TRACK_W / 2)):
        comps.append(dict(name=name, asset="gv90_wheel", pos=[x, y, P.WHEEL_R], rpy=[0, 0, 0 if y > 0 else 180]))

    car = Asset("gv90", kind="vehicle", components=comps,
                dims=dict(length=P.CAR_NOSE - P.CAR_TAIL, width=2 * P.CAR_HALF_W, height=P.CAR_H,
                          wheelbase=P.WHEELBASE))
    out.append(car)
    return out


_CACHE = []


def assets():
    if not _CACHE:
        _CACHE.extend(vehicle_assets())
    return _CACHE
