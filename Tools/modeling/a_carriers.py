"""차체와 부품을 나르는 설비: AGV, 행거, 도어 캐리어, 주차 로봇, 키트 카트.

캐리어 에셋의 meta.channels 는 경로의 lift/aux 값을 파트 움직임으로 바꾸는 규칙이다.
  move_z: 파트 z = k * 값 + b (트랙 원점 기준이면 rel="track", 바닥 기준이면 rel="world")
  move_y: 파트 y = k * 값 + b
  scale_z: 파트 z 배율 = k * 값 + b (rel="gap" 이면 레일과 프레임 사이 거리)
"""
import math

import numpy as np

import mesh as M
import plant as P
import tasks as TK
from asset import Asset

BLUE, DARK, YEL = "paint_blue", "steel_dark", "safety_yellow"
JACK_X = (1.00, -1.05)        # 차체를 받치는 지점 (차량 기준 x)
JACK_Z = 0.24                 # 로커 하단 높이 (차량 기준)
AGV_JACK_X = (0.50, -0.55)    # 차체 AGV 의 받침 위치. 행거 암이 드는 자리(JACK_X)와 어긋나게 둔다
KIT_X = P.CAR_TAIL - 0.66     # 키트 카트 중심 (차량 기준 x)


def _agv_shell(p, lx, ly, h, color=BLUE):
    p.add(M.slab(lx, ly, h - 0.06, 0.12, color, at=(0, 0, 0.06 + (h - 0.06) / 2)))
    p.add(M.slab(lx + 0.06, ly + 0.06, 0.05, 0.14, "rubber", at=(0, 0, 0.065)), hull=False)   # 범퍼 띠
    for sx, sy in ((1, 1), (-1, -1)):                                                         # 라이다
        p.add(M.cyl(0.07, 0.07, "plastic_black", seg=14, at=(sx * (lx / 2 - 0.14), sy * (ly / 2 - 0.14), h + 0.035)),
              hull=False)
    for sx in (1, -1):
        p.add(M.box(0.02, ly * 0.5, 0.03, "lamp_blue", at=(sx * (lx / 2 + 0.005), 0, h - 0.06)), hull=False)
        p.add(M.cyl(0.03, 0.03, "safety_red", seg=10, at=(sx * (lx / 2 - 0.3), ly / 2 - 0.12, h + 0.015)), hull=False)


def kit_cart():
    """원키트 카트. 차량 한 대분 부품을 담는다. 원점은 바닥 중심, 길이 0.8(x) x 폭 1.6(y)."""
    a = Asset("kit_cart")
    p = a.part()
    for sx in (-0.37, 0.37):
        for sy in (-0.77, 0.77):
            p.add(M.box(0.04, 0.04, 0.98, "aluminum", at=(sx, sy, 0.61)), hull=False)
            p.add(M.cyl(0.05, 0.04, "rubber", seg=10, axis="y", at=(sx, sy, 0.05)), hull=False)
    bins = ["plastic_blue", "plastic_yellow", "plastic_grey", "plastic_blue"]
    for k, z in enumerate((0.16, 0.48, 0.80)):
        p.add(M.box(0.78, 1.58, 0.03, "aluminum", at=(0, 0, z)), hull=False)
        for j in range(4):
            p.add(M.box(0.60, 0.34, 0.20, bins[(j + k) % 4], 0.015, at=(0, -0.57 + j * 0.38, z + 0.115)), hull=False)
    p.add(M.box(0.03, 1.2, 0.03, "aluminum", at=(-0.39, 0, 1.08)), hull=False)                 # 손잡이
    p.hull_box(0.8, 1.6, 1.1, at=(0, 0, 0.55))
    return a


