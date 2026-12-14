"""로봇이 부품을 집는 거치대. 원점은 바닥이고 축 방향은 놓인 부품의 좌표축과 같다.

부품이 놓이는 자세는 layout/tasks.py 의 stage 변환에서 나온다. 여기 치수는 그 값에 맞춘 것이다.
"""
import numpy as np

import a_vehicle
import kit as K
import mesh as M
import plant as P
import tasks as TK
from asset import Asset

FRAME, DARK, PAD = "paint_blue", "steel_dark", "rubber"


def _part_mesh(name):
    return next(a for a in a_vehicle.assets() if a.name == name).parts[0].mesh


def _frame(p, x0, x1, y0, y1, t=0.06, mat=FRAME):
    """바닥 틀."""
    for y in (y0, y1):
        p.add(K.box(x1 - x0, t, t, mat, at=((x0 + x1) / 2, y, t / 2)))
    for x in (x0, x1):
        p.add(K.box(t, y1 - y0 - t, t, mat, at=(x, (y0 + y1) / 2, t / 2)))


def stand_glass(name, key, part):
    """유리를 차에 붙을 때의 기울기 그대로 받치는 거치대. 유리 중심은 원점 위 1.40 m."""
    g = TK.GLASS[key]
    center, n, up = (np.asarray(g[k], float) for k in ("center", "n", "up"))
    side = np.cross(n, up)
    c0 = np.array([0.0, 0.0, 1.40])
    v = _part_mesh(part).v - center
    u, w, d = v @ up, v @ side, v @ n
    rot = np.column_stack([up, side, n])
    to_world = M.xform(c0, rot)
    back = float(d.min()) - 0.07

    def put(m):
        return m.transform(to_world)

    a = Asset(name)
    p = a.part()
    u0, u1 = float(u.min()), float(u.max())
    ys = 0.32
    for sy in (-ys, ys):
        p.add(put(K.box(u1 - u0 + 0.10, 0.05, 0.05, FRAME, at=((u0 + u1) / 2, sy, back))))
        for uu in (u0 + 0.28 * (u1 - u0), u0 + 0.78 * (u1 - u0)):
            near = d[(np.abs(u - uu) < 0.14) & (np.abs(w - sy) < 0.14)]
            top = float(near.min()) - 0.004
            p.add(put(K.cyl(0.04, top - back - 0.025, PAD, seg=14, at=(uu, sy, (top + back + 0.025) / 2))), hull=False)
        low = d[(u < u0 + 0.10) & (np.abs(w - sy) < 0.2)]
        p.add(put(K.box(0.03, 0.10, float(low.max()) + 0.03 - back, DARK,
                        at=(u0 - 0.02, sy, (float(low.max()) + 0.03 + back) / 2))))          # 아랫변 턱
    p.add(put(K.box(0.05, 2 * ys, 0.05, FRAME, at=((u0 + u1) / 2, 0, back))), hull=False)
    feet = []
    for uu in (u0 - 0.02, u1 + 0.02):
        for sy in (-ys, ys):
            q = c0 + rot @ np.array([uu, sy, back - 0.025])
            feet.append(q)
            p.add(K.box(0.05, 0.05, q[2], FRAME, at=(q[0], q[1], q[2] / 2)))
    xs = [q[0] for q in feet]
    _frame(p, min(xs) - 0.12, max(xs) + 0.12, -ys - 0.25, ys + 0.25)
    return a


def feeder_headliner():
    """헤드라이닝 공급대. 패널 양 옆만 받쳐 두어 로봇 받침판이 하류(+X) 쪽에서 밑으로 들어온다."""
    a = Asset("feeder_headliner")
    p = a.part()
    hw = TK.HEADLINER["width"] / 2
    z = P.Z_TRIM - 0.10 + TK.HEADLINER["z"] - TK.HEADLINER["t"] / 2          # 놓인 패널 밑면
    for sy in (-1, 1):
        p.add(K.box(2.62, 0.11, 0.03, "aluminum", at=(0, sy * (hw - 0.035), z - 0.016)))        # 받침 레일
        p.add(K.box(2.20, 0.03, 0.09, "aluminum", at=(-0.21, sy * (hw + 0.035), z + 0.014)))    # 옆 가이드
        for sx in (-1.15, 1.15):
            p.add(K.box(0.08, 0.08, z - 0.03, FRAME, 0.008, at=(sx, sy * (hw + 0.10), (z - 0.03) / 2)))
        p.add(K.box(2.38, 0.06, 0.06, FRAME, at=(0, sy * (hw + 0.10), 0.25)), hull=False)
    p.add(K.box(0.04, 2 * hw + 0.10, 0.08, "aluminum", at=(-1.31, 0, z + 0.01)))                # 상류 끝 스토퍼
    p.add(K.box(0.06, 2 * hw + 0.26, 0.06, FRAME, at=(-1.15, 0, 0.25)), hull=False)
    # 아래는 적재 리프트와 패널 더미
    p.add(K.box(2.6, 2 * hw + 0.04, 0.14, DARK, 0.01, at=(0, 0, 0.07)))
    for sx in (-0.7, 0.7):
        for sy in (-0.35, 0.35):
            p.add(K.box(0.9, 0.05, 0.50, "steel", at=(sx, sy, 0.39)), hull=False)
    p.add(K.box(2.6, 2 * hw + 0.04, 0.05, DARK, 0.01, at=(0, 0, 0.665)))
    for k in range(16):
        p.add(M.slab(2.55, 2 * hw, 0.02, 0.12, "headliner", at=(0, 0, 0.71 + k * 0.04)), hull=False)
    p.hull_box(2.6, 2 * hw + 0.04, 1.34 - 0.14, at=(0, 0, (1.34 + 0.14) / 2))
    return a


