"""산업용 로봇. 6축 수직 다관절이며 치수는 layout/equip.py 의 ROBOT_SPEC 을 따른다."""
import equip as E
import facility as F
import kit as K
import mesh as M
from asset import Asset

BODY, DARK, METAL = "robot_yellow", "plastic_black", "steel_dark"


def _motor(r, ln, axis, at, sign=1):
    """서보 모터: 몸통, 냉각 핀, 뒤 덮개, 커넥터. sign 은 축 방향에서 덮개가 붙는 쪽."""
    m = M.cyl(r * 0.96, ln * 0.80, DARK, seg=20, axis="z", at=(0, 0, -sign * ln * 0.10), bevel=r * 0.08)
    for i in range(5):
        m.add(M.tube(r, r * 0.9, ln * 0.035, DARK, seg=20, at=(0, 0, sign * ln * (-0.38 + 0.11 * i))))
    m.add(M.cyl(r * 0.90, ln * 0.20, "safety_red", seg=20, at=(0, 0, sign * ln * 0.40), bevel=r * 0.15))   # 엔코더 덮개
    m.add(M.box(r * 0.9, r * 0.7, r * 0.7, METAL, r * 0.1, at=(r * 0.95, 0, sign * ln * 0.12)))             # 커넥터
    if axis == "x":
        m.turn(pitch=90.0)
    elif axis == "y":
        m.turn(roll=-90.0)
    return m.move(*at)


def _cap(r, axis, at, sign, mat=METAL, n=8):
    """감속기 덮개: 원판과 볼트. sign 쪽을 본다."""
    m = M.lathe([(r, 0.0), (r, r * 0.06), (r * 0.82, r * 0.12), (r * 0.30, r * 0.14), (0.0, r * 0.14)], seg=24, mat=mat, crease=40)
    m.add(M.bolts(r * 0.90, n, r=r * 0.06, h=r * 0.10, mat="steel", z=r * 0.03))
    if sign < 0:
        m.scale(1, 1, -1)
    if axis == "x":
        m.turn(pitch=90.0)
    elif axis == "y":
        m.turn(roll=-90.0)
    return m.move(*at)


def _rrect(sx, sy, z, cx=0.0, cy=0.0, seg=20, power=5.0):
    return M.ellipse(sx / 2, sy / 2, seg, (cx, cy), z, power)