def agv_body():
    """차체 AGV. 트림 라인에서 차체를 싣고 택트 속도로 이동한다. 뒤에 키트 카트를 끌고 간다."""
    a = Asset("agv_body", kind="carrier", payload_z=0.0,
              attach=[dict(asset="kit_cart", pos=[KIT_X, 0, 0], rpy=[0, 0, 0])])
    p = a.part()
    _agv_shell(p, 4.3, 1.6, 0.30)
    top = P.Z_TRIM + JACK_Z
    for jx in AGV_JACK_X:
        p.add(M.box(0.30, 2.06, 0.08, DARK, 0.01, at=(jx, 0, 0.34)))
        for sy in (1, -1):
            p.add(M.box(0.16, 0.14, top - 0.38 - 0.02, YEL, 0.01, at=(jx, sy * 0.955, (top - 0.02 + 0.38) / 2)))
            p.add(M.box(0.20, 0.16, 0.02, "rubber", at=(jx, sy * 0.955, top - 0.01)), hull=False)
    p.add(M.box(0.72, 0.08, 0.06, DARK, at=(-2.15 - 0.36 - 0.14, 0, 0.20)), hull=False)        # 견인 바
    return a


def agv_transfer():
    """이송 AGV. 타이어를 단 차량을 갑판에 싣는다. 갑판 높이 0.30."""
    a = Asset("agv_transfer", kind="carrier")
    p = a.part()
    _agv_shell(p, 5.0, 2.1, P.Z_DECK - 0.012)
    for xc in (P.WHEELBASE / 2, -P.WHEELBASE / 2):
        for sy in (1, -1):
            p.add(M.box(1.1, 0.40, 0.012, "steel", at=(xc, sy * P.TRACK_W / 2, P.Z_DECK - 0.006)), hull=False)
    return a


MARRIAGE_REST = 0.45          # 주행 중 섀시 모듈 원점 높이
MARRIAGE_STROKE = P.Z_CH_HIGH - MARRIAGE_REST


def agv_marriage():
    """매리지 AGV. 섀시 모듈을 팔레트에 싣고 차체 밑에서 들어 올린다."""
    a = Asset("agv_marriage", kind="carrier",
              channels=[dict(part="stage", mode="move_z", src="lift", k=MARRIAGE_STROKE / 2, b=0.0),
                        dict(part="pallet", mode="move_z", src="lift", k=MARRIAGE_STROKE / 2, b=0.0)],
              payload_part="pallet", payload_z=MARRIAGE_REST)
    p = a.part("base")
    _agv_shell(p, 4.4, 1.7, 0.30)
    for sx in (-1.2, 1.2):
        p.add(M.box(0.50, 0.90, 0.20, DARK, 0.01, at=(sx, 0, 0.40)))
    top = MARRIAGE_REST + 0.205                              # 팔레트 윗면 = 배터리 하단
    s = a.part("stage", "base", joint=dict(type="prismatic", axis=(0, 0, 1), lo=0, hi=MARRIAGE_STROKE / 2))
    for sx in (-1.2, 1.2):
        s.add(M.box(0.40, 0.80, 0.30, "steel", 0.01, at=(sx, 0, 0.42)))
    pl = a.part("pallet", "stage", joint=dict(type="prismatic", axis=(0, 0, 1), lo=0, hi=MARRIAGE_STROKE / 2))
    for sx in (-1.2, 1.2):
        pl.add(M.box(0.30, 0.70, 0.22, "chrome", 0.01, at=(sx, 0, 0.47)))
    # 팔레트는 사다리 틀이다. 체결 로봇이 밑에서 볼트에 닿도록 받침 사이를 비운다.
    rest = MARRIAGE_REST
    for sy in (-0.30, 0.30):
        pl.add(M.box(4.2, 0.10, 0.06, YEL, 0.01, at=(0, sy, rest + 0.115)))
    for sx in (-0.9, 0.0, 0.9):                              # 배터리 받침
        pl.add(M.box(0.10, 1.40, 0.056, YEL, 0.01, at=(sx, 0, top - 0.032)))
        for sy in (-0.6, 0.6):
            pl.add(M.box(0.10, 0.14, 0.004, "rubber", at=(sx, sy, top - 0.002)), hull=False)
    for sx in (-P.WHEELBASE / 2, P.WHEELBASE / 2):          # 서브프레임 받침
        pl.add(M.box(0.12, 0.90, 0.076, YEL, 0.01, at=(sx, 0, rest + 0.183)))
    lx, ly, lz = TK.PALLET_LOCATOR                           # 정렬 로봇이 누르는 기준 블록
    for sx in (-lx, lx):
        for sy in (-ly, ly):
            pl.add(M.box(0.12, 0.12, 0.12, "steel", 0.01, at=(sx, sy, rest + lz)))
            pl.add(M.box(0.10, abs(sy) - 0.30, 0.05, YEL, at=(sx, (abs(sy) + 0.30) / 2 * (1 if sy > 0 else -1) - 0.03 * (1 if sy > 0 else -1), rest + 0.11)),
                   hull=False)
    return a


