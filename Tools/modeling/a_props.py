"""일반 설비, 검차 설비, 창고, 소방 설비. 원점은 바닥 중심이고 치수는 layout/facility.py 의 CATALOG 와 맞춘다.

벽에 붙는 것(경보기, 유도등, AED)은 +Y 가 벽 쪽이다.
"""
import math

import a_vehicle as V
import facility as F
import kit as K
import mesh as M
import plant as P
from asset import Asset

B = K.box
BLUE, GREY, DARK, YEL, RED = "paint_blue", "paint_grey", "steel_dark", "safety_yellow", "safety_red"


def _new(name):
    a = Asset(name)
    return a, a.part()


def _size(name):
    return F.CATALOG[name]


def _prism(poly, w, mat):
    """XZ 단면을 Y 방향 폭 w 로 민다. 가운데가 y=0."""
    return M.extrude(poly, w, mat).turn(roll=90.0).move(y=w / 2)


def _posts(p, lx, ly, h, t=0.05, mat=BLUE, hull=False):
    for sx in (-1, 1):
        for sy in (-1, 1):
            p.add(B(t, t, h, mat, at=(sx * (lx - t) / 2, sy * (ly - t) / 2, h / 2)), hull=hull)


# ---------------------------------------------------------------- 라인 사이드
def rack_flow():
    """중력식 플로 랙. +Y 가 꺼내는 쪽이라 선반이 그쪽으로 기운다."""
    lx, ly, lz = _size("rack_flow")
    a, p = _new("rack_flow")
    _posts(p, lx, ly, lz)
    for sy in (-1, 1):
        p.add(B(lx, 0.04, 0.04, BLUE, at=(0, sy * (ly - 0.04) / 2, lz - 0.02)), hull=False)
    for k, z in enumerate((0.42, 0.98, 1.54)):
        shelf = M.Mesh()
        shelf.add(B(lx - 0.10, ly - 0.02, 0.02, "galvanized"))
        for j in range(6):
            x = -lx / 2 + 0.25 + j * 0.38
            mat = ("plastic_blue", "plastic_yellow", "plastic_grey")[(j + k) % 3]
            shelf.add(B(0.33, 0.50, 0.20, mat, bevel=0.01, at=(x, 0.14, 0.11)))
            shelf.add(B(0.31, 0.48, 0.01, "plastic_black", at=(x, 0.14, 0.212)))
        p.add(shelf.turn(roll=-6.0).move(z=z), hull=False)
    p.hull_box(lx, ly, lz, at=(0, 0, lz / 2))
    return a


def workbench():
    lx, ly, lz = _size("workbench")
    a, p = _new("workbench")
    p.add(B(lx, ly, 0.04, "wood", bevel=0.005, at=(0, 0, lz - 0.02)), hull=False)
    _posts(p, lx - 0.06, ly - 0.06, lz - 0.04, mat=GREY)
    p.add(B(lx - 0.12, ly - 0.12, 0.02, "galvanized", at=(0, 0, 0.18)), hull=False)
    p.add(B(0.45, ly - 0.10, 0.34, GREY, at=(lx / 2 - 0.30, 0, lz - 0.22)), hull=False)       # 서랍
    for k in range(3):
        p.add(B(0.41, 0.006, 0.095, "paint_blue", 0.002, at=(lx / 2 - 0.30, ly / 2 - 0.048, lz - 0.11 - k * 0.11)), hull=False)
        p.add(B(0.30, 0.012, 0.012, "steel", at=(lx / 2 - 0.30, ly / 2 - 0.04, lz - 0.09 - k * 0.11)), hull=False)
    p.add(B(lx - 0.02, 0.012, 0.035, "steel_dark", at=(0, ly / 2 - 0.006, lz - 0.0575)), hull=False)        # 상판 테두리
    p.add(B(0.50, 0.34, 0.006, "rubber", at=(-lx / 4, 0, lz - 0.003)), hull=False)                            # 작업 매트
    for sx in (-1, 1):
        for sy in (-1, 1):
            p.add(K.foot(0.09, 0.008, at=(sx * (lx - 0.11) / 2, sy * (ly - 0.11) / 2, 0)), hull=False)
    p.hull_box(lx, ly, lz, at=(0, 0, lz / 2))
    return a


def cabinet_tool():
    lx, ly, lz = _size("cabinet_tool")
    a, p = _new("cabinet_tool")
    p.add(B(lx, ly, lz - 0.06, GREY, bevel=0.008, at=(0, 0, lz / 2 + 0.03)))
    p.add(B(lx - 0.06, ly - 0.06, 0.06, DARK, at=(0, 0, 0.03)), hull=False)
    for sx in (-1, 1):
        p.add(B(lx / 2 - 0.02, 0.006, lz - 0.14, BLUE, at=(sx * lx / 4, ly / 2 + 0.003, lz / 2 + 0.03)), hull=False)
        p.add(B(0.02, 0.025, 0.16, "steel", 0.005, at=(sx * 0.05, ly / 2 + 0.018, 1.05)), hull=False)
        for hz in (0.3, 1.0, lz - 0.25):
            p.add(M.cyl(0.008, 0.07, "steel", seg=8, at=(sx * (lx / 2 - 0.012), ly / 2 + 0.008, hz)), hull=False)
        for k in range(6):
            p.add(B(lx / 2 - 0.14, 0.004, 0.008, DARK, at=(sx * lx / 4, ly / 2 + 0.008, lz - 0.22 - k * 0.022)), hull=False)
    p.add(B(0.03, 0.012, 0.05, "steel", at=(0, ly / 2 + 0.012, 1.18)), hull=False)                            # 자물쇠
    p.add(B(0.18, 0.004, 0.06, "panel_white", at=(-lx / 4, ly / 2 + 0.008, lz - 0.12)), hull=False)
    return a


def robot_controller():
    """로봇 제어반. +Y 쪽이 문."""
    lx, ly, lz = _size("robot_controller")
    a, p = _new("robot_controller")
    p.add(B(lx, ly - 0.04, lz - 0.08, "paint_dark", bevel=0.008, at=(0, -0.02, lz / 2 + 0.04)))
    for sx in (-1, 1):
        p.add(B(0.06, ly - 0.14, 0.08, DARK, at=(sx * (lx / 2 - 0.05), -0.02, 0.04)), hull=False)
    p.add(B(lx - 0.06, 0.006, lz - 0.20, "paint_grey", at=(0, ly / 2 - 0.037, lz / 2 + 0.06)), hull=False)
    p.add(K.cyl(0.035, 0.03, RED, seg=12, axis="y", at=(0.17, ly / 2 - 0.02, lz - 0.22)), hull=False)     # 주 차단기
    p.add(B(0.22, 0.03, 0.16, "plastic_black", at=(-0.10, ly / 2 - 0.02, lz - 0.25)), hull=False)          # 티치 펜던트
    p.add(B(0.16, 0.004, 0.10, "screen", at=(-0.10, ly / 2 - 0.004, lz - 0.24)), hull=False)
    p.add(B(lx - 0.16, ly - 0.24, 0.04, "steel_dark", at=(0, -0.02, lz + 0.02)), hull=False)               # 팬 덮개
    for k in range(7):
        p.add(B(lx - 0.24, 0.004, 0.010, DARK, at=(0, ly / 2 - 0.032, 0.22 + k * 0.026)), hull=False)        # 환기구
        p.add(B(0.004, ly - 0.30, 0.010, DARK, at=(lx / 2 + 0.001, -0.02, lz - 0.2 - k * 0.026)), hull=False)
    p.add(B(0.024, 0.03, 0.14, "steel", 0.005, at=(lx / 2 - 0.08, ly / 2 - 0.022, lz * 0.5)), hull=False)    # 문 손잡이
    for hz in (0.3, lz - 0.2):
        p.add(M.cyl(0.009, 0.07, "steel", seg=8, at=(-lx / 2 + 0.035, ly / 2 - 0.03, hz)), hull=False)
    p.add(B(0.20, 0.004, 0.06, "panel_white", at=(0.12, ly / 2 - 0.032, lz - 0.38)), hull=False)             # 명판
    p.add(B(0.10, 0.004, 0.10, "safety_yellow", at=(-0.2, ly / 2 - 0.032, lz * 0.45)), hull=False)           # 전기 경고
    p.add(K.hose([(-0.10, ly / 2 - 0.02, lz - 0.33), (-0.14, ly / 2 - 0.0, lz - 0.55), (-0.2, ly / 2 - 0.02, 0.2)], 0.008,
                 "plastic_black"), hull=False)
    for dx in (-0.12, 0.0, 0.12):                           # 케이블 인입구
        p.add(M.cyl(0.022, 0.03, "plastic_black", seg=10, axis="y", at=(dx, -ly / 2 + 0.005, 0.20)), hull=False)
    return a


