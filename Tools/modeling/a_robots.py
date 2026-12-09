"""산업용 로봇. 6축 수직 다관절이며 치수는 layout/equip.py 의 ROBOT_SPEC 을 따른다."""
import equip as E
import mesh as M
from asset import Asset

BODY, DARK, METAL = "robot_yellow", "plastic_black", "steel_dark"


def robot(model):
    s = E.ROBOT_SPEC[model]
    d1, a1, a2, a3, d4, d6 = s["d1"], s["a1"], s["a2"], s["a3"], s["d4"], s["d6"]
    k = s["base"] / 0.9                    # 굵기 배율
    lim = E.JOINT_LIMITS
    a = Asset(f"robot_{model}", kind="robot", model=model, **{n: s[n] for n in ("d1", "a1", "a2", "a3", "d4", "d6")})

    def joint(i):
        axis = [(0, 0, 1), (0, 1, 0), (0, 1, 0), (1, 0, 0), (0, 1, 0), (1, 0, 0)][i]
        return dict(type="revolute", axis=axis, lo=lim[i][0], hi=lim[i][1])

    # 베이스
    p = a.part("base")
    p.add(M.slab(0.9 * k, 0.9 * k, 0.05 * k, 0.08 * k, METAL, at=(0, 0, 0.025 * k)))
    p.add(M.cyl(0.36 * k, 0.26 * k, BODY, seg=28, at=(0, 0, 0.18 * k), bevel=0.02 * k))
    p.add(M.box(0.3 * k, 0.34 * k, 0.2 * k, DARK, 0.02 * k, at=(-0.42 * k, 0, 0.16 * k)))

    # J1: 선회 몸통
    z0 = 0.31 * k
    p = a.part("j1", "base", joint=joint(0))
    p.add(M.cyl(0.34 * k, 0.12 * k, DARK, seg=28, at=(0, 0, z0 + 0.06 * k)))
    p.add(M.loft([
        [(-0.30 * k, -0.27 * k, z0 + 0.12 * k), (0.30 * k, -0.27 * k, z0 + 0.12 * k),
         (0.30 * k, 0.27 * k, z0 + 0.12 * k), (-0.30 * k, 0.27 * k, z0 + 0.12 * k)],
        [(a1 - 0.30 * k, -0.20 * k, d1 - 0.05 * k), (a1 + 0.22 * k, -0.20 * k, d1 - 0.05 * k),
         (a1 + 0.22 * k, 0.20 * k, d1 - 0.05 * k), (a1 - 0.30 * k, 0.20 * k, d1 - 0.05 * k)],
    ], BODY, crease=30))
    p.add(M.cyl(0.24 * k, 0.44 * k, BODY, seg=24, axis="y", at=(a1, 0, d1), bevel=0.02 * k))
    p.add(M.cyl(0.13 * k, 0.30 * k, DARK, seg=18, axis="y", at=(a1, -0.36 * k, d1)))          # J2 모터
    p.add(M.cyl(0.12 * k, 0.34 * k, DARK, seg=18, at=(-0.16 * k, 0.12 * k, z0 + 0.36 * k)))    # J1 모터

    # J2: 상완
    p = a.part("j2", "j1", pos=(a1, 0, d1), joint=joint(1))
    yo = 0.27 * k
    p.add(M.cyl(0.21 * k, 0.12 * k, BODY, seg=24, axis="y", at=(0, yo, 0)))
    p.add(M.cyl(0.18 * k, 0.12 * k, BODY, seg=24, axis="y", at=(0, yo, a2)))
    p.add(M.loft([
        [(-0.17 * k, yo - 0.06 * k, 0), (0.17 * k, yo - 0.06 * k, 0), (0.17 * k, yo + 0.06 * k, 0),
         (-0.17 * k, yo + 0.06 * k, 0)],
        [(-0.13 * k, yo - 0.06 * k, a2), (0.13 * k, yo - 0.06 * k, a2), (0.13 * k, yo + 0.06 * k, a2),
         (-0.13 * k, yo + 0.06 * k, a2)],
    ], BODY, crease=30))
    if model == "r300":                                   # 밸런서
        p.add(M.cyl(0.09, 0.75, METAL, seg=16, at=(-0.24, yo, 0.42)), hull=False)
        p.hull_box(0.2, 0.2, 0.8, at=(-0.24, yo, 0.42))

    # J3: 팔꿈치 하우징
    p = a.part("j3", "j2", pos=(0, 0, a2), joint=joint(2))
    p.add(M.cyl(0.19 * k, 0.40 * k, BODY, seg=24, axis="y", at=(0, 0, 0), bevel=0.02 * k))
    p.add(M.box(0.52 * k, 0.34 * k, 0.34 * k, BODY, 0.04 * k, at=(0.06 * k, 0, a3)))
    p.add(M.cyl(0.10 * k, 0.30 * k, DARK, seg=16, axis="x", at=(-0.34 * k, 0.09 * k, a3)))    # J4 모터
    p.add(M.cyl(0.10 * k, 0.30 * k, DARK, seg=16, axis="x", at=(-0.34 * k, -0.09 * k, a3)))
    x4 = 0.32 * k

    # J4: 전완
    p = a.part("j4", "j3", pos=(x4, 0, a3), joint=joint(3))
    ln = d4 - x4
    p.add(M.cone(0.15 * k, 0.11 * k, ln - 0.16 * k, BODY, seg=20, axis="x", at=((ln - 0.16 * k) / 2, 0, 0)))
    p.add(M.box(0.20 * k, 0.07 * k, 0.24 * k, BODY, 0.02 * k, at=(ln - 0.02 * k, 0.125 * k, 0)))   # 손목 요크
    p.add(M.box(0.20 * k, 0.07 * k, 0.24 * k, BODY, 0.02 * k, at=(ln - 0.02 * k, -0.125 * k, 0)))

    # J5: 손목
    p = a.part("j5", "j4", pos=(ln, 0, 0), joint=joint(4))
    p.add(M.cyl(0.10 * k, 0.18 * k, DARK, seg=18, axis="y"))
    p.add(M.cyl(0.085 * k, d6 - 0.03 * k, DARK, seg=18, axis="x", at=((d6 - 0.03 * k) / 2 + 0.01, 0, 0)))

    # J6: 플랜지
    p = a.part("j6", "j5", pos=(d6, 0, 0), joint=joint(5))
    p.add(M.cyl(0.09 * k, 0.03 * k, "steel", seg=20, axis="x", at=(-0.015 * k, 0, 0)))
    return a