def agv_kit():
    """키트 AGV. FOH 라인에서 차량 뒤 틈을 따라가며 키트 카트를 싣고 다닌다."""
    a = Asset("agv_kit", kind="carrier", attach=[dict(asset="kit_cart", pos=[0, 0, 0.26], rpy=[0, 0, 0])])
    p = a.part()
    _agv_shell(p, 0.86, 1.30, 0.24)
    p.add(M.box(0.80, 1.60, 0.02, "steel", at=(0, 0, 0.25)), hull=False)
    return a


def amr():
    """AMR. 팔레트를 등에 싣고 다닌다. 윗면 높이 0.30."""
    a = Asset("amr", kind="carrier")
    p = a.part()
    _agv_shell(p, 1.30, 0.90, 0.28, color="paint_white")
    p.add(M.box(1.10, 0.76, 0.02, "steel", at=(0, 0, 0.29)), hull=False)
    return a


def parking_robot():
    """주차 로봇. 차 밑으로 들어가 한 축의 두 타이어를 집게로 들어 올린다. aux 1 에서 집게가 펴진다."""
    reach = 0.44
    a = Asset("parking_robot", kind="carrier",
              channels=[dict(part="arm_l", mode="move_y", src="aux", k=reach, b=0.0),
                        dict(part="arm_r", mode="move_y", src="aux", k=-reach, b=0.0)])
    p = a.part("base")
    p.add(M.slab(1.10, 1.16, 0.085, 0.10, "paint_dark", at=(0, 0, 0.0675)))
    p.add(M.slab(1.14, 1.20, 0.03, 0.12, YEL, at=(0, 0, 0.04)), hull=False)
    p.add(M.cyl(0.05, 0.03, "plastic_black", seg=12, at=(0.45, 0, 0.125)), hull=False)
    for side, sy in (("l", 1), ("r", -1)):
        arm = a.part(f"arm_{side}", "base", joint=dict(type="prismatic", axis=(0, 1, 0), lo=-reach, hi=reach))
        for sx in (-0.36, 0.36):
            arm.add(M.cyl(0.035, 0.56, "steel", seg=10, axis="y", at=(sx, sy * 0.28, 0.062)))
    return a


def _trolley(a, length):
    """레일 밑에 매달리는 주행 대차. 트랙 원점(레일 하단)이 기준."""
    p = a.part("trolley")
    for sx in (-length / 2 + 0.35, length / 2 - 0.35):
        p.add(M.box(0.44, 0.30, 0.26, YEL, 0.02, at=(sx, 0, -0.02)))
        for sy in (-0.11, 0.11):
            p.add(M.cyl(0.07, 0.05, "steel", seg=14, axis="y", at=(sx, sy, 0.06)), hull=False)
    p.add(M.box(length, 0.22, 0.18, DARK, 0.02, at=(0, 0, -0.26)))
    p.add(M.box(0.50, 0.40, 0.30, "paint_grey", 0.02, at=(0, 0, -0.20)))                       # 호이스트 구동부
    return p


TROLLEY_DROP = 0.40           # 레일 하단에서 벨트 시작점까지
FRAME_TOP = 2.30              # 행거 프레임 윗면 (차량 원점 기준)