def andon_board():
    """천장 트러스에 매단 안돈. 원점은 판 밑변 중심, 화면은 양면."""
    lx, ly, lz = _size("andon_board")
    a, p = _new("andon_board")
    p.add(B(lx, ly, lz, "paint_dark", bevel=0.01, at=(0, 0, lz / 2)))
    for sy in (-1, 1):
        p.add(B(lx - 0.12, 0.004, lz - 0.12, "screen", at=(0, sy * (ly / 2 + 0.002), lz / 2)), hull=False)
        for k, mat in enumerate(("lamp_green", "lamp_amber", "lamp_red")):
            p.add(B(0.14, 0.006, 0.08, mat, at=(-lx / 2 + 0.22 + k * 0.20, sy * (ly / 2 + 0.005), lz - 0.14)), hull=False)
    rod = P.Z_TRUSS - F.Z_ANDON - lz
    for sx in (-1, 1):
        p.add(K.cyl(0.012, rod, "steel", seg=8, at=(sx * (lx / 2 - 0.15), 0, lz + rod / 2)))
    return a


def light_curtain_post():
    lx, ly, lz = _size("light_curtain_post")
    a, p = _new("light_curtain_post")
    p.add(B(lx, ly, lz, YEL, at=(0, 0, lz / 2)))
    p.add(B(0.20, 0.20, 0.012, DARK, at=(0, 0, 0.006)), hull=False)
    p.add(B(0.006, 0.03, lz - 0.5, "plastic_black", at=(lx / 2 + 0.003, 0, lz / 2 + 0.1)), hull=False)
    p.add(B(0.006, 0.03, lz - 0.5, "plastic_black", at=(-lx / 2 - 0.003, 0, lz / 2 + 0.1)), hull=False)
    p.add(K.cyl(0.03, 0.08, "lamp_amber", seg=10, at=(0, 0, lz + 0.04)), hull=False)
    p.add(K.foot(0.20, 0.012), hull=False)
    for k in range(3):                                     # 경고 띠
        p.add(B(lx + 0.004, ly + 0.004, 0.04, "plastic_black", at=(0, 0, 0.12 + k * 0.10)), hull=False)
    return a


def assist_arm():
    """작업 보조 암. 기둥 위에서 두 마디 팔이 접힌 채 선다."""
    lx, ly, lz = _size("assist_arm")
    a, p = _new("assist_arm")
    p.add(B(lx, ly, 0.03, DARK, at=(0, 0, 0.015)))
    p.add(K.cyl(0.09, lz - 0.33, YEL, seg=16, at=(0, 0, 0.03 + (lz - 0.33) / 2)))
    p.add(K.cyl(0.13, 0.16, DARK, seg=16, at=(0, 0, lz - 0.22)), hull=False)
    p.add(B(0.95, 0.12, 0.14, YEL, at=(0.42, 0, lz - 0.07)))
    p.add(K.cyl(0.08, 0.20, DARK, seg=12, at=(0.86, 0, lz - 0.17)), hull=False)
    p.add(B(0.80, 0.10, 0.12, YEL, at=(0.50, 0, lz - 0.33)))
    p.add(K.cyl(0.035, 0.55, "chrome", seg=10, at=(0.14, 0, lz - 0.66)))
    p.add(B(0.30, 0.20, 0.06, DARK, at=(0.14, 0, lz - 0.96)), hull=False)
    return a


def fill_station():
    """액체 주입기. 냉각수, 브레이크액, 워셔액을 넣는 호스가 +Y 쪽으로 나온다."""
    lx, ly, lz = _size("fill_station")
    a, p = _new("fill_station")
    p.add(B(lx, ly - 0.25, 1.9, "paint_white", bevel=0.01, at=(0, -0.125, 0.95)))
    p.add(B(0.5, 0.006, 0.32, "screen", at=(-0.35, ly / 2 - 0.247, 1.45)), hull=False)
    for k, mat in enumerate(("plastic_blue", "plastic_yellow", "paint_green")):
        x = 0.05 + k * 0.26
        p.add(K.cyl(0.09, 0.07, DARK, seg=14, axis="y", at=(x, ly / 2 - 0.21, 1.50)), hull=False)
        p.add(M.pipe([(x, ly / 2 - 0.18, 1.50), (x, ly / 2 - 0.08, 1.30), (x, ly / 2 - 0.06, 0.95),
                      (x, ly / 2 - 0.10, 0.75)], 0.014, mat, seg=6), hull=False)
        p.add(K.cyl(0.022, 0.14, "aluminum", seg=8, at=(x, ly / 2 - 0.10, 0.68)), hull=False)
    p.add(B(0.10, 0.10, lz - 1.9, GREY, at=(-lx / 2 + 0.15, -0.20, (lz + 1.9) / 2)))
    p.add(B(lx - 0.2, 0.08, 0.08, GREY, at=(-0.05, -0.20, lz - 0.04)))
    p.add(K.stack_light(at=(lx / 2 - 0.2, -0.20, lz)), hull=False)
    yf = ly / 2 - 0.25
    p.add(K.face(lx - 0.04, 1.0, y=yf, sign=1, z0=0.08, mat="paint_white", doors=3, label="panel_grey"), hull=False)
    p.add(B(lx - 0.04, 0.008, 0.02, DARK, at=(0, yf + 0.004, 1.14)), hull=False)
    for k in range(3):                                     # 압력계
        p.add(M.cyl(0.045, 0.02, "steel", seg=16, axis="y", at=(-0.48 + k * 0.13, yf + 0.01, 1.74)), hull=False)
        p.add(M.cyl(0.038, 0.022, "panel_white", seg=16, axis="y", at=(-0.48 + k * 0.13, yf + 0.011, 1.74)), hull=False)
    p.add(M.cyl(0.03, 0.03, "safety_red", seg=12, axis="y", at=(lx / 2 - 0.12, yf + 0.015, 1.74)), hull=False)
    p.add(B(lx, ly - 0.25, 0.08, DARK, at=(0, -0.125, 0.04)), hull=False)
    p.hull_box(lx, 0.20, 0.95, at=(0, ly / 2 - 0.125, 1.1))
    return a


