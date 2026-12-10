"""로봇 공구. 원점은 플랜지 면 중심이고 +X 가 플랜지 바깥쪽이다.

치수는 layout/tasks.py 의 작업 정의와 맞춘다. 부품이 닿는 위치는 그쪽의 플랜지 목표에서 나온다.
"""
import math

import kit as K
import mesh as M
import tasks as TK
from asset import Asset

BODY, DARK, PAD = "paint_grey", "steel_dark", "rubber"


def _tool(name):
    a = Asset(f"tool_{name}", kind="tool")
    p = a.part()
    p.add(K.changer(), hull=False)                                                          # 툴 체인저
    return a, p


def door_gripper():
    """도어 외판을 흡착하는 프레임. 컵 네 개와 아래 받침."""
    tcp = TK.TCP["door_gripper"]
    a, p = _tool("door_gripper")
    p.add(K.gearbox(tcp - 0.11, 0.14, 0.14, BODY, at=((tcp - 0.11) / 2 + 0.03, 0, 0)))
    p.add(M.box(0.10, 0.09, 0.05, "paint_blue", 0.008, at=(0.12, 0, 0.095)), hull=False)        # 진공 발생기
    p.add(M.cyl(0.012, 0.03, "steel", seg=8, at=(0.12, 0.02, 0.13)), hull=False)
    for sz in (-0.22, 0.22):
        p.add(K.alu(0.05, 0.86, 0.05, at=(tcp - 0.085, 0, sz)))
    for sy in (-0.40, 0.40):
        p.add(K.alu(0.05, 0.05, 0.50, at=(tcp - 0.085, sy, 0)), hull=False)
        for sz in (-0.22, 0.22):
            p.add(K.cup(0.055, 0.05, PAD, axis="x", at=(tcp - 0.03, sy, sz)), hull=False)
            p.add(K.hose([(0.12, 0.0, 0.11), (0.16, sy * 0.3, sz * 0.5 + 0.06), (tcp - 0.115, sy, sz * 0.9),
                          (tcp - 0.062, sy, sz)]), hull=False)
    for sy in (-0.2, 0.2):                                 # 근접 센서
        p.add(M.cyl(0.009, 0.06, "lamp_amber", seg=8, axis="x", at=(tcp - 0.04, sy, 0.22)), hull=False)
    return a


def pin_tool():
    tcp = TK.TCP["pin_tool"]
    a, p = _tool("pin_tool")
    p.add(K.motor(0.055, 0.17, "x", (0.115, 0, 0), sign=-1, mat="paint_grey"),
          hull=M.cyl(0.055, 0.17, seg=18, axis="x", at=(0.115, 0, 0), bevel=0.01).v)
    p.add(M.cyl(0.022, tcp - 0.20, "steel", seg=12, axis="x", at=(0.20 + (tcp - 0.20) / 2, 0, 0)))
    p.add(M.cyl(0.021, 0.03, "steel_dark", seg=6, axis="x", at=(tcp - 0.016, 0, 0)), hull=False)   # 소켓
    p.add(M.cyl(0.034, 0.02, "steel_dark", seg=14, axis="x", at=(0.21, 0, 0)), hull=False)
    p.add(M.soft_box(0.10, 0.07, 0.09, 0.012, DARK, at=(0.10, 0, 0.09), levels=1), hull=False)
    p.add(K.hose([(0.10, 0, 0.13), (0.06, 0.03, 0.16), (0.02, 0.06, 0.10)], 0.008, "plastic_black"), hull=False)
    return a


def glass_gripper():
    tcp = TK.TCP["glass_gripper"]
    a, p = _tool("glass_gripper")
    p.add(K.gearbox(tcp - 0.10, 0.12, 0.12, BODY, at=((tcp - 0.10) / 2 + 0.03, 0, 0)))
    p.add(M.box(0.09, 0.08, 0.045, "paint_blue", 0.008, at=(0.11, 0, 0.082)), hull=False)
    for sy in (-0.35, 0.35):
        p.add(K.alu(0.04, 0.04, 0.42, at=(tcp - 0.07, sy, 0)))
        for sz in (-0.18, 0.18):
            p.add(K.cup(0.06, 0.05, PAD, axis="x", at=(tcp - 0.027, sy, sz)), hull=False)
            p.add(K.hose([(0.11, 0, 0.10), (0.15, sy * 0.4, sz * 0.5 + 0.05), (tcp - 0.10, sy, sz * 0.9),
                          (tcp - 0.055, sy, sz)]), hull=False)
    p.add(K.alu(0.04, 0.74, 0.04, at=(tcp - 0.07, 0, 0)))
    return a