def _belts(a, pts):
    """호이스트 벨트. 길이 1m 로 만들고 scale_z 로 늘인다. 원점은 벨트 위 끝."""
    b = a.part("belts", "trolley", pos=(0, 0, -TROLLEY_DROP))
    for x, y in pts:
        b.add(M.box(0.012, 0.09, 1.0, "plastic_black", at=(x, y, -0.5)), hull=False)
    b.hull_box(0.05, 0.12, 1.0, at=(pts[0][0], pts[0][1], -0.5))
    return b


def hanger_body():
    """섀시 행거. 로커 네 곳을 받친다. lift 는 차량 원점 높이, aux 1 에서 암이 닫힌다."""
    open_y = 0.42
    a = Asset("hanger_body", kind="carrier", rail="top",
              channels=[dict(part="frame", mode="move_z", src="lift", k=1.0, b=0.0, rel="world"),
                        dict(part="belts", mode="scale_z", src="lift", k=-1.0, b=-TROLLEY_DROP - FRAME_TOP, rel="gap"),
                        dict(part="arm_l", mode="move_y", src="aux", k=-open_y, b=open_y),
                        dict(part="arm_r", mode="move_y", src="aux", k=open_y, b=-open_y)])
    _trolley(a, 3.4)
    _belts(a, [(1.2, 0.5), (1.2, -0.5), (-1.2, 0.5), (-1.2, -0.5)])
    f = a.part("frame", "trolley", joint=dict(type="prismatic", axis=(0, 0, 1), lo=-10, hi=10))
    zc = FRAME_TOP - 0.08
    for sy in (-0.95, 0.95):
        f.add(M.box(3.2, 0.12, 0.16, YEL, 0.02, at=(-0.025, sy, zc)))
    for jx in JACK_X:
        f.add(M.box(0.16, 3.5, 0.14, YEL, 0.02, at=(jx, 0, zc)))
    f.add(M.box(2.6, 1.2, 0.10, DARK, 0.02, at=(0, 0, zc + 0.02)))
    for side, sy in (("l", 1), ("r", -1)):
        arm = a.part(f"arm_{side}", "frame", joint=dict(type="prismatic", axis=(0, 1, 0), lo=-open_y, hi=open_y))
        y = sy * 1.27
        for jx in JACK_X:
            arm.add(M.box(0.12, 0.10, zc - 0.10, YEL, 0.015, at=(jx, y, (zc + 0.10) / 2 + 0.02)))
            arm.add(M.box(0.16, 0.42, 0.07, YEL, 0.01, at=(jx, y - sy * 0.19, JACK_Z - 0.055)))
            arm.add(M.box(0.18, 0.14, 0.02, "rubber", at=(jx, sy * 0.955, JACK_Z - 0.01)), hull=False)
        arm.add(M.box(JACK_X[0] - JACK_X[1], 0.06, 0.06, DARK, at=(-0.025, y, 1.55)), hull=False)
    return a