def vision_gate():
    """도어 단차와 커넥터를 찍는 비전 게이트. 행거가 위로 지나가므로 양쪽 기둥만 선다."""
    lx, ly, lz = _size("vision_gate")
    a, p = _new("vision_gate")
    for sy in (-1, 1):
        y = sy * (ly / 2 - 0.15)
        p.add(B(lx, 0.30, 0.02, DARK, at=(0, y, 0.01)), hull=False)
        p.add(B(0.16, 0.16, lz, "paint_white", at=(0, y, lz / 2)))
        for z in (0.7, 1.2, 1.7):
            p.add(B(0.10, 0.14, 0.10, "plastic_black", at=(0, y - sy * 0.15, z)), hull=False)
            p.add(K.cyl(0.03, 0.05, "glass_dark", seg=10, axis="y", at=(0, y - sy * 0.24, z)), hull=False)
        p.add(B(0.05, 0.03, 1.5, "lamp_white", at=(0.11, y - sy * 0.07, 1.25)), hull=False)
        p.add(B(0.05, 0.03, 1.5, "lamp_white", at=(-0.11, y - sy * 0.07, 1.25)), hull=False)
        p.hull_box(0.30, 0.20, 1.3, at=(0, y - sy * 0.17, 1.2))
    return a


# ---------------------------------------------------------------- 섀시 서브 라인
def stand_battery():
    lx, ly, lz = _size("stand_battery")
    a, p = _new("stand_battery")
    _posts(p, lx - 0.2, ly - 0.2, lz - 0.08, t=0.08, mat=BLUE)
    for sy in (-1, 1):
        p.add(B(lx, 0.08, 0.08, BLUE, at=(0, sy * (ly - 0.28) / 2, lz - 0.04)), hull=False)
    for x in (-lx / 2 + 0.14, 0.0, lx / 2 - 0.14):
        p.add(B(0.08, ly - 0.28, 0.08, BLUE, at=(x, 0, lz - 0.04)), hull=False)
    for sx in (-1, 1):
        for sy in (-1, 1):
            p.add(B(0.14, 0.10, 0.012, "rubber", at=(sx * (lx / 2 - 0.5), sy * (ly - 0.28) / 2, lz + 0.006)), hull=False)
    p.hull_box(lx, ly, lz, at=(0, 0, lz / 2))
    return a


def stand_pe_module():
    lx, ly, lz = _size("stand_pe_module")
    a, p = _new("stand_pe_module")
    _posts(p, lx - 0.1, ly - 0.1, lz - 0.06, t=0.06, mat=BLUE)
    for sy in (-1, 1):
        p.add(B(lx, 0.06, 0.06, BLUE, at=(0, sy * (ly - 0.16) / 2, lz - 0.03)), hull=False)
        p.add(B(lx - 0.2, 0.05, 0.05, BLUE, at=(0, sy * (ly - 0.16) / 2, 0.25)), hull=False)
    for sx in (-1, 1):
        p.add(B(0.06, ly - 0.16, 0.06, BLUE, at=(sx * (lx / 2 - 0.35), 0, lz - 0.03)), hull=False)
        p.add(B(0.20, 0.40, 0.012, "rubber", at=(sx * (lx / 2 - 0.35), 0, lz + 0.006)), hull=False)
    p.hull_box(lx, ly, lz, at=(0, 0, lz / 2))
    return a


def jib_crane():
    """지브 크레인. 붐은 +X 로 뻗는다. 위로 빈 행거가 돌아가므로 키를 그 밑으로 낮췄다."""
    lx, ly, lz = _size("jib_crane")
    reach = F.JIB_REACH
    a, p = _new("jib_crane")
    p.add(B(lx, ly, 0.03, DARK, at=(0, 0, 0.015)))
    p.add(K.cyl(0.11, lz - 0.03, YEL, seg=16, at=(0, 0, (lz + 0.03) / 2)))
    p.add(M.ibeam(reach, h=0.22, w=0.12, t=0.012, mat=YEL).move(x=reach / 2, z=lz - 0.30))
    p.add(M.pipe([(0.0, 0, lz - 0.02), (reach * 0.8, 0, lz - 0.19)], 0.012, "steel", seg=6), hull=False)
    xh = reach - 0.45
    p.add(B(0.26, 0.20, 0.20, DARK, at=(xh, 0, lz - 0.51)))
    p.add(K.cyl(0.006, 0.35, "steel", seg=6, at=(xh, 0, lz - 0.785)), hull=False)
    p.add(B(0.05, 0.03, 0.10, YEL, at=(xh, 0, lz - 1.01)), hull=False)
    return a


# ---------------------------------------------------------------- 검차 라인
def _pit(p, lx, ly, depth=0.30):
    """바닥에 묻힌 틀. 윗면이 바닥 높이다."""
    for sy in (-1, 1):
        p.add(B(lx, 0.06, depth, DARK, at=(0, sy * (ly - 0.06) / 2, -depth / 2)), hull=False)
    for sx in (-1, 1):
        p.add(B(0.06, ly, depth, DARK, at=(sx * (lx - 0.06) / 2, 0, -depth / 2)), hull=False)
    p.add(B(lx, ly, 0.02, "steel_dark", at=(0, 0, -depth + 0.01)), hull=False)
    p.hull_box(lx, ly, depth, at=(0, 0, -depth / 2))


def _deck(p, lx, ly, holes, depth=0.30):
    """구덩이 위 덮개판. holes 의 (x0, x1, y0, y1) 자리만 비운다."""
    xs = sorted({-lx / 2, lx / 2} | {v for h in holes for v in h[:2]})
    ys = sorted({-ly / 2, ly / 2} | {v for h in holes for v in h[2:]})
    for x0, x1 in zip(xs, xs[1:]):
        for y0, y1 in zip(ys, ys[1:]):
            cx, cy = (x0 + x1) / 2, (y0 + y1) / 2
            if any(h[0] < cx < h[1] and h[2] < cy < h[3] for h in holes):
                continue
            p.add(B(x1 - x0, y1 - y0, 0.012, "galvanized", at=(cx, cy, -0.006)), hull=False)


def _wheel_spots():
    return [(sx * V.XC, sy * (P.TRACK_F if sx > 0 else P.TRACK_R) / 2) for sx in (-1, 1) for sy in (-1, 1)]


def _console(p, x, y):
    p.add(B(0.10, 0.10, 1.0, GREY, at=(x, y, 0.5)))
    p.add(B(0.45, 0.08, 0.32, "paint_dark", at=(x, y, 1.16)))
    p.add(B(0.38, 0.004, 0.25, "screen", at=(x, y - 0.042, 1.16)), hull=False)


def ok_alignment_rig():
    """휠 얼라인먼트. 바퀴 자리에 뜬 판이 있고 양옆 기둥의 센서가 휠을 본다."""
    lx, ly, _ = _size("ok_alignment_rig")
    a, p = _new("ok_alignment_rig")
    _pit(p, lx, ly)
    holes = [(x - 0.42, x + 0.42, y - 0.30, y + 0.30) for x, y in _wheel_spots()]
    _deck(p, lx, ly, holes)
    for x, y in _wheel_spots():
        p.add(K.cyl(0.26, 0.012, "aluminum", seg=20, at=(x, y, -0.006)), hull=False)
        p.add(B(0.80, 0.56, 0.20, DARK, at=(x, y, -0.13)), hull=False)
        sy = 1 if y > 0 else -1
        p.add(B(0.16, 0.16, 0.86, "paint_white", at=(x, sy * (ly / 2 - 0.12), 0.43)))
        p.add(B(0.22, 0.06, 0.30, "plastic_black", at=(x, sy * (ly / 2 - 0.22), 0.42)))
        p.add(B(0.16, 0.004, 0.20, "glass_dark", at=(x, sy * (ly / 2 - 0.252), 0.42)), hull=False)
    _console(p, -lx / 2 + 0.3, ly / 2 - 0.12)
    return a


