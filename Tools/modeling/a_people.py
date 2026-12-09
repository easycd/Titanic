"""작업자. 관절마다 파트를 나눠 걷기와 작업 자세를 관절각으로 만든다. 원점은 두 발 사이 바닥, +X 를 본다.

관절은 모두 Y 축 회전이고 음수가 앞으로 드는 방향이다.
"""
import mesh as M
from asset import Asset

SUIT, VEST, SKIN, GLOVE, BOOT = "uniform", "safety_yellow", "skin", "plastic_white", "plastic_black"
HIP, KNEE, SHOULDER, ELBOW = 0.92, 0.42, 0.38, 0.28
POSES = {              # 파트 이름별 관절각(도)
    "stand": {},
    "work": dict(upper_arm_l=-55.0, upper_arm_r=-55.0, forearm_l=-50.0, forearm_r=-50.0, torso=6.0),
    "work_low": dict(upper_arm_l=-150.0, upper_arm_r=-150.0, forearm_l=-20.0, forearm_r=-20.0, head=-25.0),
}
WALK = dict(thigh=28.0, shin=35.0, upper_arm=22.0, forearm=15.0, stride=1.35)   # 걸음 진폭(도)과 보폭(m)


def _hinge(lo, hi):
    return dict(type="revolute", axis=(0, 1, 0), lo=lo, hi=hi)


def worker():
    a = Asset("worker", kind="worker", poses=POSES, walk=WALK, height=1.76)
    pelvis = a.part("pelvis")
    pelvis.add(M.box(0.20, 0.32, 0.16, SUIT, 0.03, at=(0, 0, HIP + 0.06)))
    pelvis.add(M.box(0.21, 0.33, 0.04, "plastic_black", at=(0, 0, HIP + 0.13)), hull=False)        # 벨트

    torso = a.part("torso", "pelvis", pos=(0, 0, HIP + 0.14), joint=_hinge(-20, 45))
    torso.add(M.box(0.22, 0.36, 0.44, SUIT, 0.04, at=(0, 0, 0.22)))
    torso.add(M.box(0.235, 0.375, 0.34, VEST, 0.03, at=(0, 0, 0.23)), hull=False)
    for z in (0.14, 0.30):
        torso.add(M.box(0.24, 0.38, 0.04, "paint_grey", at=(0, 0, z)), hull=False)                 # 반사띠
    torso.add(M.cyl(0.05, 0.06, SKIN, seg=10, at=(0, 0, 0.47)), hull=False)

    head = a.part("head", "torso", pos=(0, 0, 0.50), joint=_hinge(-40, 40))
    head.add(M.sphere(0.10, SKIN, seg=14, rings=10, at=(0, 0, 0.11), squash=(1.0, 0.86, 1.15)))
    head.add(M.sphere(0.115, "plastic_white", seg=14, rings=8, at=(0, 0, 0.16), squash=(1.05, 0.95, 0.75)), hull=False)
    head.add(M.box(0.10, 0.20, 0.015, "plastic_white", at=(0.10, 0, 0.145)), hull=False)           # 안전모 챙
    head.add(M.box(0.02, 0.15, 0.035, "glass_dark", at=(0.095, 0, 0.115)), hull=False)             # 보안경

    for side, sy in (("l", 1), ("r", -1)):
        upper = a.part(f"upper_arm_{side}", "torso", pos=(0, sy * 0.225, SHOULDER), joint=_hinge(-170, 60))
        upper.add(M.sphere(0.058, SUIT, seg=10, rings=6), hull=False)
        upper.add(M.cyl(0.048, ELBOW, SUIT, seg=10, at=(0, 0, -ELBOW / 2)))
        fore = a.part(f"forearm_{side}", f"upper_arm_{side}", pos=(0, 0, -ELBOW), joint=_hinge(-140, 0))
        fore.add(M.cyl(0.040, 0.25, SUIT, seg=10, at=(0, 0, -0.125)))
        fore.add(M.box(0.09, 0.05, 0.10, GLOVE, 0.015, at=(0, 0, -0.30)))
        thigh = a.part(f"thigh_{side}", "pelvis", pos=(0, sy * 0.09, HIP), joint=_hinge(-110, 40))
        thigh.add(M.cyl(0.072, KNEE, SUIT, seg=10, at=(0, 0, -KNEE / 2)))
        shin = a.part(f"shin_{side}", f"thigh_{side}", pos=(0, 0, -KNEE), joint=_hinge(0, 140))
        shin.add(M.cyl(0.052, KNEE, SUIT, seg=10, at=(0, 0, -KNEE / 2)))
        shin.add(M.box(0.26, 0.10, 0.08, BOOT, 0.02, at=(0.05, 0, -KNEE - 0.04)))
    return a


def assets():
    return [worker()]