def sealer_gun():
    tcp = TK.TCP["sealer_gun"]
    a, p = _tool("sealer_gun")
    p.add(M.cyl(0.04, 0.14, "paint_blue", seg=20, axis="x", at=(0.10, 0, 0), bevel=0.006),
          hull=M.cyl(0.04, 0.14, seg=16, axis="x", at=(0.10, 0, 0)).v)
    p.add(M.cone(0.022, 0.006, tcp - 0.17, "steel", seg=12, axis="x", at=(0.17 + (tcp - 0.17) / 2, 0, 0)))
    p.add(M.cyl(0.028, 0.012, "steel_dark", seg=6, axis="x", at=(0.176, 0, 0)), hull=False)
    p.add(M.cyl(0.03, 0.16, "aluminum", seg=14, at=(0.09, 0, 0.11), bevel=0.004), hull=False)                  # 카트리지
    p.add(M.cyl(0.033, 0.02, DARK, seg=14, at=(0.09, 0, 0.195)), hull=False)
    p.add(K.hose([(0.09, 0, 0.205), (0.06, 0.02, 0.24), (0.02, 0.05, 0.18), (0.0, 0.08, 0.10)], 0.009, "plastic_black"), hull=False)
    p.add(M.box(0.05, 0.03, 0.04, DARK, 0.005, at=(0.12, -0.05, 0.0)), hull=False)                             # 도포 센서
    return a


def align_tool():
    tcp = TK.TCP["align_tool"]
    a, p = _tool("align_tool")
    p.add(K.gearbox(tcp - 0.06, 0.09, 0.09, BODY, at=((tcp - 0.06) / 2 + 0.03, 0, 0)))
    p.add(M.soft_box(0.03, 0.10, 0.10, 0.008, PAD, at=(tcp - 0.015, 0, 0), levels=1), hull=M.box(0.03, 0.10, 0.10, at=(tcp - 0.015, 0, 0)).v)
    p.add(M.cyl(0.012, 0.05, "lamp_blue", seg=8, at=(0.12, 0, 0.065)), hull=False)
    return a


def nutrunner():
    """앵글 너트러너. 몸통은 플랜지 방향으로 눕고 스핀들은 +Z 로 선다. 차 밑에 수평으로 넣어 위로 죈다."""
    a, p = _tool("nutrunner")
    nx, nz = TK.NUT_X, TK.NUT_Z
    p.add(K.motor(0.045, nx - 0.07, "x", ((nx - 0.07) / 2 + 0.03, 0, 0), sign=-1, mat="paint_grey"),
          hull=M.cyl(0.045, nx - 0.07, seg=18, axis="x", at=((nx - 0.07) / 2 + 0.03, 0, 0), bevel=0.01).v)
    p.add(M.box(0.10, 0.09, 0.09, DARK, 0.01, at=(nx, 0, 0)))                                # 앵글 헤드
    p.add(M.cyl(0.022, nz - 0.045, "steel", seg=12, at=(nx, 0, 0.045 + (nz - 0.045) / 2)))    # 스핀들과 소켓
    p.add(M.cyl(0.021, 0.035, "steel_dark", seg=6, at=(nx, 0, nz - 0.019)), hull=False)
    p.add(M.soft_box(0.12, 0.07, 0.06, 0.01, DARK, at=(0.13, 0, -0.07), levels=1), hull=False)
    p.add(K.hose([(0.13, 0, -0.10), (0.08, 0.03, -0.13), (0.02, 0.06, -0.08)], 0.008, "plastic_black"), hull=False)
    return a


def wheel_gripper():
    """휠 허브 구멍에 맨드릴을 넣고 타이어 옆면을 패드로 누르는 그리퍼. 휠 윤곽 밖으로 나가지 않는다."""
    tcp = TK.TCP["wheel_gripper"]                          # 플랜지에서 휠 바깥 면까지
    a, p = _tool("wheel_gripper")
    p.add(M.cyl(0.14, 0.10, BODY, seg=28, axis="x", at=(0.08, 0, 0), bevel=0.012),
          hull=M.cyl(0.14, 0.10, seg=20, axis="x", at=(0.08, 0, 0), bevel=0.01).v)
    p.add(M.bolts(0.115, 8, r=0.008, h=0.006, mat="steel", z=0.13).turn(pitch=90.0), hull=False)
    p.add(M.cyl(0.055, tcp + 0.08 - 0.13, "steel", seg=16, axis="x", at=((tcp + 0.08 + 0.13) / 2, 0, 0)))   # 맨드릴
    for ang in (90.0, 210.0, 330.0):
        p.add(M.box(0.05, 0.07, 0.34, "aluminum", 0.008, at=(0.155, 0, 0.17)).turn(roll=ang - 90.0))
        p.add(M.cyl(0.05, tcp - 0.185, PAD, seg=16, axis="x", at=((tcp + 0.175) / 2, 0, 0.33), bevel=0.01).turn(roll=ang - 90.0),
              hull=False)
        p.add(M.cyl(0.022, 0.16, "chrome", seg=10, at=(0.155, 0, 0.10)).turn(roll=ang - 90.0), hull=False)      # 실린더 로드
    return a


