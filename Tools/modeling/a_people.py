"""작업자. 관절마다 파트를 나눠 걷기와 작업 자세를 관절각으로 만든다. 원점은 두 발 사이 바닥, +X 를 본다.

관절은 모두 Y 축 회전이고 음수가 앞으로 드는 방향이다. 쉬는 자세에서 팔은 몸에서 조금 벌어지고 팔꿈치가 살짝 굽어 있다.
차림은 근무복 점퍼와 바지, 형광 조끼, 안전모, 면장갑, 안전화다.
"""
import math

import numpy as np
from scipy.spatial import ConvexHull

import mesh as M
from asset import Asset

JACKET, TROUSER, TRIM, VEST, BAND = "workwear", "workwear_dark", "workwear_dark", "vest", "galvanized"
SKIN, HAIR, GLOVE, BOOT, SOLE = "skin", "hair", "plastic_white", "shoe", "plastic_grey"
HIP, KNEE, SHOULDER, ELBOW = 0.92, 0.42, 0.38, 0.28
WAIST = HIP + 0.14                     # 몸통이 굽는 높이
NECK = 0.48                            # 몸통 좌표에서 머리 관절
ARM_Y, ARM_OUT, WRIST = 0.190, 0.026, 0.25   # 어깨 관절의 옆 위치, 팔꿈치가 벌어진 양, 팔뚝 길이
FLOOR = KNEE - HIP                     # 정강이 좌표에서 본 바닥
POSES = {              # 파트 이름별 관절각(도)
    "stand": {},
    "work": dict(upper_arm_l=-55.0, upper_arm_r=-55.0, forearm_l=-50.0, forearm_r=-50.0, torso=6.0),
    "work_low": dict(upper_arm_l=-150.0, upper_arm_r=-150.0, forearm_l=-20.0, forearm_r=-20.0, head=-25.0),
}
WALK = dict(thigh=28.0, shin=35.0, upper_arm=22.0, forearm=15.0, stride=1.35)   # 걸음 진폭(도)과 보폭(m)


def _hinge(lo, hi):
    return dict(type="revolute", axis=(0, 1, 0), lo=lo, hi=hi)


def _box(sx, sy, sz, at):
    return M.box(sx, sy, sz, at=at).v


def _solid(pts, mat, crease=50.0):
    """점들을 감싸는 볼록한 덩어리."""
    pts = np.asarray(pts, float)
    hull = ConvexHull(pts)
    tris = []
    for (a, b, c), eq in zip(hull.simplices, hull.equations):
        out = np.cross(pts[b] - pts[a], pts[c] - pts[a]) @ eq[:3] > 0
        tris.append((a, b, c) if out else (a, c, b))
    return M.from_polys(pts, tris, mat, crease)


def _at(stations, z):
    """단면 목록을 z 에서 보간한 (cx, cy, rx, ry)."""
    zs = [s[0] for s in stations]
    order = np.argsort(zs)
    return tuple(float(np.interp(z, np.asarray(zs)[order], np.asarray([s[k] for s in stations])[order])) for k in (1, 2, 3, 4))


def _wrap(stations, z0, z1, grow, mat, seg, power, n=2):
    """몸통을 따라 두른 띠. 단면을 grow 만큼 키운다."""
    st = []
    for z in np.linspace(z0, z1, n):
        cx, cy, rx, ry = _at(stations, float(z))
        st.append((float(z), cx, cy, rx + grow, ry + grow))
    return M.limb(st, mat, seg=seg, round_ends=False, power=power)


def _ring_yz(x, w, z0, z1, n=16, p=3.0):
    """YZ 평면의 둥근 사각형 고리 (+X 에서 볼 때 반시계)."""
    zc, hh = (z0 + z1) / 2, (z1 - z0) / 2
    out = []
    for i in range(n):
        a = 2 * math.pi * i / n
        c, s = math.cos(a), math.sin(a)
        out.append((x, w * math.copysign(abs(c) ** (2 / p), c), zc + hh * math.copysign(abs(s) ** (2 / p), s)))
    return out