def ok_adas_frame():
    """ADAS 보정 타깃. 차가 밑으로 지나가게 타깃을 문형 틀에 매달았다."""
    lx, ly, lz = _size("ok_adas_frame")
    a, p = _new("ok_adas_frame")
    for sy in (-1, 1):
        y = sy * (ly / 2 - 0.10)
        p.add(B(0.50, 0.30, 0.02, DARK, at=(0, y, 0.01)), hull=False)
        p.add(B(0.16, 0.16, lz, "paint_white", at=(0, y, lz / 2)))
    p.add(B(0.20, ly, 0.20, "paint_white", at=(0, 0, lz - 0.10)))
    for y, w in ((0.0, 1.6), (-1.75, 1.0), (1.75, 1.0)):
        p.add(B(0.04, w, 0.90, "paint_white", at=(0.10, y, lz - 0.20 - 0.50)))
        for i in range(4):
            for j in range(3):
                if (i + j) % 2 == 0:
                    p.add(B(0.004, w / 4, 0.25, "plastic_black",
                            at=(0.122, y - w / 2 + (i + 0.5) * w / 4, lz - 0.30 - (j + 0.5) * 0.25)), hull=False)
    return a


def _roller_bed(name, drum_r, covered):
    lx, ly, _ = _size(name)
    a, p = _new(name)
    _pit(p, lx, ly, depth=0.60)
    holes = [(x - 0.45, x + 0.45, y - 0.40, y + 0.40) for x, y in _wheel_spots()]
    _deck(p, lx, ly, holes, depth=0.60)
    for x, y in _wheel_spots():
        for dx in ((-0.24, 0.24) if not covered else (0.0,)):
            r = drum_r if covered else 0.12
            p.add(K.cyl(r, 0.74, "steel", seg=20 if covered else 14, axis="y", at=(x + dx, y, -r - 0.004)), hull=False)
    sy = 1
    _console(p, -lx / 2 + 0.3, sy * (ly / 2 - 0.12))
    return a


def ok_roll_brake():
    """롤 앤 브레이크. 바퀴마다 두 개씩 묻힌 롤러 위에서 구동과 제동을 본다."""
    return _roller_bed("ok_roll_brake", 0.12, False)


def ok_bsr_drum():
    """BSR 드럼. 요철이 붙은 큰 드럼으로 잡소리를 낸다."""
    return _roller_bed("ok_bsr_drum", 0.28, True)


def _tunnel_frame(p, lx, ly, lz, n, mat, t=0.10):
    """문형 틀을 X 방향으로 n 개 세우고 위를 잇는다."""
    for k in range(n):
        x = -lx / 2 + t / 2 + k * (lx - t) / (n - 1)
        for sy in (-1, 1):
            p.add(B(t, t, lz, mat, at=(x, sy * (ly - t) / 2, lz / 2)))
        p.add(B(t, ly, t, mat, at=(x, 0, lz - t / 2)))
    for sy in (-1, 1):
        p.add(B(lx, t, t, mat, at=(0, sy * (ly - t) / 2, lz - t / 2)), hull=False)


def ok_wind_booth():
    """수밀 검사 부스. 양 끝이 뚫린 방 안에서 노즐 틀이 물을 뿌린다."""
    lx, ly, lz = _size("ok_wind_booth")
    a, p = _new("ok_wind_booth")
    t, door_w, door_h = 0.10, 3.6, 2.9
    for sy in (-1, 1):
        p.add(B(lx, t, 1.0, "panel_grey", at=(0, sy * (ly - t) / 2, 0.5)))
        p.add(B(lx, 0.02, 1.6, "glass", at=(0, sy * (ly - t) / 2, 1.8)), hull=False)
        p.add(B(lx, t, lz - 2.6, "panel_grey", at=(0, sy * (ly - t) / 2, (lz + 2.6) / 2)))
        p.hull_box(lx, t, 1.6, at=(0, sy * (ly - t) / 2, 1.8))
    p.add(B(lx, ly, t, "panel_white", at=(0, 0, lz - t / 2)))
    for sx in (-1, 1):
        x = sx * (lx - t) / 2
        for sy in (-1, 1):
            w = (ly - door_w) / 2
            p.add(B(t, w, lz - t, "panel_grey", at=(x, sy * (door_w / 2 + w / 2), (lz - t) / 2)))
        p.add(B(t, door_w, lz - t - door_h, "panel_grey", at=(x, 0, (lz - t + door_h) / 2)))
        p.add(B(0.02, door_w, 0.10, YEL, at=(x + sx * 0.06, 0, door_h + 0.05)), hull=False)
    for k in range(6):                                     # 노즐 틀
        x = -lx / 2 + 1.5 + k * (lx - 3.0) / 5
        path = [(x, -2.1, 0.25), (x, -2.1, 2.5), (x, -1.5, 2.95), (x, 1.5, 2.95), (x, 2.1, 2.5), (x, 2.1, 0.25)]
        p.add(M.pipe(path, 0.025, "galvanized", seg=8), hull=False)
        p.hull_box(0.06, 0.06, 2.4, at=(x, -2.1, 1.35))
        p.hull_box(0.06, 0.06, 2.4, at=(x, 2.1, 1.35))
        p.hull_box(0.06, 3.2, 0.06, at=(x, 0, 2.95))
    for sy in (-1, 1):                                     # 배수 홈 덮개
        p.add(B(lx - 0.6, 0.30, 0.008, "galvanized", at=(0, sy * 1.6, 0.004)), hull=False)
    return a


def ok_vision_tunnel():
    """외관 비전 터널. 문형 틀마다 카메라와 조명이 달렸다."""
    lx, ly, lz = _size("ok_vision_tunnel")
    a, p = _new("ok_vision_tunnel")
    _tunnel_frame(p, lx, ly, lz, 5, "paint_dark")
    for k in range(5):
        x = -lx / 2 + 0.05 + k * (lx - 0.10) / 4
        for sy in (-1, 1):
            for z in (0.6, 1.2, 1.8):
                p.add(B(0.10, 0.12, 0.10, "plastic_black", at=(x, sy * (ly / 2 - 0.16), z)), hull=False)
            p.add(B(0.05, 0.04, 2.2, "lamp_white", at=(x + 0.08, sy * (ly / 2 - 0.12), 1.4)), hull=False)
        for y in (-1.0, 0.0, 1.0):
            p.add(B(0.10, 0.12, 0.10, "plastic_black", at=(x, y, lz - 0.15)), hull=False)
    return a


