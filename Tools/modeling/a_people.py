"""작업자. 관절마다 파트를 나눠 걷기와 작업 자세를 관절각으로 만든다. 원점은 두 발 사이 바닥, +X 를 본다.

관절은 모두 Y 축 회전이고 음수가 앞으로 드는 방향이다.
"""
import numpy as np

import mesh as M
from asset import Asset

SUIT, VEST, SKIN, GLOVE, BOOT = "uniform", "vest", "skin", "plastic_white", "shoe"
HIP, KNEE, SHOULDER, ELBOW = 0.92, 0.42, 0.38, 0.28
POSES = {              # 파트 이름별 관절각(도)
    "stand": {},
    "work": dict(upper_arm_l=-55.0, upper_arm_r=-55.0, forearm_l=-50.0, forearm_r=-50.0, torso=6.0),
    "work_low": dict(upper_arm_l=-150.0, upper_arm_r=-150.0, forearm_l=-20.0, forearm_r=-20.0, head=-25.0),
}
WALK = dict(thigh=28.0, shin=35.0, upper_arm=22.0, forearm=15.0, stride=1.35)   # 걸음 진폭(도)과 보폭(m)


def _hinge(lo, hi):
    return dict(type="revolute", axis=(0, 1, 0), lo=lo, hi=hi)


def _old_box(sx, sy, sz, at):
    return M.box(sx, sy, sz, at=at).v