# ---------------------------------------------------------------- 몸
def _pelvis(a):
    p = a.part("pelvis")
    p.hull(_box(0.20, 0.32, 0.16, (0, 0, HIP + 0.06)))
    hips = [(HIP - 0.075, 0.0, 0, 0.098, 0.146), (HIP - 0.02, -0.006, 0, 0.112, 0.168), (HIP + 0.06, -0.006, 0, 0.110, 0.164),
            (WAIST, 0.0, 0, 0.100, 0.150)]
    p.add(M.limb(hips, TROUSER, seg=20, power=2.5), hull=False)
    p.add(_wrap(hips, HIP + 0.095, HIP + 0.135, 0.004, "plastic_black", 20, 2.5), hull=False)          # 벨트
    p.add(M.box(0.012, 0.046, 0.036, "steel", 0.003, at=(0.108, 0, HIP + 0.115)), hull=False)


def _torso(a):
    t = a.part("torso", "pelvis", pos=(0, 0, WAIST), joint=_hinge(-20, 45))
    t.hull(_box(0.22, 0.36, 0.44, (0, 0, 0.22)))
    body = [(-0.035, 0.000, 0, 0.108, 0.160), (0.03, 0.002, 0, 0.110, 0.160), (0.12, 0.006, 0, 0.114, 0.164),
            (0.22, 0.012, 0, 0.124, 0.174), (0.30, 0.012, 0, 0.126, 0.180), (0.37, 0.004, 0, 0.112, 0.176),
            (0.42, -0.004, 0, 0.088, 0.132), (0.455, -0.008, 0, 0.064, 0.078)]
    seg, power = 22, 2.4
    t.add(M.limb(body, JACKET, seg=seg, power=power), hull=False)
    t.add(_wrap(body, -0.035, 0.015, 0.004, TRIM, seg, power), hull=False)                             # 점퍼 밑단
    vest = [(z, cx, cy, rx + 0.008, ry + 0.006) for z, cx, cy, rx, ry in body[1:6]] + [(0.415, -0.002, 0, 0.100, 0.146)]
    t.add(M.limb(vest, VEST, seg=seg, round_ends=False, power=power), hull=False)
    for z in (0.09, 0.235):                                # 가로 반사띠
        t.add(_wrap(vest, z, z + 0.045, 0.002, BAND, seg, power, n=3), hull=False)

    def front(z, y, lift):                                 # 조끼 앞면 위의 점
        cx, _, rx, ry = _at(vest, z)
        return (cx + rx * (1.0 - min(abs(y) / ry, 0.98) ** power) ** (1.0 / power) + lift, y, z)

    for sy in (1, -1):                                     # 어깨에서 내려오는 세로 반사띠, 앞뒤
        zs = (0.05, 0.12, 0.22, 0.30, 0.37, 0.405)
        t.add(M.strip([front(z, sy * 0.080, 0.002) for z in zs], 0.038, 0.004, BAND, up=(1, 0, 0)), hull=False)
        back = [(2 * _at(vest, z)[0] - q[0], q[1], q[2]) for z in zs for q in [front(z, sy * 0.080, 0.002)]]
        t.add(M.strip(back[::-1], 0.038, 0.004, BAND, up=(-1, 0, 0)), hull=False)
    t.add(M.strip([front(z, 0.0, 0.0005) for z in (0.035, 0.12, 0.22, 0.30, 0.37, 0.41)], 0.012, 0.004, "plastic_black",
                  up=(1, 0, 0)), hull=False)                                                           # 지퍼
    q = front(0.335, 0.088, 0.002)
    t.add(M.box(0.004, 0.056, 0.036, "paint_white", 0.001, at=q), hull=False)                         # 이름표
    t.add(M.box(0.005, 0.056, 0.010, "paint_navy", at=(q[0] + 0.0005, q[1], q[2] + 0.013)), hull=False)
    t.add(M.limb([(0.43, -0.006, 0, 0.066, 0.072), (0.475, -0.004, 0, 0.062, 0.066)], JACKET, seg=16, round_ends=False),
          hull=False)                                                                                  # 깃
    t.add(M.limb([(0.44, -0.004, 0, 0.052, 0.054), (NECK + 0.03, 0.004, 0, 0.048, 0.050)], SKIN, seg=14, round_ends=False),
          hull=False)                                                                                  # 목