def robot(model):
    s = E.ROBOT_SPEC[model]
    d1, a1, a2, a3, d4, d6 = s["d1"], s["a1"], s["a2"], s["a3"], s["d4"], s["d6"]
    k = s["base"] / 0.9                    # 굵기 배율
    lim = E.JOINT_LIMITS
    a = Asset(f"robot_{model}", kind="robot", model=model, **{n: s[n] for n in ("d1", "a1", "a2", "a3", "d4", "d6")})

    def joint(i):
        axis = [(0, 0, 1), (0, 1, 0), (0, 1, 0), (1, 0, 0), (0, 1, 0), (1, 0, 0)][i]
        return dict(type="revolute", axis=axis, lo=lim[i][0], hi=lim[i][1])

    def vis(part, m):
        part.add(m, hull=False)

    # 베이스
    p = a.part("base")
    p.hull(M.slab(0.9 * k, 0.9 * k, 0.05 * k, 0.08 * k, at=(0, 0, 0.025 * k)).v)
    p.hull(M.cyl(0.36 * k, 0.26 * k, seg=28, at=(0, 0, 0.18 * k)).v)
    p.hull(M.box(0.3 * k, 0.34 * k, 0.2 * k, at=(-0.42 * k, 0, 0.16 * k)).v)
    vis(p, M.slab(0.9 * k, 0.9 * k, 0.05 * k, 0.10 * k, METAL, at=(0, 0, 0.025 * k), seg=6))
    for sx in (-1, 1):
        for sy in (-1, 1):                                 # 앵커 볼트
            vis(p, M.cyl(0.028 * k, 0.03 * k, "steel", seg=6, at=(sx * 0.36 * k, sy * 0.36 * k, 0.062 * k)))
            vis(p, M.cyl(0.045 * k, 0.008 * k, "steel", seg=14, at=(sx * 0.36 * k, sy * 0.36 * k, 0.054 * k)))
    vis(p, M.lathe([(0.37 * k, 0.05 * k), (0.37 * k, 0.09 * k), (0.34 * k, 0.12 * k), (0.33 * k, 0.26 * k),
                    (0.355 * k, 0.285 * k), (0.355 * k, 0.31 * k)], seg=36, mat=BODY, crease=35))
    vis(p, M.bolts(0.345 * k, 12, r=0.012 * k, h=0.012 * k, mat="steel", z=0.31 * k - 0.004 * k))
    vis(p, M.soft_box(0.28 * k, 0.34 * k, 0.20 * k, 0.025 * k, DARK, at=(-0.42 * k, 0, 0.16 * k), levels=1))   # 커넥터 박스
    for sy in (-0.09, 0.0, 0.09):
        vis(p, M.cyl(0.028 * k, 0.05 * k, "steel", seg=10, axis="x", at=(-0.575 * k, sy * k, 0.15 * k)))
    vis(p, M.box(0.006 * k, 0.16 * k, 0.07 * k, "paint_navy", at=(0.335 * k, 0, 0.19 * k)))                    # 명판

    # J1: 선회 몸통
    z0 = 0.31 * k
    p = a.part("j1", "base", joint=joint(0))
    p.hull(M.cyl(0.34 * k, 0.12 * k, seg=28, at=(0, 0, z0 + 0.06 * k)).v)
    old = [[(-0.30 * k, -0.27 * k, z0 + 0.12 * k), (0.30 * k, -0.27 * k, z0 + 0.12 * k),
            (0.30 * k, 0.27 * k, z0 + 0.12 * k), (-0.30 * k, 0.27 * k, z0 + 0.12 * k)],
           [(a1 - 0.30 * k, -0.20 * k, d1 - 0.05 * k), (a1 + 0.22 * k, -0.20 * k, d1 - 0.05 * k),
            (a1 + 0.22 * k, 0.20 * k, d1 - 0.05 * k), (a1 - 0.30 * k, 0.20 * k, d1 - 0.05 * k)]]
    p.hull([q for ring in old for q in ring])
    p.hull(M.cyl(0.24 * k, 0.44 * k, seg=24, axis="y", at=(a1, 0, d1)).v)
    p.hull(M.cyl(0.13 * k, 0.30 * k, seg=18, axis="y", at=(a1, -0.36 * k, d1)).v)
    p.hull(M.cyl(0.12 * k, 0.34 * k, seg=18, at=(-0.16 * k, 0.12 * k, z0 + 0.36 * k)).v)
    vis(p, M.lathe([(0.345 * k, z0), (0.345 * k, z0 + 0.05 * k), (0.32 * k, z0 + 0.075 * k), (0.32 * k, z0 + 0.12 * k)],
                   seg=36, mat=METAL, crease=35))
    zt = d1 - 0.05 * k
    zm = (z0 + 0.12 * k + zt) / 2
    body = M.loft([_rrect(0.60 * k, 0.54 * k, z0 + 0.12 * k),
                   _rrect(0.58 * k, 0.50 * k, zm, cx=(a1 - 0.04 * k) * 0.45),
                   _rrect(0.52 * k, 0.40 * k, zt, cx=a1 - 0.04 * k),
                   _rrect(0.44 * k, 0.38 * k, d1 + 0.10 * k, cx=a1 - 0.06 * k)], BODY, crease=40)
    vis(p, body)
    vis(p, M.cyl(0.24 * k, 0.44 * k, BODY, seg=32, axis="y", at=(a1, 0, d1), bevel=0.025 * k))       # J2 감속기 하우징
    vis(p, _cap(0.20 * k, "y", (a1, 0.22 * k, d1), 1, BODY))
    vis(p, _motor(0.125 * k, 0.30 * k, "y", (a1, -0.36 * k, d1), -1))
    vis(p, _motor(0.115 * k, 0.34 * k, "z", (-0.16 * k, 0.12 * k, z0 + 0.36 * k), 1))
    hose = [(-0.27 * k, -0.16 * k, z0 + 0.14 * k), (-0.29 * k + a1 * 0.2, -0.22 * k, zm), (a1 * 0.6 - 0.27 * k, -0.22 * k, zt),
            (a1 - 0.20 * k, -0.21 * k, d1 + 0.06 * k)]
    vis(p, M.pipe(hose, 0.035 * k, DARK, seg=8))

    # J2: 상완
    p = a.part("j2", "j1", pos=(a1, 0, d1), joint=joint(1))
    yo = 0.27 * k
    p.hull(M.cyl(0.21 * k, 0.12 * k, seg=24, axis="y", at=(0, yo, 0)).v)
    p.hull(M.cyl(0.18 * k, 0.12 * k, seg=24, axis="y", at=(0, yo, a2)).v)
    p.hull([(sx * w, yo + sy * 0.06 * k, z) for z, w in ((0, 0.17 * k), (a2, 0.13 * k)) for sx in (-1, 1) for sy in (-1, 1)])
    vis(p, M.cyl(0.21 * k, 0.12 * k, BODY, seg=32, axis="y", at=(0, yo, 0), bevel=0.015 * k))
    vis(p, M.cyl(0.18 * k, 0.12 * k, BODY, seg=32, axis="y", at=(0, yo, a2), bevel=0.015 * k))
    vis(p, _cap(0.17 * k, "y", (0, yo + 0.06 * k, 0), 1, BODY))
    vis(p, _cap(0.145 * k, "y", (0, yo + 0.06 * k, a2), 1, BODY))
    arm = []
    for t, w, th in ((0.0, 0.34, 0.12), (0.2, 0.27, 0.105), (0.5, 0.23, 0.10), (0.8, 0.235, 0.105), (1.0, 0.26, 0.12)):
        arm.append(M.ellipse(w * k / 2, th * k / 2, 16, (0, yo), t * a2, 4.0))
    vis(p, M.loft(arm, BODY, crease=45))
    vis(p, M.box(0.10 * k, 0.004 * k, a2 * 0.30, "paint_navy", at=(0, yo + 0.052 * k, a2 * 0.5)))       # 상표 띠
    hose = [(-0.10 * k, yo - 0.10 * k, 0.12 * k), (-0.15 * k, yo - 0.10 * k, a2 * 0.3), (-0.15 * k, yo - 0.10 * k, a2 * 0.75),
            (-0.08 * k, yo - 0.12 * k, a2 - 0.02 * k)]
    vis(p, M.pipe(hose, 0.035 * k, DARK, seg=8))
    for t in (0.3, 0.55, 0.8):                             # 케이블 고정 밴드
        vis(p, M.box(0.09 * k, 0.05 * k, 0.03 * k, METAL, 0.005 * k, at=(-0.14 * k, yo - 0.085 * k, a2 * t)))
    if model == "r300":                                   # 밸런서
        vis(p, M.cyl(0.09, 0.62, BODY, seg=20, at=(-0.24, yo, 0.36), bevel=0.012))
        vis(p, M.cyl(0.035, 0.26, "chrome", seg=12, at=(-0.24, yo, 0.76)))
        vis(p, M.cyl(0.055, 0.10, METAL, seg=14, axis="y", at=(-0.24, yo, 0.06)))
        p.hull_box(0.2, 0.2, 0.8, at=(-0.24, yo, 0.42))

    # J3: 팔꿈치 하우징
    p = a.part("j3", "j2", pos=(0, 0, a2), joint=joint(2))
    p.hull(M.cyl(0.19 * k, 0.40 * k, seg=24, axis="y", at=(0, 0, 0)).v)
    p.hull(M.box(0.52 * k, 0.34 * k, 0.34 * k, at=(0.06 * k, 0, a3)).v)
    p.hull(M.cyl(0.10 * k, 0.30 * k, seg=16, axis="x", at=(-0.34 * k, 0.09 * k, a3)).v)
    p.hull(M.cyl(0.10 * k, 0.30 * k, seg=16, axis="x", at=(-0.34 * k, -0.09 * k, a3)).v)
    vis(p, M.cyl(0.19 * k, 0.40 * k, BODY, seg=32, axis="y", at=(0, 0, 0), bevel=0.025 * k))
    vis(p, _cap(0.15 * k, "y", (0, -0.20 * k, 0), -1, BODY))
    vis(p, M.soft_box(0.52 * k, 0.34 * k, 0.34 * k, 0.05 * k, BODY, at=(0.06 * k, 0, a3), levels=2))
    if a3 > 0.2 * k:
        vis(p, M.loft([_rrect(0.30 * k, 0.30 * k, 0.05 * k, seg=16), _rrect(0.36 * k, 0.30 * k, a3 - 0.12 * k, cx=0.03 * k, seg=16)],
                      BODY, crease=45))
    for sy in (0.09, -0.09):
        vis(p, _motor(0.095 * k, 0.30 * k, "x", (-0.34 * k, sy * k, a3), -1))
    vis(p, M.box(0.20 * k, 0.004 * k, 0.10 * k, "safety_yellow", at=(0.08 * k, 0.171 * k, a3)))            # 경고 라벨
    vis(p, M.box(0.05 * k, 0.005 * k, 0.05 * k, DARK, at=(0.08 * k, 0.172 * k, a3)))
    x4 = 0.32 * k

    # J4: 전완
    p = a.part("j4", "j3", pos=(x4, 0, a3), joint=joint(3))
    ln = d4 - x4
    lc = ln - 0.16 * k
    p.hull(M.cone(0.15 * k, 0.11 * k, lc, seg=20, axis="x", at=(lc / 2, 0, 0)).v)
    p.hull(M.box(0.20 * k, 0.07 * k, 0.24 * k, at=(ln - 0.02 * k, 0.125 * k, 0)).v)
    p.hull(M.box(0.20 * k, 0.07 * k, 0.24 * k, at=(ln - 0.02 * k, -0.125 * k, 0)).v)
    tube = M.lathe([(0.155 * k, 0.0), (0.155 * k, 0.04 * k), (0.14 * k, 0.07 * k), (0.125 * k, lc * 0.55), (0.115 * k, lc - 0.05 * k),
                    (0.13 * k, lc - 0.03 * k), (0.13 * k, lc)], seg=28, mat=BODY, crease=35)
    vis(p, tube.turn(pitch=90.0))
    vis(p, M.bolts(0.14 * k, 10, r=0.010 * k, h=0.012 * k, mat="steel", z=0.04 * k).turn(pitch=90.0))
    for sy in (1, -1):                                     # 손목 요크
        vis(p, M.soft_box(0.26 * k, 0.07 * k, 0.22 * k, 0.03 * k, BODY, at=(ln - 0.05 * k, sy * 0.125 * k, 0), levels=1))
        vis(p, _cap(0.085 * k, "y", (ln, sy * 0.16 * k, 0), sy, BODY, n=6))
    vis(p, M.box(0.12 * k, 0.32 * k, 0.20 * k, BODY, 0.02 * k, at=(lc - 0.02 * k, 0, 0)))

    # J5: 손목
    p = a.part("j5", "j4", pos=(ln, 0, 0), joint=joint(4))
    p.hull(M.cyl(0.10 * k, 0.18 * k, seg=18, axis="y").v)
    p.hull(M.cyl(0.085 * k, d6 - 0.03 * k, seg=18, axis="x", at=((d6 - 0.03 * k) / 2 + 0.01, 0, 0)).v)
    vis(p, M.cyl(0.10 * k, 0.18 * k, DARK, seg=24, axis="y", bevel=0.012 * k))
    nose = M.lathe([(0.085 * k, 0.0), (0.085 * k, (d6 - 0.03 * k) * 0.6), (0.075 * k, d6 - 0.045 * k), (0.092 * k, d6 - 0.04 * k),
                    (0.092 * k, d6 - 0.03 * k)], seg=24, mat=DARK, crease=35)
    vis(p, nose.turn(pitch=90.0).move(0.01, 0, 0))

    # J6: 플랜지
    p = a.part("j6", "j5", pos=(d6, 0, 0), joint=joint(5))
    p.hull(M.cyl(0.09 * k, 0.03 * k, seg=20, axis="x", at=(-0.015 * k, 0, 0)).v)
    fl = M.cyl(0.09 * k, 0.03 * k, "steel", seg=28, at=(0, 0, -0.015 * k), bevel=0.004 * k)
    fl.add(M.bolts(0.065 * k, 8, r=0.008 * k, h=0.006 * k, mat=METAL, z=-0.036 * k))
    vis(p, fl.turn(pitch=90.0))
    return a