def ok_light_tunnel():
    """최종 외관 검사 조명 터널. 작업자가 차 옆을 걸으며 본다."""
    lx, ly, lz = _size("ok_light_tunnel")
    a, p = _new("ok_light_tunnel")
    _tunnel_frame(p, lx, ly, lz, 7, "paint_white")
    for k in range(6):
        x = -lx / 2 + 1.0 + k * (lx - 2.0) / 5
        for sy in (-1, 1):
            for z in (0.5, 1.2, 1.9, 2.6):
                p.add(B(1.6, 0.04, 0.10, "lamp_white", at=(x, sy * (ly / 2 - 0.13), z)), hull=False)
        for y in (-1.8, -0.6, 0.6, 1.8):
            p.add(B(1.6, 0.10, 0.04, "lamp_white", at=(x, y, lz - 0.13)), hull=False)
    return a


# ---------------------------------------------------------------- 창고와 물류
def asrs_rack():
    lx, ly, lz = _size("asrs_rack")
    a, p = _new("asrs_rack")
    n = int(round(lx / 3.0))
    levels = [0.25 + k * 0.82 for k in range(6)]
    for i in range(n + 1):
        x = -lx / 2 + 0.04 + i * (lx - 0.08) / n
        for sy in (-1, 1):
            p.add(B(0.08, 0.08, lz, BLUE, at=(x, sy * (ly - 0.08) / 2, lz / 2)), hull=False)
        p.add(B(0.04, ly - 0.16, 0.04, BLUE, at=(x, 0, lz - 0.02)), hull=False)
    for z in levels:
        for sy in (-1, 1):
            p.add(B(lx, 0.05, 0.10, "safety_orange", at=(0, sy * (ly - 0.05) / 2, z)), hull=False)
    for i in range(n):
        for k, z in enumerate(levels):
            for j in range(2):
                if (i * 7 + k * 3 + j) % 5 == 0:
                    continue
                x = -lx / 2 + (i + 0.27 + 0.46 * j) * lx / n
                mat = ("plastic_blue", "cardboard", "plastic_grey")[(i + k + j) % 3]
                p.add(B(1.10, ly - 0.25, 0.10, "wood", at=(x, 0, z + 0.10)), hull=False)
                p.add(B(1.00, ly - 0.35, 0.46, mat, at=(x, 0, z + 0.38)), hull=False)
    p.hull_box(lx, ly, lz, at=(0, 0, lz / 2))
    return a


def asrs_crane():
    """스태커 크레인. 통로 바닥 레일 위에 선다."""
    lx, ly, lz = _size("asrs_crane")
    a, p = _new("asrs_crane")
    p.add(B(lx, 0.5, 0.30, YEL, bevel=0.01, at=(0, 0, 0.21)))
    for sx in (-1, 1):
        p.add(K.cyl(0.11, 0.10, "steel", seg=14, axis="y", at=(sx * (lx / 2 - 0.2), 0, 0.11)), hull=False)
        p.add(B(0.14, 0.20, lz - 0.5, YEL, at=(sx * (lx / 2 - 0.35), 0, (lz + 0.3) / 2)))
    p.add(B(lx - 0.5, 0.20, 0.16, YEL, at=(0, 0, lz - 0.08)))
    p.add(B(lx - 0.9, ly, 0.10, DARK, at=(0, 0, 1.25)))                                       # 승강대
    p.add(B(1.0, ly - 0.2, 0.05, "aluminum", at=(0, 0, 1.325)), hull=False)                   # 포크
    p.add(K.cabinet(0.28, 0.4, 0.8, "paint_dark", at=(lx / 2 - 0.14, 0, 0.76), front="x", screen=True), hull=False)   # 제어반
    p.add(K.motor(0.09, 0.26, "y", (-lx / 2 + 0.2, 0.30, 0.2)), hull=False)
    for sx in (-1, 1):                                     # 승강 체인
        p.add(B(0.02, 0.03, lz - 0.7, "steel_dark", at=(sx * (lx / 2 - 0.35), 0.115, (lz + 0.3) / 2)), hull=False)
    return a


def conveyor_roller():
    lx, ly, lz = _size("conveyor_roller")
    a, p = _new("conveyor_roller")
    for sy in (-1, 1):
        p.add(B(lx, 0.05, 0.14, GREY, at=(0, sy * (ly - 0.05) / 2, lz - 0.07)), hull=False)
    n = int(lx / 0.15)
    for k in range(n):
        p.add(K.cyl(0.035, ly - 0.12, "galvanized", seg=8, axis="y", at=(-lx / 2 + 0.075 + k * 0.15, 0, lz - 0.04)),
              hull=False)
    for x in (-lx / 2 + 0.3, -lx / 6, lx / 6, lx / 2 - 0.3):
        for sy in (-1, 1):
            p.add(B(0.06, 0.06, lz - 0.14, GREY, at=(x, sy * (ly - 0.06) / 2, (lz - 0.14) / 2)), hull=False)
        p.add(B(0.04, ly - 0.12, 0.04, GREY, at=(x, 0, 0.2)), hull=False)
    p.hull_box(lx, ly, lz, at=(0, 0, lz / 2))
    return a


def drop_lifter():
    """중이층과 1층을 잇는 수직 리프터."""
    lx, ly, lz = _size("drop_lifter")
    a, p = _new("drop_lifter")
    _posts(p, lx, ly, lz, t=0.16, mat=YEL, hull=True)
    for z in (lz - 0.08, P.Z_MEZZ + 1.1, 2.6):
        for sy in (-1, 1):
            p.add(B(lx - 0.32, 0.10, 0.10, YEL, at=(0, sy * (ly - 0.16) / 2, z)))
        for sx in (-1, 1):
            p.add(B(0.10, ly - 0.32, 0.10, YEL, at=(sx * (lx - 0.16) / 2, 0, z)))
    p.add(B(lx - 0.4, ly - 0.4, 0.12, DARK, at=(0, 0, 0.30)))                                 # 승강 테이블
    p.add(B(lx - 0.6, ly - 0.6, 0.012, "galvanized", at=(0, 0, 0.366)), hull=False)
    for sx in (-1, 1):
        p.add(B(0.012, ly - 0.36, 2.2, "glass_dark", at=(sx * (lx - 0.16) / 2, 0, 1.4)))       # 측면 가드
    p.add(K.gearbox(0.9, 0.6, 0.5, "paint_dark", at=(0, 0, lz + 0.25)))                        # 구동부
    p.add(K.motor(0.10, 0.34, "x", (0.55, 0, lz + 0.22)), hull=False)
    for sx in (-1, 1):
        for sy in (-1, 1):
            p.add(K.foot(0.26, 0.012, at=(sx * (lx - 0.16) / 2, sy * (ly - 0.16) / 2, 0)), hull=False)
    return a


def charger_amr():
    """AMR 충전기. +Y 쪽으로 접점이 나온다."""
    lx, ly, lz = _size("charger_amr")
    a, p = _new("charger_amr")
    p.add(B(lx, ly - 0.08, lz, "paint_white", bevel=0.01, at=(0, -0.04, lz / 2)))
    p.add(B(0.30, 0.08, 0.10, "copper", at=(0, ly / 2 - 0.04, 0.18)))
    p.add(B(0.30, 0.004, 0.18, "screen", at=(0, ly / 2 - 0.078, lz - 0.25)), hull=False)
    p.add(B(0.10, 0.004, 0.04, "lamp_green", at=(0.28, ly / 2 - 0.078, lz - 0.25)), hull=False)
    yf = ly / 2 - 0.08
    for k in range(8):
        p.add(B(lx * 0.6, 0.004, 0.010, DARK, at=(0, yf + 0.002, lz * 0.34 + k * 0.026)), hull=False)
    p.add(B(lx, 0.006, 0.06, "paint_blue", at=(0, yf + 0.003, lz - 0.06)), hull=False)
    p.add(B(lx + 0.004, ly - 0.076, 0.07, DARK, at=(0, -0.04, 0.035)), hull=False)
    p.add(B(0.10, 0.004, 0.10, "safety_yellow", at=(-0.28, yf + 0.002, lz - 0.25)), hull=False)
    for sx in (-1, 1):
        p.add(B(0.05, 0.082, 0.02, "plastic_black", at=(sx * 0.1, ly / 2 - 0.04, 0.245)), hull=False)
    return a