def _head(a):
    h = a.part("head", "torso", pos=(0, 0, NECK), joint=_hinge(-40, 40))
    h.hull(M.sphere(0.10, seg=14, rings=10, at=(0, 0, 0.11), squash=(1.0, 0.86, 1.15)).v)
    skull = [(0.004, 0.022, 0, 0.040, 0.036), (0.028, 0.016, 0, 0.066, 0.056), (0.062, 0.010, 0, 0.082, 0.068),
             (0.100, 0.006, 0, 0.090, 0.074), (0.140, 0.004, 0, 0.094, 0.077), (0.180, 0.000, 0, 0.094, 0.077),
             (0.210, -0.004, 0, 0.082, 0.068), (0.228, -0.006, 0, 0.055, 0.046)]
    h.add(M.limb(skull, SKIN, seg=22, power=2.2), hull=False)
    hair = [(0.060, -0.030, 0, 0.074, 0.070), (0.100, -0.024, 0, 0.086, 0.078), (0.150, -0.020, 0, 0.092, 0.081),
            (0.200, -0.016, 0, 0.088, 0.074)]
    h.add(M.limb(hair, HAIR, seg=18, power=2.2), hull=False)

    # 코, 눈, 눈썹, 입, 귀
    h.add(_solid([(0.094, 0, 0.146), (0.096, 0.007, 0.140), (0.096, -0.007, 0.140), (0.096, 0.017, 0.094), (0.096, -0.017, 0.094),
                  (0.116, 0.008, 0.100), (0.116, -0.008, 0.100), (0.118, 0, 0.105), (0.107, 0.005, 0.128), (0.107, -0.005, 0.128),
                  (0.100, 0, 0.088)], SKIN, crease=80.0), hull=False)
    for sy in (1, -1):
        h.add(M.sphere(0.0125, "plastic_white", seg=10, rings=6, at=(0.0815, sy * 0.033, 0.133), squash=(0.9, 1.25, 0.66)), hull=False)
        h.add(M.sphere(0.0064, "plastic_black", seg=8, rings=5, at=(0.0905, sy * 0.033, 0.1325), squash=(0.5, 1.0, 1.0)), hull=False)
        h.add(_solid([(0.088, sy * 0.016, 0.139), (0.0955, sy * 0.033, 0.1385), (0.088, sy * 0.050, 0.138), (0.088, sy * 0.016, 0.146),
                      (0.094, sy * 0.033, 0.146), (0.087, sy * 0.050, 0.145)], SKIN, crease=80.0), hull=False)   # 윗눈꺼풀
        h.add(_solid([(0.094, sy * 0.014, 0.150), (0.097, sy * 0.030, 0.154), (0.093, sy * 0.050, 0.149), (0.094, sy * 0.014, 0.145),
                      (0.097, sy * 0.030, 0.148), (0.092, sy * 0.050, 0.145), (0.090, sy * 0.032, 0.150)], HAIR), hull=False)
        h.add(_solid([(-0.012, sy * 0.074, 0.098), (0.010, sy * 0.076, 0.104), (0.012, sy * 0.078, 0.140), (-0.010, sy * 0.076, 0.148),
                      (-0.020, sy * 0.076, 0.125), (-0.004, sy * 0.090, 0.108), (0.002, sy * 0.092, 0.138), (-0.014, sy * 0.091, 0.132)],
                     SKIN, crease=80.0), hull=False)
    h.add(_solid([(0.089, 0.022, 0.062), (0.089, -0.022, 0.062), (0.0935, 0.011, 0.0655), (0.0935, -0.011, 0.0655),
                  (0.0935, 0.011, 0.0585), (0.0935, -0.011, 0.0585), (0.0925, 0, 0.067), (0.0925, 0, 0.057)], "lip"), hull=False)

    # 안전모: 통, 둘레 테, 앞 챙, 등줄기, 턱끈
    cx, z0 = -0.006, 0.158
    dome = M.lathe([(0.113, 0.0), (0.115, 0.022), (0.109, 0.056), (0.092, 0.090), (0.058, 0.113), (0.0, 0.122)], seg=24,
                   mat="helmet", crease=60.0, cap=False)
    h.add(dome.scale(1.10, 0.97, 1.0).move(cx, 0, z0), hull=False)
    h.add(M.torus(0.113, 0.007, "helmet", seg=24, tube_seg=6).scale(1.10, 0.97, 1.0).move(cx, 0, z0 + 0.002), hull=False)
    h.add(_solid([(0.085, 0.085, z0), (0.085, -0.085, z0), (0.150, 0.050, z0 - 0.010), (0.150, -0.050, z0 - 0.010),
                  (0.160, 0, z0 - 0.012), (0.085, 0.085, z0 + 0.008), (0.085, -0.085, z0 + 0.008), (0.150, 0.048, z0 - 0.004),
                  (0.150, -0.048, z0 - 0.004), (0.158, 0, z0 - 0.006)], "helmet", crease=40.0), hull=False)
    h.add(M.box(0.004, 0.040, 0.022, "paint_navy", 0.001, at=(cx + 0.1235, 0, z0 + 0.036)).turn(pitch=0), hull=False)   # 앞 표지
    for sy in (1, -1):
        h.add(M.pipe([(cx + 0.01, sy * 0.106, z0), (0.012, sy * 0.082, 0.085), (0.030, sy * 0.050, 0.018), (0.034, 0, 0.004)],
                     0.0035, "plastic_black", seg=5), hull=False)