def carriage():
    """주행축 위에서 로봇을 받치는 대차."""
    a = Asset("robot_carriage")
    p = a.part()
    p.add(M.box(1.3, 1.15, 0.10, "steel_dark", 0.015, at=(0, 0, -0.05)))
    for sx in (-0.45, 0.45):
        for sy in (-0.42, 0.42):
            p.add(M.box(0.24, 0.12, 0.10, "steel", 0.01, at=(sx, sy, -0.14)), hull=False)
    p.add(M.box(0.30, 0.20, 0.22, "plastic_black", 0.02, at=(-0.48, 0, 0.11)), hull=False)     # 주행 모터
    p.hull_box(0.30, 0.20, 0.22, at=(-0.48, 0, 0.11))
    return a


def track(length):
    """로봇 주행축. 원점은 주행 구간 중앙의 바닥. 로봇 베이스는 위로 H_TRACK 만큼 뜬다."""
    a = Asset("robot_track", length=length)
    total = length + 1.6
    p = a.part()
    p.add(M.box(total, 1.0, 0.06, "steel_dark", 0.01, at=(0, 0, 0.03)))
    for sy in (-0.42, 0.42):
        p.add(M.box(total, 0.10, 0.10, "steel", 0.008, at=(0, sy, 0.11)))
        p.add(M.box(total - 0.1, 0.045, 0.035, "chrome", at=(0, sy, 0.1775)), hull=False)
    p.add(M.box(total - 0.3, 0.06, 0.05, "steel", at=(0, 0.0, 0.085)), hull=False)             # 랙 기어
    p.add(M.box(total - 0.4, 0.22, 0.10, "plastic_black", 0.02, at=(0, -0.66, 0.05)))          # 케이블 베어
    for sx in (-total / 2 + 0.06, total / 2 - 0.06):                                           # 스토퍼
        p.add(M.box(0.10, 0.9, 0.22, "safety_yellow", 0.01, at=(sx, 0, 0.17)))
    return a


def riser(h):
    a = Asset("robot_riser", height=h)
    p = a.part()
    p.add(M.slab(1.0, 1.0, 0.04, 0.06, "steel_dark", at=(0, 0, 0.02)))
    p.add(M.box(0.7, 0.7, h - 0.08, "paint_grey", 0.03, at=(0, 0, h / 2)))
    p.add(M.slab(0.95, 0.95, 0.04, 0.06, "steel_dark", at=(0, 0, h - 0.02)))
    return a


def assets():
    out = [robot(m) for m in ("r300", "r80", "r20")]
    out += [carriage(), track(E.TRACK_LEN), riser(0.6), riser(0.5).__class__ and _named(riser(0.5), "robot_riser_low")]
    return out


def _named(a, name):
    a.name = name
    return a