def hanger_tire():
    """FOH 행거. 타이어 네 개를 포크로 받친다. aux 1 에서 포크가 닫힌다."""
    open_y = 0.78
    xc = P.WHEELBASE / 2
    a = Asset("hanger_tire", kind="carrier", rail="top",
              channels=[dict(part="frame", mode="move_z", src="lift", k=1.0, b=0.0, rel="world"),
                        dict(part="belts", mode="scale_z", src="lift", k=-1.0, b=-TROLLEY_DROP - FRAME_TOP, rel="gap"),
                        dict(part="arm_l", mode="move_y", src="aux", k=-open_y, b=open_y),
                        dict(part="arm_r", mode="move_y", src="aux", k=open_y, b=-open_y)])
    _trolley(a, 3.8)
    _belts(a, [(1.4, 0.5), (1.4, -0.5), (-1.4, 0.5), (-1.4, -0.5)])
    f = a.part("frame", "trolley", joint=dict(type="prismatic", axis=(0, 0, 1), lo=-10, hi=10))
    zc = FRAME_TOP - 0.08
    xp = xc + 0.45                                           # 기둥은 휠보다 바깥에 세워 도어 개구부 옆을 비운다
    for sy in (-0.95, 0.95):
        f.add(M.box(2 * xp + 0.3, 0.12, 0.16, "safety_orange", 0.02, at=(0, sy, zc)))
    for sx in (xp, -xp):
        f.add(M.box(0.16, 4.3, 0.14, "safety_orange", 0.02, at=(sx, 0, zc)))
    f.add(M.box(2.6, 1.2, 0.10, DARK, 0.02, at=(0, 0, zc + 0.02)))
    for side, sy in (("l", 1), ("r", -1)):
        arm = a.part(f"arm_{side}", "frame", joint=dict(type="prismatic", axis=(0, 1, 0), lo=-open_y, hi=open_y))
        y = sy * 1.32
        for sx in (xc, -xc):
            sp = sx + (0.45 if sx > 0 else -0.45)
            arm.add(M.box(0.12, 0.10, zc - 0.02, "safety_orange", 0.015, at=(sp, y, (zc + 0.02) / 2 + 0.02)))
            arm.add(M.box(0.33 + 0.51, 0.10, 0.07, "safety_orange", 0.01, at=((sx + sp) / 2 - (0.135 if sx > 0 else -0.135), y, 0.075)))
            for dx in (-0.27, 0.27):
                arm.add(M.cyl(0.035, 0.66, "steel", seg=10, axis="y", at=(sx + dx, y - sy * 0.33, 0.060)))
    return a


DOOR_SLOT = dict(rear=0.75, front=-0.75)   # 캐리어 기준 도어 걸이 위치 x
DOOR_ORIGIN_Z = 0.45                        # 도어 하단에서 도어 원점까지
DOOR_FRAME_TOP = 1.75                       # 도어 하단에서 프레임 윗면까지


def door_carrier(side):
    """도어 캐리어. 한쪽 면에 프런트·리어 도어를 건다. lift 는 도어 하단 높이."""
    a = Asset(f"door_carrier_{side}", kind="carrier", rail="top",
              channels=[dict(part="frame", mode="move_z", src="lift", k=1.0, b=0.0, rel="world"),
                        dict(part="belts", mode="scale_z", src="lift", k=-1.0, b=-TROLLEY_DROP - DOOR_FRAME_TOP,
                             rel="gap")],
              slots={k: [v, 0.0, DOOR_ORIGIN_Z] for k, v in DOOR_SLOT.items()})
    _trolley(a, 2.4)
    _belts(a, [(0.9, 0.0), (-0.9, 0.0)])
    f = a.part("frame", "trolley", joint=dict(type="prismatic", axis=(0, 0, 1), lo=-10, hi=10))
    top = DOOR_FRAME_TOP
    f.add(M.box(2.8, 0.10, 0.10, "paint_green", 0.015, at=(0, 0, top - 0.05)))
    back = 0.24 if side == "r" else -0.24                  # 도어 바깥면 쪽에 뼈대를 둔다
    for sx in (-1.36, 0.0, 1.36):
        f.add(M.box(0.06, 0.06, top - 0.05, "paint_green", at=(sx, back, (top - 0.05) / 2 + 0.0)))
        f.add(M.box(0.06, abs(back) + 0.05, 0.06, "paint_green", at=(sx, back / 2, top - 0.05)), hull=False)
    f.add(M.box(2.8, 0.06, 0.06, "paint_green", at=(0, back, 0.03)))
    for sx in (-1.1, -0.4, 0.4, 1.1):                      # 도어 받침과 고리
        f.add(M.box(0.10, 0.20, 0.03, "rubber", at=(sx, back / 2, -0.015)), hull=False)
        f.add(M.box(0.04, 0.03, 0.16, "steel", at=(sx, back * 0.5, top - 0.17)), hull=False)
    return a


def assets():
    return [kit_cart(), agv_body(), agv_transfer(), agv_marriage(), agv_kit(), amr(), parking_robot(),
            hanger_body(), hanger_tire(), door_carrier("r"), door_carrier("l")]