def _arm(a, side, sy):
    up = a.part(f"upper_arm_{side}", "torso", pos=(0, sy * ARM_Y, SHOULDER), joint=_hinge(-170, 60))
    up.hull(M.cyl(0.048, ELBOW, seg=10, at=(0, 0, -ELBOW / 2)).v)
    up.add(M.sphere(0.060, JACKET, seg=16, rings=10, at=(0, 0, -0.014), squash=(1.0, 0.95, 0.85)), hull=False)
    up.add(M.limb([(-0.01, 0, 0, 0.056, 0.054), (-0.10, 0.002, sy * 0.009, 0.057, 0.054), (-0.20, 0.0, sy * 0.019, 0.053, 0.050),
                   (-ELBOW, 0.0, sy * ARM_OUT, 0.049, 0.046)], JACKET, seg=16), hull=False)

    fo = a.part(f"forearm_{side}", f"upper_arm_{side}", pos=(0, sy * ARM_OUT, -ELBOW), joint=_hinge(-140, 0))
    fo.hull(M.cyl(0.040, 0.25, seg=10, at=(0, 0, -0.125)).v)
    fo.hull(_box(0.09, 0.05, 0.10, (0.03, 0, -0.30)))
    wx = 0.040                                             # 손목이 앞으로 나온 양 (쉬는 자세의 굽힘)
    fo.add(M.sphere(0.050, JACKET, seg=14, rings=8), hull=False)
    sleeve = [(0.0, 0, 0, 0.050, 0.047), (-0.08, wx * 0.3, 0, 0.049, 0.045), (-0.19, wx * 0.76, 0, 0.042, 0.038),
              (-WRIST + 0.02, wx * 0.92, 0, 0.040, 0.036)]
    fo.add(M.limb(sleeve, JACKET, seg=16), hull=False)
    fo.add(M.limb([(-WRIST + 0.045, wx * 0.84, 0, 0.043, 0.039), (-WRIST + 0.012, wx * 0.96, 0, 0.042, 0.038)], TRIM, seg=16,
                  round_ends=False), hull=False)                                                       # 소매 끝
    fo.add(M.limb([(-WRIST + 0.02, wx * 0.94, 0, 0.034, 0.028), (-WRIST - 0.02, wx * 1.05, 0, 0.033, 0.026)], GLOVE, seg=14,
                  round_ends=False), hull=False)                                                       # 장갑 목
    # 손: 손바닥이 몸쪽을 본다. 손가락은 앞으로 살짝 말린다
    x, z = wx * 1.08, -WRIST - 0.02
    palm = [(x - 0.036, y, zz) for y in (-0.014, 0.014) for zz in (z, z - 0.085)] + \
           [(x + 0.040, y, zz) for y in (-0.016, 0.016) for zz in (z + 0.004, z - 0.090)] + \
           [(x, y, z - 0.094) for y in (-0.017, 0.017)]
    fo.add(_solid(palm, GLOVE, crease=60.0), hull=False)
    for k in range(4):                                     # 검지부터 새끼손가락
        fx = x + 0.030 - k * 0.021
        ln = (0.072, 0.080, 0.074, 0.058)[k]
        path = [(fx, 0, z - 0.086), (fx + 0.006, sy * -0.004, z - 0.086 - ln * 0.5), (fx + 0.018, sy * -0.012, z - 0.086 - ln)]
        fo.add(M.pipe(path, 0.0098, GLOVE, seg=6), hull=False)
        fo.add(M.sphere(0.0105, GLOVE, seg=6, rings=4, at=path[-1]), hull=False)
    thumb = [(x + 0.034, sy * -0.004, z - 0.020), (x + 0.056, sy * -0.012, z - 0.050), (x + 0.060, sy * -0.016, z - 0.078)]
    fo.add(M.pipe(thumb, 0.0115, GLOVE, seg=6), hull=False)
    fo.add(M.sphere(0.012, GLOVE, seg=6, rings=4, at=thumb[-1]), hull=False)


