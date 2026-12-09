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
X_COWL, X_ROOF_F, X_ROOF_R, X_GLASS_R = 1.265, 0.42, -2.32, -2.64

XS = [P.CAR_NOSE, 2.47, 2.30, XC + R_ARCH, 1.98, 1.80, XC, 1.445, X_COWL, XC - R_ARCH, 1.05, 0.75, X_ROOF_F, 0.15,
      -0.04, -0.10, -0.16, -0.45, -0.80, -1.06, -XC + R_ARCH, -1.265, -1.445, -XC, -1.80, -1.98, -XC - R_ARCH,
      X_ROOF_R, -2.50, X_GLASS_R, P.CAR_TAIL]
GLASS_F = (-0.04, 1.05)       # 도어 유리 범위. 나머지는 필러
GLASS_R = (-1.06, -0.16)
GLASS_Q = (-1.98, -1.265)


def _tab(x, pts):
    xs, ys = zip(*pts)
    return float(np.interp(x, xs, ys))


TOP = [(-2.7425, 1.08), (-2.64, 1.20), (-2.50, 1.46), (-2.32, 1.70), (-1.98, 1.775), (-0.30, 1.815), (0.42, 1.75),
       (1.265, 1.20), (2.30, 1.12), (2.47, 1.06), (2.5425, 0.97)]
W_EDGE = [(-2.7425, 0.82), (-2.64, 0.76), (-2.32, 0.71), (-0.30, 0.71), (0.42, 0.69), (1.265, 0.85), (2.30, 0.86),
          (2.47, 0.82), (2.5425, 0.76)]
BELT = [(-2.7425, 1.02), (-2.64, 1.17), (-1.14, 1.21), (1.05, 1.17), (1.265, 1.13), (2.30, 1.04), (2.47, 0.98),
        (2.5425, 0.88)]
W_BELT = [(-2.7425, 0.90), (-2.64, 0.93), (-2.10, 0.985), (1.05, 0.995), (1.265, 0.96), (2.30, 0.93), (2.47, 0.89),
          (2.5425, 0.83)]
W_MAX = [(-2.7425, 0.93), (-2.50, 0.97), (-2.10, 1.005), (-1.14, 1.015), (1.05, 1.015), (2.10, 0.995), (2.30, 0.96),
         (2.47, 0.93), (2.5425, 0.87)]
Z_MID = [(-2.7425, 0.64), (-2.50, 0.72), (2.30, 0.72), (2.5425, 0.62)]
Z_SILL = [(-2.7425, 0.36), (-2.50, 0.30), (-1.14, 0.24), (1.14, 0.24), (2.30, 0.30), (2.5425, 0.36)]
Z_FLOOR = [(-2.7425, 0.38), (-2.30, 0.36), (2.20, 0.36), (2.5425, 0.38)]