def carriage(small=False):
    """주행축 위에서 로봇을 받치는 대차. 원점은 윗면 중심, +X 가 라인 쪽이다."""
    lx, ly = E.CARRIAGE["r80" if small else "r300"]
    rail = (E.TRACK_W["r80" if small else "r300"] - 0.16) / 2
    a = Asset("robot_carriage_s" if small else "robot_carriage")
    p = a.part()
    p.add(K.box(lx, ly, 0.10, "steel_dark", 0.015, at=(0, 0, -0.05)))
    for sx in (-rail, rail):
        for sy in (-ly / 2 + 0.16, ly / 2 - 0.16):
            p.add(K.box(0.12, 0.22, 0.09, "steel", 0.01, at=(sx, sy, -0.145)), hull=False)     # 리니어 블록
    side = 1 if small else -1                                # 작은 대차는 옆 주행축을 피해 라인 쪽에 모터를 단다
    p.add(K.motor(0.07, 0.16, "z", (side * (lx / 2 + 0.07), 0, -0.08)),
          hull=M.box(0.14, 0.28, 0.16, at=(side * (lx / 2 + 0.07), 0, -0.08)).v)                # 주행 모터
    p.add(M.box(0.13, 0.26, 0.05, "steel_dark", 0.01, at=(side * (lx / 2 + 0.07), 0, -0.165)), hull=False)
    p.add(M.slab(lx - 0.16, ly - 0.16, 0.006, 0.04, "steel", at=(0, 0, 0.001)), hull=False)        # 로봇 받침면
    for sx in (-1, 1):
        for sy in (-1, 1):
            p.add(M.cyl(0.016, 0.012, "steel", seg=6, at=(sx * (lx / 2 - 0.05), sy * (ly / 2 - 0.05), 0.004)), hull=False)
            p.add(M.box(0.10, 0.03, 0.05, "safety_yellow", 0.004, at=(sx * (lx / 2 - 0.10), sy * (ly / 2 + 0.01), -0.05)), hull=False)
    p.add(M.box(0.20, 0.10, 0.12, "plastic_black", 0.01, at=(0, -ly / 2 - 0.05, -0.06)), hull=False)   # 케이블 베어 브래킷
    p.add(M.box(0.10, 0.004, 0.04, "panel_white", at=(0.2, ly / 2 + 0.001, -0.05)), hull=False)
    return a