def _leg(a, side, sy):
    th = a.part(f"thigh_{side}", "pelvis", pos=(0, sy * 0.09, HIP), joint=_hinge(-110, 40))
    th.hull(M.cyl(0.072, KNEE, seg=10, at=(0, 0, -KNEE / 2)).v)
    th.add(M.limb([(0.04, 0, 0, 0.094, 0.084), (-0.10, 0.004, 0, 0.092, 0.082), (-0.26, 0.004, 0, 0.078, 0.070),
                   (-KNEE, 0.002, 0, 0.068, 0.064)], TROUSER, seg=18, power=2.2), hull=False)
    th.add(M.box(0.085, 0.010, 0.105, TROUSER, 0.004, at=(0.0, sy * 0.080, -0.20)), hull=False)        # 건빵 주머니
    th.add(M.box(0.089, 0.012, 0.030, TROUSER, 0.004, at=(0.0, sy * 0.081, -0.158)), hull=False)

    sh = a.part(f"shin_{side}", f"thigh_{side}", pos=(0, 0, -KNEE), joint=_hinge(0, 140))
    sh.hull(M.cyl(0.052, KNEE, seg=10, at=(0, 0, -KNEE / 2)).v)
    sh.hull(_box(0.26, 0.10, 0.08, (0.05, 0, FLOOR + 0.04)))
    sh.add(M.sphere(0.068, TROUSER, seg=14, rings=8, squash=(1.0, 0.94, 1.0)), hull=False)
    sh.add(M.limb([(0.0, 0.002, 0, 0.067, 0.063), (-0.12, -0.008, 0, 0.070, 0.063), (-0.28, -0.004, 0, 0.060, 0.056),
                   (FLOOR + 0.125, 0.0, 0, 0.058, 0.054)], TROUSER, seg=18, power=2.2), hull=False)
    sh.add(M.limb([(FLOOR + 0.15, -0.002, 0, 0.050, 0.046), (FLOOR + 0.06, 0.0, 0, 0.050, 0.047)], BOOT, seg=14, round_ends=False),
           hull=False)                                                                                 # 안전화 목
    upper = [(-0.082, 0.030, 0.014, 0.074), (-0.062, 0.045, 0.014, 0.098), (-0.010, 0.051, 0.014, 0.112), (0.060, 0.055, 0.014, 0.088),
             (0.120, 0.057, 0.014, 0.070), (0.170, 0.052, 0.014, 0.060), (0.198, 0.034, 0.016, 0.046)]
    sh.add(M.loft([_ring_yz(x, w, FLOOR + z0, FLOOR + z1) for x, w, z0, z1 in upper], BOOT, crease=60.0), hull=False)
    sole = [(x - (0.004 if i == 0 else 0) + (0.004 if i == len(upper) - 1 else 0), w + 0.004, 0.0, 0.018) for i, (x, w, _, _) in enumerate(upper)]
    sh.add(M.loft([_ring_yz(x, w, FLOOR + z0, FLOOR + z1, p=5.0) for x, w, z0, z1 in sole], SOLE, crease=40.0), hull=False)
    sh.add(M.strip([(0.030, 0, FLOOR + 0.100), (0.075, 0, FLOOR + 0.084), (0.115, 0, FLOOR + 0.071)], 0.044, 0.004, "plastic_black",
                   up=(0.3, 0, 1)), hull=False)                                                        # 끈 덮개


def worker():
    a = Asset("worker", kind="worker", poses=POSES, walk=WALK, height=1.76)
    _pelvis(a)
    _torso(a)
    _head(a)
    for side, sy in (("l", 1), ("r", -1)):
        _arm(a, side, sy)
        _leg(a, side, sy)
    return a


def assets():
    return [worker()]