def car_lift():
    """2주식 리프트. 차는 X 방향으로 들어온다."""
    lx, ly, lz = _size("car_lift")
    a, p = _new("car_lift")
    for sy in (-1, 1):
        y = sy * (ly / 2 - 0.15)
        p.add(B(0.50, 0.50, 0.02, DARK, at=(0, y, 0.01)), hull=False)
        p.add(B(0.26, 0.22, lz, BLUE, at=(0, y, lz / 2)))
        for sx in (-1, 1):
            arm = B(1.05, 0.09, 0.07, DARK, at=(0.525, 0, 0)).turn(yaw=(-sy * 90.0) + sx * 48.0)
            p.add(arm.move(y=y - sy * 0.12, z=0.10))
    p.add(B(0.30, ly - 0.30, 0.03, YEL, at=(0, 0, 0.015)))
    return a


def _room(name, floors):
    """라운지. 벽 아래는 패널, 가운데는 유리다. 문은 +X 쪽."""
    lx, ly, lz = _size(name)
    a, p = _new(name)
    t, h = 0.15, lz / floors
    door = 1.4
    for f in range(floors):
        z0 = f * h
        bands = ((0.0, 0.9, "panel_white", t), (0.9, 2.4, "glass", 0.03), (2.4, h, "panel_white", t))
        for b0, b1, mat, th in bands:
            zc, hh = z0 + (b0 + b1) / 2, b1 - b0
            for sy in (-1, 1):
                p.add(B(lx, th, hh, mat, at=(0, sy * (ly - t) / 2, zc)), hull=False)
            p.add(B(th, ly - 2 * t, hh, mat, at=(-(lx - t) / 2, 0, zc)), hull=False)
            gap = door if f == 0 and b0 < 2.1 else 0.0
            if gap:
                w = (ly - 2 * t - gap) / 2
                for sy in (-1, 1):
                    p.add(B(th, w, hh, mat, at=((lx - t) / 2, sy * (gap / 2 + w / 2), zc)), hull=False)
                if b1 > 2.1:
                    p.add(B(th, gap, b1 - 2.1, mat, at=((lx - t) / 2, 0, z0 + (2.1 + b1) / 2)), hull=False)
            else:
                p.add(B(th, ly - 2 * t, hh, mat, at=((lx - t) / 2, 0, zc)), hull=False)
        p.add(B(lx, ly, 0.15, "panel_grey", at=(0, 0, z0 + h - 0.075)))                        # 천장이자 위층 바닥
    for sx in (-1, 1):
        for sy in (-1, 1):
            p.add(B(0.2, 0.2, lz, "paint_navy", at=(sx * (lx - 0.2) / 2, sy * (ly - 0.2) / 2, lz / 2)), hull=False)
    for f in range(floors):                                # 창틀
        zc = f * h + 1.65
        nx, ny = int(lx / 1.5), int(ly / 1.5)
        for i in range(1, nx):
            for sy in (-1, 1):
                p.add(M.box(0.05, 0.06, 1.5, "paint_navy", at=(-lx / 2 + i * lx / nx, sy * (ly - t) / 2, zc)), hull=False)
        for i in range(1, ny):
            y = -ly / 2 + i * ly / ny
            p.add(M.box(0.06, 0.05, 1.5, "paint_navy", at=(-(lx - t) / 2, y, zc)), hull=False)
            if f > 0 or abs(y) > door / 2 + 0.1:
                p.add(M.box(0.06, 0.05, 1.5, "paint_navy", at=((lx - t) / 2, y, zc)), hull=False)
        for zz in (f * h + 0.9, f * h + 2.4):
            for sy in (-1, 1):
                p.add(M.box(lx, 0.16, 0.05, "paint_navy", at=(0, sy * (ly - t) / 2, zz)), hull=False)
    for sy in (-1, 1):                                     # 문틀
        p.add(M.box(0.17, 0.06, 2.1, "paint_navy", at=((lx - t) / 2, sy * (door / 2 + 0.03), 1.05)), hull=False)
    for sy in (-1, 1):
        p.hull_box(lx, t, lz, at=(0, sy * (ly - t) / 2, lz / 2))
    p.hull_box(t, ly, lz, at=(-(lx - t) / 2, 0, lz / 2))
    w = (ly - door) / 2
    for sy in (-1, 1):
        p.hull_box(t, w, lz, at=((lx - t) / 2, sy * (door / 2 + w / 2), lz / 2))
    p.hull_box(t, door, lz - 2.1, at=((lx - t) / 2, 0, (lz + 2.1) / 2))
    p.add(B(0.06, door, 0.25, "sign_green", at=((lx - t) / 2 + 0.11, 0, 2.3)), hull=False)
    for k in range(3):                                     # 탁자와 의자
        y = -ly / 2 + 2.5 + k * (ly - 5.0) / 2
        p.add(B(1.6, 0.8, 0.04, "wood", at=(-lx / 4, y, 0.72)), hull=False)
        p.add(B(0.06, 0.06, 0.70, DARK, at=(-lx / 4, y, 0.35)), hull=False)
        p.hull_box(1.6, 0.8, 0.74, at=(-lx / 4, y, 0.37))
        for sx in (-1, 1):
            p.add(B(1.4, 0.35, 0.42, "fabric_grey", at=(-lx / 4, y + sx * 0.75, 0.21)))
    return a


def room_start_lounge():
    return _room("room_start_lounge", 1)


def room_onoff_lounge():
    return _room("room_onoff_lounge", 2)