def worker():
    a = Asset("worker", kind="worker", poses=POSES, walk=WALK, height=1.76)
    pelvis = a.part("pelvis")
    pelvis.hull(_old_box(0.20, 0.32, 0.16, (0, 0, HIP + 0.06)))
    pelvis.add(M.limb([(HIP - 0.03, 0, 0, 0.098, 0.150), (HIP + 0.05, 0, 0, 0.105, 0.165), (HIP + 0.14, 0, 0, 0.098, 0.150)],
                      SUIT, seg=16, power=2.4), hull=False)
    pelvis.add(M.limb([(HIP + 0.105, 0, 0, 0.103, 0.156), (HIP + 0.145, 0, 0, 0.103, 0.156)], "plastic_black", seg=16,
                      round_ends=False, power=2.4), hull=False)                                       # 벨트
    pelvis.add(M.box(0.012, 0.045, 0.034, "steel", 0.003, at=(0.104, 0, HIP + 0.125)), hull=False)     # 버클

    torso = a.part("torso", "pelvis", pos=(0, 0, HIP + 0.14), joint=_hinge(-20, 45))
    torso.hull(_old_box(0.22, 0.36, 0.44, (0, 0, 0.22)))
    body = [(0.00, 0, 0, 0.096, 0.148), (0.12, 0.004, 0, 0.102, 0.158), (0.27, 0.010, 0, 0.116, 0.180),
            (0.37, 0.004, 0, 0.108, 0.186), (0.43, -0.004, 0, 0.080, 0.150), (0.46, -0.006, 0, 0.058, 0.075)]
    torso.add(M.limb(body, SUIT, seg=18, power=2.3), hull=False)
    vest = [(0.03, 0.002, 0, 0.106, 0.160), (0.12, 0.006, 0, 0.110, 0.166), (0.27, 0.012, 0, 0.124, 0.188),
            (0.37, 0.006, 0, 0.116, 0.192), (0.415, -0.002, 0, 0.094, 0.162)]
    torso.add(M.limb(vest, VEST, seg=18, round_ends=False, power=2.3), hull=False)
    for z0 in (0.13, 0.27):                                # 반사띠
        zs = [z0, z0 + 0.04]
        band = [(z, float(np.interp(z, [v[0] for v in vest], [v[1] for v in vest])), 0,
                 float(np.interp(z, [v[0] for v in vest], [v[3] for v in vest])) + 0.004,
                 float(np.interp(z, [v[0] for v in vest], [v[4] for v in vest])) + 0.004) for z in zs]
        torso.add(M.limb(band, "galvanized", seg=18, round_ends=False, power=2.3), hull=False)
    for sy in (1, -1):                                     # 어깨에서 내려오는 세로 반사띠
        torso.add(M.strip([(0.094, sy * 0.085, 0.045), (0.103, sy * 0.085, 0.12), (0.122, sy * 0.085, 0.27),
                           (0.108, sy * 0.085, 0.37)], 0.034, 0.005, "galvanized", up=(1, 0, 0)), hull=False)
    torso.add(M.strip([(0.108, 0, 0.035), (0.116, 0, 0.12), (0.136, 0, 0.27), (0.122, 0, 0.37), (0.092, 0, 0.412)],
                      0.010, 0.003, "plastic_black", up=(1, 0, 0)), hull=False)                       # 지퍼
    torso.add(M.limb([(0.44, -0.004, 0, 0.050, 0.052), (0.52, 0.004, 0, 0.046, 0.048)], SKIN, seg=12, round_ends=False),
              hull=False)                                                                         # 목
    torso.add(M.torus(0.062, 0.014, SUIT, seg=16, tube_seg=6).scale(1.0, 1.15, 1.0).move(-0.004, 0, 0.455), hull=False)  # 깃

    head = a.part("head", "torso", pos=(0, 0, 0.50), joint=_hinge(-40, 40))
    head.hull(M.sphere(0.10, seg=14, rings=10, at=(0, 0, 0.11), squash=(1.0, 0.86, 1.15)).v)
    skull = M.limb([(0.015, 0.012, 0, 0.062, 0.058), (0.055, 0.016, 0, 0.082, 0.072), (0.11, 0.008, 0, 0.094, 0.080),
                    (0.17, 0.002, 0, 0.092, 0.078), (0.215, 0.0, 0, 0.066, 0.058)], SKIN, seg=18)
    head.add(skull, hull=False)
    head.add(M.soft_box(0.030, 0.026, 0.040, 0.010, SKIN, at=(0.098, 0, 0.098), levels=1), hull=False)   # 코
    for sy in (1, -1):
        head.add(M.soft_box(0.028, 0.012, 0.045, 0.006, SKIN, at=(0.0, sy * 0.082, 0.105), levels=1), hull=False)  # 귀
        head.add(M.sphere(0.011, "plastic_white", seg=8, rings=6, at=(0.082, sy * 0.032, 0.128)), hull=False)        # 눈
        head.add(M.sphere(0.006, "plastic_black", seg=6, rings=4, at=(0.091, sy * 0.032, 0.128)), hull=False)
    head.add(M.box(0.006, 0.040, 0.005, "safety_red", at=(0.092, 0, 0.060)), hull=False)                        # 입
    dome = M.lathe([(0.108, 0.0), (0.110, 0.02), (0.102, 0.06), (0.080, 0.095), (0.045, 0.115), (0.0, 0.122)], seg=20,
                   mat="helmet", crease=60.0, cap=False)
    dome.scale(1.08, 0.94, 1.0).move(0.002, 0, 0.150)
    head.add(dome, hull=False)
    brim = M.slab(0.30, 0.215, 0.010, 0.09, "helmet", seg=5).move(0.020, 0, 0.152)
    head.add(brim, hull=False)
    head.add(M.box(0.014, 0.150, 0.034, "glass", 0.004, at=(0.093, 0, 0.128)), hull=False)                     # 보안경
    for sy in (1, -1):
        head.add(M.box(0.09, 0.004, 0.008, "plastic_black", at=(0.045, sy * 0.079, 0.132)), hull=False)

    for side, sy in (("l", 1), ("r", -1)):
        upper = a.part(f"upper_arm_{side}", "torso", pos=(0, sy * 0.225, SHOULDER), joint=_hinge(-170, 60))
        upper.hull(M.cyl(0.048, ELBOW, seg=10, at=(0, 0, -ELBOW / 2)).v)
        upper.add(M.sphere(0.062, SUIT, seg=14, rings=8, squash=(1.0, 0.95, 1.0)), hull=False)
        upper.add(M.limb([(0.0, 0, 0, 0.056, 0.054), (-0.12, 0, 0, 0.052, 0.050), (-ELBOW, 0, 0, 0.044, 0.042)], SUIT,
                         seg=12), hull=False)
        fore = a.part(f"forearm_{side}", f"upper_arm_{side}", pos=(0, 0, -ELBOW), joint=_hinge(-140, 0))
        fore.hull(M.cyl(0.040, 0.25, seg=10, at=(0, 0, -0.125)).v)
        fore.hull(_old_box(0.09, 0.05, 0.10, (0, 0, -0.30)))
        fore.add(M.limb([(0.0, 0, 0, 0.045, 0.043), (-0.08, 0, 0, 0.043, 0.040), (-0.235, 0, 0, 0.033, 0.030)], SUIT,
                        seg=12), hull=False)
        fore.add(M.limb([(-0.225, 0, 0, 0.037, 0.034), (-0.255, 0, 0, 0.037, 0.034)], GLOVE, seg=12, round_ends=False),
                 hull=False)                                                                     # 장갑 목
        fore.add(M.soft_box(0.085, 0.036, 0.095, 0.016, GLOVE, at=(0.004, 0, -0.300), levels=2), hull=False)
        fore.add(M.soft_box(0.030, 0.026, 0.050, 0.010, GLOVE, at=(0.050, 0, -0.285), levels=1).turn(pitch=0), hull=False)  # 엄지
        thigh = a.part(f"thigh_{side}", "pelvis", pos=(0, sy * 0.09, HIP), joint=_hinge(-110, 40))
        thigh.hull(M.cyl(0.072, KNEE, seg=10, at=(0, 0, -KNEE / 2)).v)
        thigh.add(M.limb([(0.03, 0, 0, 0.086, 0.078), (-0.12, 0, 0, 0.082, 0.074), (-KNEE, 0, 0, 0.062, 0.058)], SUIT,
                         seg=14), hull=False)
        thigh.add(M.box(0.09, 0.012, 0.11, SUIT, 0.004, at=(0.0, sy * 0.074, -0.20)), hull=False)      # 건빵 주머니
        shin = a.part(f"shin_{side}", f"thigh_{side}", pos=(0, 0, -KNEE), joint=_hinge(0, 140))
        shin.hull(M.cyl(0.052, KNEE, seg=10, at=(0, 0, -KNEE / 2)).v)
        shin.hull(_old_box(0.26, 0.10, 0.08, (0.05, 0, -KNEE - 0.04)))
        shin.add(M.limb([(0.0, 0, 0, 0.062, 0.058), (-0.14, -0.006, 0, 0.060, 0.054), (-KNEE + 0.05, 0, 0, 0.046, 0.044)],
                        SUIT, seg=14), hull=False)
        boot = M.soft_box(0.255, 0.098, 0.085, 0.028, BOOT, levels=2)
        boot.v[:, 2] *= 1.0 - 0.38 * np.clip((boot.v[:, 0] - 0.01) / 0.11, 0, 1)                    # 앞코가 낮다
        shin.add(boot.move(0.05, 0, -KNEE - 0.036), hull=False)
        shin.add(M.limb([(-KNEE + 0.10, 0, 0, 0.052, 0.050), (-KNEE + 0.02, 0.004, 0, 0.052, 0.048)], BOOT, seg=12,
                        round_ends=False), hull=False)                                             # 부츠 목
        shin.add(M.slab(0.262, 0.104, 0.016, 0.04, "rubber", at=(0.05, 0, -KNEE - 0.072)), hull=False)  # 밑창
    return a


def assets():
    return [worker()]