def laser_head():
    a, p = _tool("laser_head")
    p.add(M.soft_box(0.09, 0.10, 0.07, 0.012, "paint_dark", at=(0.055, 0, 0), levels=1), hull=M.box(0.09, 0.10, 0.07, at=(0.055, 0, 0)).v)
    p.add(M.cyl(0.022, 0.010, "steel", seg=14, axis="x", at=(0.102, 0, 0)), hull=False)
    p.add(M.cyl(0.016, 0.012, "lamp_red", seg=12, axis="x", at=(0.104, 0, 0)), hull=False)
    p.add(M.box(0.06, 0.004, 0.03, "safety_yellow", at=(0.055, 0.051, 0)), hull=False)
    p.add(K.hose([(0.03, 0, 0.035), (0.02, 0.03, 0.07), (0.0, 0.07, 0.05)], 0.007, "safety_yellow"), hull=False)
    return a


def crashpad_gripper():
    """도어 개구부로 들어가는 긴 빔. 차량 전방은 플랜지 -Y 쪽이다 (우측 로봇 기준)."""
    a, p = _tool("crashpad_gripper")
    length = TK.CRASHPAD_REACH + 0.5
    p.add(K.sq(length, 0.08, 0.10, BODY, at=(length / 2 + 0.03, 0, 0)))
    p.add(K.hose([(0.05, 0, 0.055), (0.4, 0.0, 0.065), (length * 0.6, 0, 0.065), (length - 0.1, 0, 0.055)], 0.007), hull=False)
    for x in (TK.CRASHPAD_REACH - 0.5, TK.CRASHPAD_REACH + 0.45):
        p.add(M.box(0.06, 0.15, 0.10, DARK, 0.008, at=(x, -0.115, 0)))                      # 뒷면 받침
        p.add(M.box(0.06, 0.06, 0.24, DARK, 0.008, at=(x, -0.07, -0.14)), hull=False)
        p.add(M.box(0.06, 0.34, 0.03, DARK, 0.006, at=(x, -0.27, -0.222)))                  # 밑 받침
        p.add(M.box(0.05, 0.30, 0.008, PAD, at=(x, -0.27, -0.204)), hull=False)
        p.add(M.cyl(0.02, 0.10, "aluminum", seg=10, axis="y", at=(x, -0.02, 0.07)), hull=False)                 # 클램프 실린더
    return a


def seat_gripper():
    """시트 쿠션을 앞뒤에서 잡는 패들. 좌우 로봇이 같이 쓴다."""
    a, p = _tool("seat_gripper")
    tip = TK.SEAT_REACH + 0.28                             # 쿠션 폭만 덮는다. 더 길면 콘솔에 닿는다
    p.add(K.sq(0.66, 0.08, 0.08, BODY, at=(0.36, 0, 0.03)))
    p.add(K.sq(0.06, 0.72, 0.06, BODY, at=(0.66, 0, 0.03)))
    for sy in (-0.2, 0.2):                                 # 패들을 여닫는 실린더
        p.add(M.cyl(0.022, 0.24, "aluminum", seg=10, axis="y", at=(0.60, sy, 0.03)), hull=False)
    for sy in (-0.33, 0.33):
        p.add(M.box(tip - 0.66, 0.02, 0.08, DARK, 0.004, at=((tip + 0.66) / 2, sy, 0.04)))
        p.add(M.box(tip - 0.70, 0.006, 0.06, PAD, at=((tip + 0.66) / 2, sy * 0.965, 0.04)), hull=False)
    return a


def fem_gripper():
    """플랜지 아래로 처지는 행거. 포크로 FEM 밑을 받치고 패드로 앞면을 민다. +Z 가 차량 전방."""
    a, p = _tool("fem_gripper")
    zf = TK.FEM_FLANGE[2]
    p.add(K.sq(0.87, 0.10, 0.10, BODY, at=(0.465, 0, 0.03)))                                 # 기둥
    for x in (zf - 0.75, zf - 0.395):
        p.add(K.sq(0.06, 1.24, 0.06, BODY, at=(x, 0, 0.03)))
    for sy in (-0.55, 0.55):
        p.add(M.box(0.12, 0.12, 0.09, PAD, at=(zf - 0.75, sy, -0.06)))                       # 앞면 패드
        p.add(M.box(0.02, 0.08, 0.46, DARK, at=(zf - 0.395, sy, -0.21)))                     # 포크
    return a


def headliner_fork():
    """플랜지 아래로 처지는 목과 받침판. +Z 가 삽입 방향이다."""
    a, p = _tool("headliner_fork")
    p.add(K.sq(0.50, 0.12, 0.12, BODY, at=(0.26, 0, 0)))
    p.add(K.sq(0.06, 0.12, 0.70, BODY, at=(0.47, 0, 0.31)))
    p.add(K.sq(0.08, 0.30, 0.06, BODY, at=(0.43, 0, 0.64)))
    p.add(M.box(0.0275, 0.70, 1.83, "aluminum", 0.005, at=(0.37625, 0, 1.535)))
    for sy in (-0.3, 0.3):
        p.add(M.box(0.03, 0.04, 1.83, DARK, at=(0.405, sy, 1.535)), hull=False)
    return a


def assets():
    return [door_gripper(), pin_tool(), glass_gripper(), sealer_gun(), align_tool(), nutrunner(), wheel_gripper(),
            laser_head(), crashpad_gripper(), seat_gripper(), fem_gripper(), headliner_fork()]
