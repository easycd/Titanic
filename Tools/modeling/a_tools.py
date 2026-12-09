"""로봇 공구. 원점은 플랜지 면 중심이고 +X 가 플랜지 바깥쪽이다.

치수는 layout/tasks.py 의 작업 정의와 맞춘다. 부품이 닿는 위치는 그쪽의 플랜지 목표에서 나온다.
"""
import math

import mesh as M
import tasks as TK
from asset import Asset

BODY, DARK, PAD = "paint_grey", "steel_dark", "rubber"


def _tool(name):
    a = Asset(f"tool_{name}", kind="tool")
    p = a.part()
    p.add(M.cyl(0.085, 0.03, "steel", seg=20, axis="x", at=(0.015, 0, 0)), hull=False)      # 플랜지 어댑터
    return a, p


def door_gripper():
    """도어 외판을 흡착하는 프레임. 컵 네 개와 아래 받침."""
    tcp = TK.TCP["door_gripper"]
    a, p = _tool("door_gripper")
    p.add(M.box(tcp - 0.11, 0.14, 0.14, BODY, 0.01, at=((tcp - 0.11) / 2 + 0.03, 0, 0)))
    for sz in (-0.22, 0.22):
        p.add(M.box(0.05, 0.86, 0.05, "aluminum", at=(tcp - 0.085, 0, sz)))
    for sy in (-0.40, 0.40):
        p.add(M.box(0.05, 0.05, 0.50, "aluminum", at=(tcp - 0.085, sy, 0)), hull=False)
        for sz in (-0.22, 0.22):
            p.add(M.cyl(0.055, 0.05, PAD, seg=16, axis="x", at=(tcp - 0.03, sy, sz)), hull=False)
    return a


def pin_tool():
    tcp = TK.TCP["pin_tool"]
    a, p = _tool("pin_tool")
    p.add(M.cyl(0.055, 0.17, BODY, seg=18, axis="x", at=(0.115, 0, 0), bevel=0.01))
    p.add(M.cyl(0.022, tcp - 0.20, "steel", seg=12, axis="x", at=(0.20 + (tcp - 0.20) / 2, 0, 0)))
    p.add(M.box(0.10, 0.07, 0.09, DARK, 0.01, at=(0.10, 0, 0.09)), hull=False)
    return a


def glass_gripper():
    tcp = TK.TCP["glass_gripper"]
    a, p = _tool("glass_gripper")
    p.add(M.box(tcp - 0.10, 0.12, 0.12, BODY, 0.01, at=((tcp - 0.10) / 2 + 0.03, 0, 0)))
    for sy in (-0.35, 0.35):
        p.add(M.box(0.04, 0.04, 0.42, "aluminum", at=(tcp - 0.07, sy, 0)))
        for sz in (-0.18, 0.18):
            p.add(M.cyl(0.06, 0.05, PAD, seg=16, axis="x", at=(tcp - 0.027, sy, sz)), hull=False)
    p.add(M.box(0.04, 0.74, 0.04, "aluminum", at=(tcp - 0.07, 0, 0)))
    return a


def sealer_gun():
    tcp = TK.TCP["sealer_gun"]
    a, p = _tool("sealer_gun")
    p.add(M.cyl(0.04, 0.14, "paint_blue", seg=16, axis="x", at=(0.10, 0, 0)))
    p.add(M.cone(0.022, 0.006, tcp - 0.17, "steel", seg=12, axis="x", at=(0.17 + (tcp - 0.17) / 2, 0, 0)))
    p.add(M.cyl(0.03, 0.16, DARK, seg=12, at=(0.09, 0, 0.11)), hull=False)                  # 카트리지
    return a


def align_tool():
    tcp = TK.TCP["align_tool"]
    a, p = _tool("align_tool")
    p.add(M.box(tcp - 0.06, 0.09, 0.09, BODY, 0.01, at=((tcp - 0.06) / 2 + 0.03, 0, 0)))
    p.add(M.box(0.03, 0.10, 0.10, PAD, at=(tcp - 0.015, 0, 0)))
    return a


def nutrunner():
    """앵글 너트러너. 몸통은 플랜지 방향으로 눕고 스핀들은 +Z 로 선다. 차 밑에 수평으로 넣어 위로 죈다."""
    a, p = _tool("nutrunner")
    nx, nz = TK.NUT_X, TK.NUT_Z
    p.add(M.cyl(0.045, nx - 0.07, BODY, seg=18, axis="x", at=((nx - 0.07) / 2 + 0.03, 0, 0), bevel=0.01))
    p.add(M.box(0.10, 0.09, 0.09, DARK, 0.01, at=(nx, 0, 0)))                                # 앵글 헤드
    p.add(M.cyl(0.022, nz - 0.045, "steel", seg=12, at=(nx, 0, 0.045 + (nz - 0.045) / 2)))    # 스핀들과 소켓
    p.add(M.box(0.12, 0.07, 0.06, DARK, 0.01, at=(0.13, 0, -0.07)), hull=False)
    return a


