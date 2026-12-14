"""야적장 물류: 운전 작업자를 공장으로 태워 가는 셔틀. 원점은 바닥 중심이고 +X 가 앞이다.

주차 로봇은 공장 안에서 쓰는 것(a_carriers.parking_robot)을, 야적장에 세우는 차는 a_vehicle.yard_car 를 쓴다.
"""
import math

import mesh as M
from asset import Asset



def _side(profile, width, mat, crease=35.0):
    """옆모습 (x, z) 을 폭 width 로 밀어낸 덩어리."""
    return M.extrude(profile, width, mat, crease).turn(roll=90.0).move(y=width / 2)


def shuttle():
    """운전 작업자를 공장으로 태워 가는 전기 셔틀. 유리가 짙어 안은 보이지 않는다."""
    a = Asset("shuttle", kind="logistics", seats=6, length=4.7, width=1.84, height=2.0)
    b = a.part("body")
    w = 1.84
    prof = [(-2.35, 0.36), (2.15, 0.36), (2.35, 0.56), (2.35, 0.98), (1.78, 1.14), (1.22, 1.98), (-2.22, 1.98), (-2.35, 1.82)]
    b.add(_side(prof, w, "paint_white"), hull=False)
    b.hull_box(4.70, w, 0.80, at=(0, 0, 0.76))
    b.hull_box(3.50, w, 0.84, at=(-0.55, 0, 1.56))
    b.add(M.box(4.60, w + 0.02, 0.12, "paint_blue", at=(-0.02, 0, 0.90)), hull=False)                 # 옆 띠
    b.add(M.box(4.72, w + 0.03, 0.16, "plastic_black", at=(0, 0, 0.42)), hull=False)                  # 아랫단
    for sy in (-1, 1):
        for x0, x1 in ((0.55, 1.30), (-0.45, 0.45), (-1.45, -0.55), (-2.15, -1.55)):                  # 옆 유리
            b.add(M.box(x1 - x0, 0.02, 0.56, "glass_dark", at=((x0 + x1) / 2, sy * (w / 2 + 0.004), 1.52)), hull=False)
        b.add(M.box(0.03, 0.02, 0.86, "plastic_black", at=(-0.50, sy * (w / 2 + 0.006), 1.38)), hull=False)   # 미닫이문 틈
        for x in (-1.45, 1.45):
            b.add(M.cyl(0.33, 0.22, "tire", seg=14, axis="y", at=(x, sy * (w / 2 - 0.12), 0.33)), hull=False)
            b.add(M.cyl(0.19, 0.03, "aluminum", seg=10, axis="y", at=(x, sy * (w / 2 - 0.005), 0.33)), hull=False)
        b.add(M.box(0.04, 0.30, 0.10, "lamp_white", at=(2.34, sy * 0.62, 0.84)), hull=False)
        b.add(M.box(0.04, 0.10, 0.42, "lamp_red", at=(-2.34, sy * 0.80, 1.30)), hull=False)
    ang = math.degrees(math.atan2(1.98 - 1.14, 1.78 - 1.22))                                          # 앞유리
    b.add(M.box(0.92, w - 0.20, 0.02, "glass_dark").turn(pitch=ang).move(1.50, 0, 1.57), hull=False)
    b.add(M.box(0.02, w - 0.30, 0.52, "glass_dark", at=(-2.305, 0, 1.56)).turn(pitch=0.0), hull=False)
    b.add(M.box(0.9, 0.5, 0.05, "lamp_amber", at=(0.2, 0, 2.0)), hull=False)                          # 지붕 표시등
    return a


def assets():
    return [shuttle()]