def stair_mezz():
    """중이층 계단. +X 로 오르고 가운데 참이 있다. 꼭대기가 원점에서 +X 끝, 높이는 중이층 바닥."""
    lx, ly, _ = _size("stair_mezz")
    rise_total = P.Z_MEZZ
    n = 32
    rise, run, land = rise_total / n, 0.25, 1.0
    a, p = _new("stair_mezz")
    w = ly - 0.10

    def flight(x0, z0, steps):
        poly = [(x0, z0)]
        for k in range(steps):
            poly += [(x0 + k * run, z0 + (k + 1) * rise), (x0 + (k + 1) * run, z0 + (k + 1) * rise)]
        x1, z1 = x0 + steps * run, z0 + steps * rise
        poly += [(x1, z1 - 0.22), (x0 + 0.20, z0)]
        p.add(_prism(poly, w, "galvanized"), hull=False)
        for sy in (-1, 1):
            p.hull([(x, sy * yy, z) for yy in (0.0, w / 2) for x, z in
                    ((x0, z0), (x0, z0 + rise), (x1, z1), (x1, z1 - 0.22), (x0 + 0.2, z0))])
            y = sy * (w / 2 + 0.025)
            p.add(_prism([(x0, z0), (x0, z0 + 0.30), (x1, z1 + 0.05), (x1, z1 - 0.30), (x0 + 0.25, z0)], 0.05, YEL).move(y=y),
                  hull=False)
            rail = [(x0, y, z0 + rise + 1.0), (x1, y, z1 + 1.0)]
            p.add(M.pipe(rail, 0.02, YEL, seg=6), hull=False)
            p.add(M.pipe([(x0, y, z0 + rise + 0.55), (x1, y, z1 + 0.55)], 0.012, YEL, seg=6), hull=False)
            for k in range(0, steps + 1, 4):
                zz = z0 + min(k + 1, steps) * rise
                p.add(K.cyl(0.018, 1.0, YEL, seg=6, at=(x0 + k * run, y, zz + 0.5)), hull=False)
            p.hull([(x, yy, z) for yy in (y - 0.03, y + 0.03) for x, z in
                    ((x0, z0 + rise), (x0, z0 + rise + 1.02), (x1, z1 + 1.02), (x1, z1))])
        return x1, z1

    x0 = -lx / 2
    steps = (n - 2) // 2 + 1                               # 참과 꼭대기가 한 단씩 차지한다
    x1, z1 = flight(x0, 0.0, steps)
    p.add(B(land, ly, 0.06, "galvanized", at=(x1 + land / 2, 0, z1 - 0.03)))
    for sy in (-1, 1):
        for xx in (x1 + 0.08, x1 + land - 0.08):
            p.add(B(0.08, 0.08, z1 - 0.06, YEL, at=(xx, sy * (ly / 2 - 0.04), (z1 - 0.06) / 2)))
        y = sy * (w / 2 + 0.025)
        p.add(M.pipe([(x1, y, z1 + 1.0), (x1 + land, y, z1 + 1.0)], 0.02, YEL, seg=6), hull=False)
        p.hull_box(land, 0.06, 1.02, at=(x1 + land / 2, y, z1 + 0.51))
    x2, z2 = flight(x1 + land, z1, n - steps)
    for sy in (-1, 1):
        p.add(B(0.08, 0.08, z2 - 0.25, YEL, at=(x2 - 0.04, sy * (ly / 2 - 0.04), (z2 - 0.25) / 2)))
    a.meta["top"] = [round(x2, 4), round(z2, 4)]
    return a


# ---------------------------------------------------------------- 소방과 안전
def fire_extinguisher():
    a, p = _new("fire_extinguisher")
    p.add(M.slab(0.26, 0.26, 0.02, 0.03, RED, at=(0, 0, 0.01)), hull=False)
    body = [(0.0, 0.02), (0.060, 0.02), (0.075, 0.035), (0.075, 0.38), (0.068, 0.415), (0.045, 0.445), (0.026, 0.455),
            (0.026, 0.47), (0.0, 0.47)]
    p.add(M.lathe(body, seg=24, mat=RED, crease=40.0), hull=False)
    p.add(M.tube(0.0765, 0.07, 0.12, "panel_white", seg=24, at=(0, 0, 0.27)), hull=False)        # 라벨
    p.add(M.tube(0.078, 0.07, 0.015, "steel_dark", seg=24, at=(0, 0, 0.05)), hull=False)
    p.add(M.cyl(0.024, 0.04, "steel", seg=12, at=(0, 0, 0.49)), hull=False)                      # 밸브
    p.add(M.box(0.12, 0.026, 0.012, "plastic_black", 0.004, at=(0.06, 0, 0)).turn(pitch=-14.0).move(-0.01, 0, 0.512), hull=False)
    p.add(M.box(0.10, 0.024, 0.012, "plastic_black", 0.004, at=(0.04, 0, 0.495)), hull=False)
    p.add(M.cyl(0.018, 0.012, "panel_white", seg=12, axis="x", at=(-0.028, 0, 0.49)), hull=False)  # 압력계
    p.add(M.torus(0.012, 0.0025, "safety_yellow", seg=10, tube_seg=5).turn(roll=90.0).move(0.0, 0.03, 0.515), hull=False)  # 안전핀
    p.add(M.pipe([(0, 0.022, 0.485), (0, 0.07, 0.47), (0, 0.095, 0.40), (0, 0.09, 0.22)], 0.008, "rubber", seg=8), hull=False)
    p.add(M.cone(0.010, 0.016, 0.06, "plastic_black", seg=10, at=(0, 0.09, 0.19)), hull=False)
    p.hull_box(0.26, 0.26, 0.54, at=(0, 0, 0.27))
    return a


def fire_hydrant_box():
    """옥내 소화전함. 문은 -Y 쪽."""
    lx, ly, lz = _size("fire_hydrant_box")
    a, p = _new("fire_hydrant_box")
    p.add(B(lx, ly, lz, RED, bevel=0.006, at=(0, 0, lz / 2)))
    p.add(B(lx - 0.12, 0.004, 0.55, "glass", at=(0, -ly / 2 - 0.002, 0.80)), hull=False)
    p.add(K.cyl(0.16, 0.02, "plastic_white", seg=16, axis="y", at=(0, -ly / 2 - 0.004, 0.80)), hull=False)
    p.add(B(lx - 0.12, 0.004, 0.18, "plastic_white", at=(0, -ly / 2 - 0.002, 0.30)), hull=False)
    yf = -ly / 2 - 0.004
    for sx in (-1, 1):                                     # 창틀과 경첩
        p.add(M.box(0.02, 0.008, 0.59, "steel", at=(sx * (lx / 2 - 0.06), yf, 0.80)), hull=False)
        p.add(M.box(lx - 0.10, 0.008, 0.02, "steel", at=(0, yf, 0.80 + sx * 0.285)), hull=False)
    p.add(M.torus(0.13, 0.022, "fabric_grey", seg=20, tube_seg=6).turn(roll=90.0).move(0, yf - 0.012, 0.80), hull=False)  # 감긴 호스
    p.add(M.cyl(0.03, 0.05, "copper", seg=10, axis="y", at=(lx / 2 - 0.14, yf - 0.02, 0.60)), hull=False)
    p.add(M.box(0.02, 0.02, 0.10, "steel", 0.004, at=(lx / 2 - 0.035, yf - 0.008, 0.80)), hull=False)        # 손잡이
    p.add(M.box(lx - 0.16, 0.004, 0.05, RED, at=(0, yf - 0.001, 0.30)), hull=False)
    return a


def fire_alarm():
    """발신기 세트. 소화전함 위에 얹는다. 누름 단추, 경종, 표시등."""
    lx, ly, lz = _size("fire_alarm")
    a, p = _new("fire_alarm")
    p.add(B(lx, ly, lz, RED, at=(0, 0, lz / 2)))
    p.add(K.cyl(0.035, 0.02, "plastic_white", seg=12, axis="y", at=(-0.06, -ly / 2 - 0.01, 0.15)), hull=False)
    p.add(K.cyl(0.045, 0.03, "steel", seg=12, axis="y", at=(0.06, -ly / 2 - 0.015, 0.15)), hull=False)
    p.add(M.sphere(0.03, "lamp_red", seg=16, rings=8, at=(0, 0, lz + 0.01)), hull=False)
    p.add(M.cyl(0.036, 0.012, "steel", seg=16, at=(0, 0, lz + 0.004)), hull=False)
    p.add(M.cyl(0.02, 0.026, RED, seg=12, axis="y", at=(-0.06, -ly / 2 - 0.016, 0.15)), hull=False)           # 누름 단추
    p.add(M.sphere(0.03, "steel", seg=14, rings=6, at=(0.06, -ly / 2 - 0.03, 0.15)), hull=False)              # 경종
    p.add(M.box(lx - 0.04, 0.004, 0.035, "panel_white", at=(0, -ly / 2 - 0.002, lz - 0.04)), hull=False)
    return a