def track(name, width, length):
    """로봇 주행축. 원점은 구간 중앙의 바닥이고 케이블 베어는 -Y 쪽. 로봇 베이스는 위로 H_TRACK 만큼 뜬다."""
    a = Asset(name, width=width, length=length)
    rail = (width - 0.16) / 2
    p = a.part()
    p.add(K.box(length, width, 0.06, "steel_dark", 0.01, at=(0, 0, 0.03)))
    for sy in (-rail, rail):
        p.add(K.box(length, 0.10, 0.10, "steel", 0.008, at=(0, sy, 0.11)))
        p.add(K.box(length - 0.1, 0.045, 0.035, "chrome", at=(0, sy, 0.1775)), hull=False)
    p.add(K.box(length - 0.3, 0.06, 0.05, "steel", at=(0, 0.0, 0.085)), hull=False)            # 랙 기어
    p.add(K.box(length - 0.4, 0.22, 0.10, "plastic_black", 0.02, at=(0, -width / 2 - 0.16, 0.05)))   # 케이블 베어
    for sx in (-length / 2 + 0.06, length / 2 - 0.06):                                         # 스토퍼
        p.add(K.box(0.10, width - 0.1, 0.12, "safety_yellow", 0.01, at=(sx, 0, 0.12)))
    return a