def wheel_gripper():
    """휠 허브 구멍에 맨드릴을 넣고 타이어 옆면을 패드로 누르는 그리퍼. 휠 윤곽 밖으로 나가지 않는다."""
    tcp = TK.TCP["wheel_gripper"]                          # 플랜지에서 휠 바깥 면까지
    a, p = _tool("wheel_gripper")
    p.add(M.cyl(0.14, 0.10, BODY, seg=20, axis="x", at=(0.08, 0, 0), bevel=0.01))
    p.add(M.cyl(0.055, tcp + 0.08 - 0.13, "steel", seg=16, axis="x", at=((tcp + 0.08 + 0.13) / 2, 0, 0)))   # 맨드릴
    for ang in (90.0, 210.0, 330.0):
        p.add(M.box(0.05, 0.07, 0.34, "aluminum", 0.008, at=(0.155, 0, 0.17)).turn(roll=ang - 90.0))
        p.add(M.cyl(0.05, tcp - 0.185, PAD, seg=14, axis="x", at=((tcp + 0.175) / 2, 0, 0.33)).turn(roll=ang - 90.0),
              hull=False)
    return a


def laser_head():
    a, p = _tool("laser_head")
    p.add(M.box(0.09, 0.10, 0.07, "paint_dark", 0.01, at=(0.055, 0, 0)))
    p.add(M.cyl(0.018, 0.012, "lamp_red", seg=10, axis="x", at=(0.104, 0, 0)), hull=False)
    return a


def crashpad_gripper():
    """도어 개구부로 들어가는 긴 빔. 차량 전방은 플랜지 -Y 쪽이다 (우측 로봇 기준)."""
    a, p = _tool("crashpad_gripper")
    length = TK.CRASHPAD_REACH + 0.5
    p.add(M.box(length, 0.08, 0.10, BODY, 0.01, at=(length / 2 + 0.03, 0, 0)))
    for x in (TK.CRASHPAD_REACH - 0.5, TK.CRASHPAD_REACH + 0.45):
        p.add(M.box(0.06, 0.15, 0.10, DARK, 0.008, at=(x, -0.115, 0)))                      # 뒷면 받침
        p.add(M.box(0.06, 0.06, 0.24, DARK, 0.008, at=(x, -0.07, -0.14)), hull=False)
        p.add(M.box(0.06, 0.34, 0.03, DARK, 0.006, at=(x, -0.27, -0.222)))                  # 밑 받침
    return a


def seat_gripper():
    """시트 쿠션을 앞뒤에서 잡는 패들. 좌우 로봇이 같이 쓴다."""
    a, p = _tool("seat_gripper")
    tip = TK.SEAT_REACH + 0.28                             # 쿠션 폭만 덮는다. 더 길면 콘솔에 닿는다
    p.add(M.box(0.66, 0.08, 0.08, BODY, 0.01, at=(0.36, 0, 0.03)))
    p.add(M.box(0.06, 0.72, 0.06, BODY, 0.01, at=(0.66, 0, 0.03)))
    for sy in (-0.33, 0.33):
        p.add(M.box(tip - 0.66, 0.02, 0.10, DARK, at=((tip + 0.66) / 2, sy, 0.03)))
    return a


def fem_gripper():
    """플랜지 아래로 처지는 행거. 포크로 FEM 밑을 받치고 패드로 앞면을 민다. +Z 가 차량 전방."""
    a, p = _tool("fem_gripper")
    zf = TK.FEM_FLANGE[2]
    p.add(M.box(0.87, 0.10, 0.10, BODY, 0.01, at=(0.465, 0, 0.03)))                          # 기둥
    for x in (zf - 0.75, zf - 0.395):
        p.add(M.box(0.06, 1.24, 0.06, BODY, 0.01, at=(x, 0, 0.03)))
    for sy in (-0.55, 0.55):
        p.add(M.box(0.12, 0.12, 0.09, PAD, at=(zf - 0.75, sy, -0.06)))                       # 앞면 패드
        p.add(M.box(0.02, 0.08, 0.46, DARK, at=(zf - 0.395, sy, -0.21)))                     # 포크
    return a


def headliner_fork():
    """플랜지 아래로 처지는 목과 받침판. +Z 가 삽입 방향이다."""
    a, p = _tool("headliner_fork")
    p.add(M.box(0.50, 0.12, 0.12, BODY, 0.01, at=(0.26, 0, 0)))
    p.add(M.box(0.06, 0.12, 0.70, BODY, 0.01, at=(0.47, 0, 0.31)))
    p.add(M.box(0.08, 0.30, 0.06, BODY, 0.01, at=(0.43, 0, 0.64)))
    p.add(M.box(0.0275, 0.70, 1.83, "aluminum", 0.005, at=(0.37625, 0, 1.535)))
    for sy in (-0.3, 0.3):
        p.add(M.box(0.03, 0.04, 1.83, DARK, at=(0.405, sy, 1.535)), hull=False)
    return a


def assets():
    return [door_gripper(), pin_tool(), glass_gripper(), sealer_gun(), align_tool(), nutrunner(), wheel_gripper(),
            laser_head(), crashpad_gripper(), seat_gripper(), fem_gripper(), headliner_fork()]