def exit_sign():
    lx, ly, lz = _size("exit_sign")
    a, p = _new("exit_sign")
    p.add(B(lx, ly, lz, "plastic_white", at=(0, 0, lz / 2)))
    p.add(B(lx - 0.04, 0.004, lz - 0.04, "sign_green", at=(0, -ly / 2 - 0.002, lz / 2)), hull=False)
    p.add(B(0.10, 0.006, 0.12, "plastic_white", at=(-0.10, -ly / 2 - 0.004, lz / 2)), hull=False)
    p.add(B(0.14, 0.006, 0.03, "plastic_white", at=(0.10, -ly / 2 - 0.004, lz / 2)), hull=False)
    return a


def emergency_light():
    lx, ly, lz = _size("emergency_light")
    a, p = _new("emergency_light")
    p.add(B(lx, ly, lz, "plastic_white", at=(0, 0, lz / 2)))
    for sx in (-1, 1):
        p.add(K.cyl(0.045, 0.03, "lamp_white", seg=10, axis="y", at=(sx * 0.08, -ly / 2 - 0.015, lz / 2)), hull=False)
        p.add(M.tube(0.052, 0.044, 0.034, "plastic_black", seg=16).turn(roll=-90.0).move(sx * 0.08, -ly / 2 - 0.015, lz / 2), hull=False)
    p.add(M.cyl(0.006, 0.006, "lamp_green", seg=8, axis="y", at=(0, -ly / 2 - 0.003, lz - 0.03)), hull=False)
    return a


def fire_blanket_box():
    """전기차 화재용 질식 소화포 보관함."""
    lx, ly, lz = _size("fire_blanket_box")
    a, p = _new("fire_blanket_box")
    p.add(B(lx, ly, lz - 0.10, RED, bevel=0.01, at=(0, 0, lz / 2 + 0.05)))
    for sx in (-1, 1):
        p.add(B(0.08, ly - 0.06, 0.10, DARK, at=(sx * (lx / 2 - 0.12), 0, 0.05)), hull=False)
    p.add(B(lx - 0.2, 0.004, 0.30, "plastic_white", at=(0, -ly / 2 - 0.002, lz - 0.35)), hull=False)
    p.add(B(0.20, 0.03, 0.03, "steel", at=(0, -ly / 2 - 0.02, lz - 0.62)), hull=False)
    p.add(K.face(lx - 0.04, lz - 0.14, y=-ly / 2, sign=-1, z0=0.12, mat=RED, doors=2, vents=False, handle=False), hull=False)
    p.add(B(lx - 0.3, 0.005, 0.06, "safety_yellow", at=(0, -ly / 2 - 0.007, lz - 0.14)), hull=False)
    return a


def immersion_tank():
    """전기차 화재 침수조. 차를 통째로 담그는 이동식 수조다."""
    lx, ly, lz = _size("immersion_tank")
    a, p = _new("immersion_tank")
    t = 0.08
    p.add(B(lx, ly, t, RED, at=(0, 0, t / 2)))
    for sy in (-1, 1):
        p.add(B(lx, t, lz, RED, at=(0, sy * (ly - t) / 2, lz / 2)))
        for k in range(6):
            p.add(B(0.08, 0.05, lz - 0.1, "safety_red", at=(-lx / 2 + 0.5 + k * (lx - 1.0) / 5, sy * (ly / 2 + 0.02), lz / 2)),
                  hull=False)
    for sx in (-1, 1):
        p.add(B(t, ly - 2 * t, lz, RED, at=(sx * (lx - t) / 2, 0, lz / 2)))
    p.add(B(lx - 2 * t, ly - 2 * t, 0.01, "glass", at=(0, 0, lz - 0.35)), hull=False)        # 수면
    p.add(K.cyl(0.05, 0.25, "steel", seg=10, axis="x", at=(lx / 2 + 0.12, ly / 2 - 0.4, 0.3)))   # 급수 연결구
    p.add(B(0.5, 0.04, 0.3, "plastic_white", at=(0, -ly / 2 - 0.045, lz - 0.4)), hull=False)
    return a


def eyewash():
    """비상 샤워와 세안기."""
    lx, ly, lz = _size("eyewash")
    a, p = _new("eyewash")
    p.add(K.cyl(0.14, 0.02, "safety_green", seg=16, at=(0, 0, 0.01)), hull=False)
    p.add(K.cyl(0.025, lz - 0.02, "safety_green", seg=10, at=(0, 0, lz / 2)))
    p.add(M.pipe([(0, 0, lz - 0.03), (0, -0.20, lz - 0.03)], 0.02, "safety_green", seg=8), hull=False)
    p.add(M.cone(0.10, 0.03, 0.06, "galvanized", seg=14, at=(0, -0.20, lz - 0.08)))
    p.add(M.pipe([(0, 0, 1.0), (0, -0.16, 1.0)], 0.018, "safety_green", seg=8), hull=False)
    p.add(M.cone(0.03, 0.13, 0.08, "plastic_yellow", seg=14, at=(0, -0.16, 1.02)))
    p.add(B(0.02, 0.005, 0.25, "steel", at=(0.10, -0.10, lz - 0.45)), hull=False)             # 당김 손잡이
    p.add(B(0.30, 0.005, 0.20, "sign_green", at=(0, 0.03, 1.75)), hull=False)
    return a


def aed_box():
    lx, ly, lz = _size("aed_box")
    a, p = _new("aed_box")
    p.add(B(lx, ly, lz, "plastic_white", bevel=0.01, at=(0, 0, lz / 2)))
    p.add(B(lx - 0.08, 0.004, lz - 0.14, "glass", at=(0, -ly / 2 - 0.002, lz / 2 - 0.03)), hull=False)
    p.add(M.soft_box(0.16, 0.03, 0.13, 0.012, "safety_red", at=(0, -ly / 2 + 0.02, lz / 2 - 0.05), levels=1), hull=False)
    p.add(M.box(0.05, 0.004, 0.05, "lamp_green", at=(0.03, -ly / 2 + 0.003, lz / 2 - 0.05)), hull=False)
    p.add(M.box(0.016, 0.016, 0.08, "steel", 0.003, at=(lx / 2 - 0.03, -ly / 2 - 0.008, lz / 2)), hull=False)
    p.add(B(lx - 0.08, 0.004, 0.06, "sign_green", at=(0, -ly / 2 - 0.002, lz - 0.05)), hull=False)
    return a


def assets():
    return [rack_flow(), workbench(), cabinet_tool(), robot_controller(), andon_board(), light_curtain_post(),
            assist_arm(), fill_station(), vision_gate(), stand_battery(), stand_pe_module(), jib_crane(),
            ok_alignment_rig(), ok_adas_frame(), ok_roll_brake(), ok_bsr_drum(), ok_wind_booth(), ok_vision_tunnel(),
            ok_light_tunnel(), asrs_rack(), asrs_crane(), conveyor_roller(), drop_lifter(), charger_amr(), car_lift(),
            room_start_lounge(), room_onoff_lounge(), stair_mezz(), fire_extinguisher(), fire_hydrant_box(),
            fire_alarm(), exit_sign(), emergency_light(), fire_blanket_box(), immersion_tank(), eyewash(), aed_box()]