def riser(h, size, name):
    a = Asset(name, height=h)
    p = a.part()
    p.add(M.slab(size, size, 0.04, 0.06, "steel_dark", at=(0, 0, 0.02)))
    p.add(K.box(size * 0.7, size * 0.7, h - 0.08, "paint_grey", 0.03, at=(0, 0, h / 2)))
    p.add(M.slab(size * 0.95, size * 0.95, 0.04, 0.06, "steel_dark", at=(0, 0, h - 0.02)))
    return a


def gantry_carriage():
    """갠트리 보를 타는 대차. 원점은 거꾸로 매달린 로봇의 베이스 면이다."""
    a = Asset("gantry_carriage")
    p = a.part()
    p.add(K.box(1.0, 1.0, 0.10, "steel_dark", 0.015, at=(0, 0, 0.05)))
    for sx in (-0.34, 0.34):
        p.add(K.box(0.06, 0.9, 0.52, "steel_dark", 0.01, at=(sx, 0, 0.36)))
        for sy in (-0.3, 0.3):
            p.add(K.cyl(0.05, 0.04, "steel", seg=14, axis="x", at=(sx * 0.84, sy, 0.50)), hull=False)
    for sy in (-0.3, 0.3):
        p.add(K.box(0.30, 0.16, 0.11, "steel", 0.01, at=(0, sy, 0.155)), hull=False)
    p.add(K.motor(0.10, 0.28, "y", (0.45, 0, 0.47)), hull=M.box(0.16, 0.30, 0.22, at=(0.45, 0, 0.47)).v)   # 주행 모터
    for sx in (-0.34, 0.34):
        for sy in (-0.36, 0.0, 0.36):
            for z in (0.18, 0.54):
                p.add(M.cyl(0.014, 0.012, "steel", seg=6, axis="x", at=(sx + (0.034 if sx > 0 else -0.034), sy, z)), hull=False)
    p.add(M.slab(0.84, 0.84, 0.006, 0.04, "steel", at=(0, 0, -0.001)), hull=False)
    return a