def stand_crashpad():
    """크래시패드 거치대. 패드 밑면은 원점 위 1.15 m. 그리퍼 받침이 드나드는 -X 쪽은 비운다."""
    a = Asset("stand_crashpad")
    p = a.part()
    z = P.Z_TRIM + 0.80
    _frame(p, -0.25, 0.33, -0.85, 0.85)
    p.add(K.box(0.06, 1.64, 0.06, FRAME, at=(0.12, 0, 0.60)), hull=False)
    for y in (-0.75, 0.0, 0.75):
        p.add(K.box(0.06, 0.06, z - 0.03, FRAME, 0.006, at=(0.12, y, (z - 0.03) / 2)))
        p.add(K.box(0.20, 0.08, 0.03, PAD, at=(0.12, y, z - 0.017)))
        p.add(K.box(0.03, 0.08, 0.10, DARK, at=(0.245, y, z + 0.02)))                           # 앞 턱
    return a


def stand_fem():
    """FEM 거치대. 냉각 모듈 밑변을 받치고 뒤에서 기댄다. +X 가 차량 전방(라인 바깥)이다.
    그리퍼 포크가 지나는 바깥쪽(|y| 0.5 부근)은 비운다."""
    a = Asset("stand_fem")
    p = a.part()
    z = P.Z_CH_LOW + 0.41                                  # 냉각 모듈 밑면
    xm = 2.26 - 2.38
    _frame(p, xm - 0.30, xm + 0.30, -0.42, 0.42)
    for y in (-0.25, 0.25):
        p.add(K.box(0.06, 0.06, z - 0.03, FRAME, 0.006, at=(xm, y, (z - 0.03) / 2)))
        p.add(K.box(0.16, 0.10, 0.03, PAD, at=(xm, y, z - 0.017)))
        p.add(K.box(0.04, 0.06, 0.52, FRAME, at=(xm - 0.085, y, z + 0.23)))                     # 등받이
        p.add(K.box(0.03, 0.10, 0.06, DARK, at=(xm + 0.065, y, z + 0.015)), hull=False)
    p.add(K.box(0.06, 0.56, 0.06, FRAME, at=(xm, 0, 0.5)), hull=False)
    return a


def conveyor_wheel():
    """휠 공급 컨베이어. 원점은 로봇이 집는 휠 중심의 바닥. 휠 밑면 높이는 행거의 낮은 높이와 같다."""
    a = Asset("conveyor_wheel")
    p = a.part()
    top = P.Z_CH_LOW - 0.006
    for sy in (-0.24, 0.24):
        p.add(K.box(1.4, 0.04, 0.12, "aluminum", at=(0, sy, top - 0.05)))
        for sx in (-0.6, 0.6):
            p.add(K.box(0.05, 0.05, top - 0.11, FRAME, at=(sx, sy, (top - 0.11) / 2)))
        p.add(K.box(1.2, 0.04, 0.04, FRAME, at=(0, sy, 0.15)), hull=False)
    for k in range(12):
        p.add(K.cyl(0.03, 0.44, "galvanized", seg=10, axis="y", at=(-0.66 + k * 0.12, 0, top - 0.03)), hull=False)
    p.hull_box(1.4, 0.44, 0.06, at=(0, 0, top - 0.03))
    for sx in (-0.30, 0.30):                                # 휠을 세워 두는 쐐기
        p.add(K.box(0.06, 0.40, 0.06, PAD, at=(sx, 0, top + 0.03)))
    p.add(K.box(0.24, 0.16, 0.20, "paint_grey", 0.02, at=(-0.5, 0.34, 0.30)))                   # 구동 모터
    return a


def stand_seat():
    """시트 거치대. 시트 원점이 원점 위 0.50 m 에 온다."""
    a = Asset("stand_seat")
    p = a.part()
    p.add(M.slab(0.66, 0.56, 0.03, 0.05, DARK, at=(0, 0, 0.015)))
    p.add(K.box(0.22, 0.22, 0.445, FRAME, 0.01, at=(0, 0, 0.2475)))
    p.add(M.slab(0.52, 0.50, 0.04, 0.03, "steel", at=(0, 0, 0.49)))
    p.add(K.box(0.48, 0.46, 0.006, PAD, at=(0, 0, 0.513)), hull=False)
    return a


def assets():
    return [stand_glass("stand_glass_f", "front", "gv90_windshield"),
            stand_glass("stand_glass_r", "rear", "gv90_glass_rear"),
            feeder_headliner(), stand_crashpad(), stand_fem(), conveyor_wheel(), stand_seat()]