def _ring(x):
    """x 위치 단면의 고리 점 16개. 순서: 바닥 중앙, 좌측 아래에서 위로, 지붕 중앙, 우측 위에서 아래로."""
    top = _tab(x, TOP)
    crown = 0.05 if x > X_COWL else 0.09
    if X_ROOF_F < x <= X_COWL or x < X_ROOF_R:
        crown = 0.05
    we, wm = _tab(x, W_EDGE), _tab(x, W_MAX)
    zs, zf = _tab(x, Z_SILL), _tab(x, Z_FLOOR)
    half = [
        (0.0, zf),
        (0.50, zf),
        (0.80, zf),
        (wm - 0.03, zs),
        (wm, _tab(x, Z_MID)),
        (_tab(x, W_BELT), _tab(x, BELT)),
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
            half[4] = (wm, max(half[4][1], za + 0.08))
    if x > 2.40 or x < -2.60:                              # 앞뒤 끝은 바닥을 좁힌다
        half[1] = (0.35, zf)
        half[2] = (0.60, zf)
    left = [(x, y, z) for y, z in half]
    right = [(x, -y, z) for y, z in half[1:-1]][::-1]
    return left + right


def _seg_type(j):
    return j if j < 8 else 15 - j


def _tag(xm, t, side):
    """단면 사이 면의 부품 태그. t: 0~1 바닥, 2 로커 밑, 3 아랫 옆면, 4 윗 옆면, 5 창, 6~7 윗면."""
    if t in (3, 4, 5):
        if X_DOOR_F[1] < xm < X_DOOR_F[0]:
            return f"door_f{side}" + (":glass" if t == 5 and GLASS_F[0] < xm < GLASS_F[1] else "")
        if X_DOOR_R[1] < xm < X_DOOR_R[0]:
            return f"door_r{side}" + (":glass" if t == 5 and GLASS_R[0] < xm < GLASS_R[1] else "")
    if t == 5 and GLASS_Q[0] < xm < GLASS_Q[1]:
        return "glass_qtr"
    if t == 7:                                             # 바깥쪽 띠(t=6)는 필러로 남긴다
        if X_ROOF_F < xm < X_COWL:
            return "windshield"
        if X_GLASS_R < xm < X_ROOF_R:
            return "glass_rear"
        if t == 7 and -1.80 < xm < 0.15:
            return "body:roofglass"
    if xm > XC + R_ARCH and t <= 3:
        return "bumper_f"
    if xm < -XC - R_ARCH and t <= 3:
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
    for x in XS:
        verts += _ring(x)
    for i in range(len(XS) - 1):
        xm = (XS[i] + XS[i + 1]) / 2
        for j in range(16):
            j2 = (j + 1) % 16
            polys.append((i * 16 + j, (i + 1) * 16 + j, (i + 1) * 16 + j2, i * 16 + j2))
            tags.append(_tag(xm, _seg_type(j), "l" if j < 8 else "r"))
    for end, base in (("f", 0), ("r", (len(XS) - 1) * 16)):
        cap = [(0, 1, 15)] + [(k, k + 1, 15 - k, 16 - k) for k in range(1, 7)] + [(7, 8, 9)]
        cap_tags = ["bumper", "bumper", "bumper", "bumper", "face", "body", "body", "body"]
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
    return "car_paint"


def _lamps(m, kind):
    """앞뒤 램프 면에 발광 재질을 입힌다."""
    c = m.v[m.tri].mean(axis=1)
    mats = list(m.mat)
    for i, (x, y, z) in enumerate(c):
        if kind == "front" and x > 2.42 and abs(y) > 0.36 and (0.80 < z < 0.87 or 0.68 < z < 0.745):
            mats[i] = "lamp_white"
        if kind == "rear" and x < -2.66 and (0.93 < z < 1.02 or 0.74 < z < 0.83):
            mats[i] = "lamp_red"
    m.mat = mats
    return m


def wheel():
    """22인치 휠. 원점은 휠 중심, 차축은 Y."""
    r, w = P.WHEEL_R, 0.285
    a = Asset("gv90_wheel")
    p = a.part()
    tire = M.lathe([(0.285, -w / 2 + 0.02), (r - 0.035, -w / 2), (r, -w / 2 + 0.04), (r, w / 2 - 0.04),
                    (r - 0.035, w / 2), (0.285, w / 2 - 0.02)], seg=36, mat="rubber", crease=50, cap=False)
    rim = M.tube(0.287, 0.265, w - 0.03, "aluminum", seg=36)
    disc = M.lathe([(0.0, w / 2 - 0.07), (0.07, w / 2 - 0.05), (0.075, w / 2 - 0.03), (0.0, w / 2 - 0.03)], seg=20,
                   mat="aluminum", cap=False)
    spokes = M.Mesh()
    for k in range(10):
        s = M.box(0.215, 0.034, 0.03, "aluminum", 0.006, at=(0.17, 0, w / 2 - 0.045))
        spokes.add(s.turn(yaw=36.0 * k + (6 if k % 2 else -6)))
    for m in (tire, rim, disc, spokes):
        m.turn(roll=-90.0)                                 # 축을 Z 에서 Y 로
    p.add(tire, hull=False).add(rim, hull=False).add(disc, hull=False).add(spokes, hull=False)
    ring = [(r * math.cos(t), sy, r * math.sin(t)) for t in np.linspace(0, 2 * math.pi, 14, endpoint=False)
            for sy in (-w / 2, w / 2)]
    p.hull(ring)
    return a


def chassis():
    """배터리, 앞뒤 구동 모듈, 서스펜션을 한 번에 올리는 풀 섀시 모듈."""
    a = Asset("gv90_chassis")
    p = a.part()
    p.add(M.box(2.30, 1.56, 0.15, "battery_case", 0.02, at=(0, 0, 0.28)))
    for k in range(5):                                     # 배터리 하판 보강 리브
        p.add(M.box(0.06, 1.50, 0.012, "steel_dark", at=(-0.9 + 0.45 * k, 0, 0.199)), hull=False)
    p.add(M.box(0.16, 0.22, 0.07, "hv_orange", 0.01, at=(1.19, 0.3, 0.30)), hull=False)
    for xc, sign in ((XC, 1), (-XC, -1)):
        p.add(M.box(0.95, 1.10, 0.09, "steel_dark", 0.02, at=(xc, 0, 0.27)))                 # 서브프레임
        p.add(M.cyl(0.19, 0.44, "aluminum", seg=20, axis="y", at=(xc, 0, 0.44), bevel=0.02))   # 모터
        p.add(M.box(0.36, 0.40, 0.07, "aluminum", 0.02, at=(xc + sign * 0.02, 0, 0.645)))    # 인버터
        p.add(M.cyl(0.03, 1.56, "steel", seg=10, axis="y", at=(xc, 0, P.WHEEL_R)), hull=False)  # 구동축
        for sy in (1, -1):
            p.add(M.cyl(0.20, 0.03, "steel", seg=24, axis="y", at=(xc, sy * 0.70, P.WHEEL_R)), hull=False)
            p.add(M.cyl(0.085, 0.10, "steel_dark", seg=16, axis="y", at=(xc, sy * 0.76, P.WHEEL_R)), hull=False)
            p.add(M.box(0.10, 0.07, 0.18, "safety_red", 0.01, at=(xc + 0.16, sy * 0.70, P.WHEEL_R + 0.06)),
                  hull=False)                                                                   # 캘리퍼
            p.add(M.box(0.36, 0.30, 0.04, "steel_dark", 0.01, at=(xc, sy * 0.53, 0.30)), hull=False)  # 로어 암
            p.add(M.cyl(0.055, 0.42, "steel_dark", seg=12, at=(xc - sign * 0.02, sy * 0.665, 0.62)), hull=False)
            p.add(M.cyl(0.075, 0.16, "rubber", seg=14, at=(xc - sign * 0.02, sy * 0.665, 0.76)), hull=False)
            p.hull_box(0.42, 0.20, 0.66, at=(xc, sy * 0.72, 0.52))
    return a


def seat(kind):
    """시트. 원점은 바닥 중심, +X 가 앞. 3열은 바닥이 높아 등받이가 낮다."""
    width = {"front": 0.56, "second": 0.58, "third": 1.24}[kind]
    hb = 0.46 if kind == "third" else 0.66
    a = Asset(f"gv90_seat_{kind}")
    p = a.part()
    p.add(M.box(0.50, width * 0.86, 0.10, "plastic_black", 0.02, at=(0, 0, 0.07)))
    p.add(M.box(0.54, width, 0.15, "leather", 0.05, at=(0.02, 0, 0.21)))
    back = M.box(0.14, width, hb, "leather", 0.05).turn(pitch=-14.0).move(-0.27 + (0.66 - hb) * 0.12, 0, 0.23 + hb / 2)
    p.add(back)
    n_head = 3 if kind == "third" else 1
    for k in range(n_head):
        y = 0.0 if n_head == 1 else (k - 1) * 0.40
        p.add(M.box(0.11, 0.24, 0.18, "leather", 0.04).turn(pitch=-10.0).move(-0.37 + (0.66 - hb) * 0.2, y, 0.33 + hb))
    if kind != "third":
        for sy in (1, -1):
            p.add(M.box(0.34, 0.06, 0.07, "leather", 0.02, at=(-0.06, sy * (width / 2 + 0.01), 0.42)), hull=False)
    return a


def crashpad():
    """크래시패드. 원점은 차량 원점."""
    a = Asset("gv90_crashpad")
    p = a.part()
    secs = []
    for y in (-0.86, -0.5, 0.0, 0.5, 0.86):
        nose = 1.20 - 0.10 * (abs(y) / 0.86) ** 2
        secs.append([(nose, y, 0.86), (nose, y, 1.10), (nose - 0.22, y, 1.15), (nose - 0.36, y, 1.07),
                     (nose - 0.34, y, 0.90), (nose - 0.18, y, 0.80)])
    p.add(M.loft(secs, "car_interior", crease=50))
    p.add(M.box(0.02, 0.70, 0.14, "screen", 0.004).turn(pitch=-8).move(0.86, 0.14, 1.17), hull=False)
    p.add(M.box(0.30, 0.08, 0.05, "steel_dark", at=(1.02, 0.40, 0.86)), hull=False)      # 스티어링 컬럼 자리
    return a


def steering():
    a = Asset("gv90_steering")
    p = a.part()
    ring = [(0.185 * math.cos(t), 0.185 * math.sin(t), 0.0) for t in np.linspace(0, 2 * math.pi, 24, endpoint=False)]
    wheel_m = M.pipe(ring, 0.018, "plastic_black", seg=8, closed=True)
    wheel_m.add(M.cyl(0.06, 0.05, "plastic_black", seg=14, at=(0, 0, -0.02)))
    for ang in (0, 180, 270):
        wheel_m.add(M.box(0.14, 0.03, 0.02, "plastic_black", at=(0.11, 0, -0.01)).turn(yaw=ang))
    wheel_m.add(M.cyl(0.03, 0.22, "steel_dark", seg=10, at=(0, 0, -0.14)))
    wheel_m.turn(pitch=-68.0).move(0.72, 0.40, 1.02)
    p.add(wheel_m)
    return a


def fem_core():
    """FEM 안쪽의 냉각 모듈과 범퍼 빔."""
    m = M.box(0.07, 1.30, 0.50, "aluminum", 0.01, at=(2.26, 0, 0.66))
    m.add(M.box(0.10, 1.70, 0.12, "steel_dark", 0.02, at=(2.36, 0, 0.52)))
    m.add(M.box(0.05, 1.50, 0.05, "plastic_black", at=(2.26, 0, 0.94)))
    return m


def vehicle_assets():
    verts, polys, tags = _split(2)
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
    _lamps(body, "rear")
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
                           lambda t: "car_paint" if "#in" not in t else "car_interior")
            glass = _panel(verts, polys, tags, lambda t: pick(t) and ":glass" in t, 0.008, lambda t: "glass_dark")
            panel.add(glass)
            emit(key, panel, origin=((x0 + x1) / 2, sy * 0.95, 0.75), hull_cell=(0.6, 0.4, 0.5), skin=(pick, 0.10))

    for key, mat, th in (("windshield", "glass_dark", 0.008), ("glass_rear", "glass_dark", 0.008),
                         ("glass_qtr", "glass_dark", 0.008)):
        pick = lambda t, key=key: t.split("#")[0] == key
        emit(key, _panel(verts, polys, tags, pick, th, lambda t, mat=mat: mat), skin=(pick, th))
    for key in ("bumper_f", "bumper_r"):
        pick = lambda t, key=key: t.split("#")[0] == key
        emit(key, _panel(verts, polys, tags, pick, 0.03, lambda t: "car_paint"), skin=(pick, 0.03))
    pick = lambda t: t.split("#")[0] == "fem"
    fem = _panel(verts, polys, tags, pick, 0.03, lambda t: "car_trim")
    _lamps(fem, "front")
    fem.add(fem_core())
    emit("fem", fem, hull_cell=(0.6, 0.9, 0.6))

    simple = [
        ("carpet", M.box(X_FLOOR[1] - X_FLOOR[0] - 0.06, 1.50, 0.025, "fabric_grey",
                         at=((X_FLOOR[0] + X_FLOOR[1]) / 2, 0, 0.41))),
        ("headliner", M.slab(2.55, TK.HEADLINER["width"], TK.HEADLINER["t"], 0.12, "headliner", at=(-0.935, 0, TK.HEADLINER["z"]))),
        ("console", M.box(1.15, 0.26, 0.34, "car_interior", 0.04, at=(0.30, 0, 0.58))),
    ]
    for name, m in simple:
        emit(name, m, hull_cell=(4.0, 2.0, 1.0))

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