GANTRY = dict(post_x=3.45, post_y=3.55, z_beam=4.62, beam=(7.2, 0.5, 0.6))


def gantry(beam_y):
    """헤드라이닝 로봇이 매달리는 문형 갠트리. 원점은 주행 구간 중앙의 라인 중심 바닥."""
    g = GANTRY
    a = Asset("gantry_headliner")
    p = a.part()
    top = g["z_beam"] + g["beam"][2]
    for sx in (-g["post_x"], g["post_x"]):
        for sy in (-g["post_y"], g["post_y"]):
            p.add(K.box(0.30, 0.30, top, "paint_blue", 0.02, at=(sx, sy, top / 2)))
            p.add(M.slab(0.6, 0.6, 0.03, 0.05, "steel_dark", at=(sx, sy, 0.015)), hull=False)
        p.add(K.box(0.30, 2 * g["post_y"] + 0.30, 0.40, "paint_blue", 0.02, at=(sx, 0, top + 0.20)))
    bx, by, bz = g["beam"]
    p.add(K.box(bx, by, bz, "paint_blue", 0.02, at=(0, beam_y, g["z_beam"] + bz / 2)))
    for sy in (-0.2, 0.2):
        p.add(K.box(bx - 0.8, 0.05, 0.03, "chrome", at=(0, beam_y + sy, g["z_beam"] - 0.015)), hull=False)
    p.add(K.box(bx - 1.0, 0.18, 0.10, "plastic_black", 0.02, at=(0, beam_y, top + 0.05)), hull=False)
    return a


def assets():
    out = [robot(m) for m in ("r300", "r80", "r20")]
    out += [carriage(), carriage(small=True), riser(0.6, 1.0, "robot_riser_60"), riser(0.5, 0.6, "robot_riser_50"),
            gantry_carriage()]
    rb = E.robots()
    done = set()
    for seg in E.track_segments(rb):
        name = F.track_asset(seg)
        if name not in done:
            done.add(name)
            out.append(track(name, seg["width"], seg["x1"] - seg["x0"]))
    g = next(r for r in rb if r["mount"] == "gantry")
    out.append(gantry(g["y"] - E.LINES[E.line_of(g["station"])]["y"]))
    return out
