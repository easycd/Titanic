"""산업용 로봇. 6축 수직 다관절이며 치수는 layout/equip.py 의 ROBOT_SPEC 을 따른다."""
import equip as E
import facility as F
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


def carriage(small=False):
    """주행축 위에서 로봇을 받치는 대차. 원점은 윗면 중심, +X 가 라인 쪽이다."""
    lx, ly = E.CARRIAGE["r80" if small else "r300"]
    rail = (E.TRACK_W["r80" if small else "r300"] - 0.16) / 2
    a = Asset("robot_carriage_s" if small else "robot_carriage")
    p = a.part()
    p.add(M.box(lx, ly, 0.10, "steel_dark", 0.015, at=(0, 0, -0.05)))
    for sx in (-rail, rail):
        for sy in (-ly / 2 + 0.16, ly / 2 - 0.16):
            p.add(M.box(0.12, 0.22, 0.09, "steel", 0.01, at=(sx, sy, -0.145)), hull=False)     # 리니어 블록
    side = 1 if small else -1                                # 작은 대차는 옆 주행축을 피해 라인 쪽에 모터를 단다
    p.add(M.box(0.14, 0.28, 0.16, "plastic_black", 0.02, at=(side * (lx / 2 + 0.07), 0, -0.08)))     # 주행 모터
    return a


def track(name, width, length):
    """로봇 주행축. 원점은 구간 중앙의 바닥이고 케이블 베어는 -Y 쪽. 로봇 베이스는 위로 H_TRACK 만큼 뜬다."""
    a = Asset(name, width=width, length=length)
    rail = (width - 0.16) / 2
    p = a.part()
    p.add(M.box(length, width, 0.06, "steel_dark", 0.01, at=(0, 0, 0.03)))
    for sy in (-rail, rail):
        p.add(M.box(length, 0.10, 0.10, "steel", 0.008, at=(0, sy, 0.11)))
        p.add(M.box(length - 0.1, 0.045, 0.035, "chrome", at=(0, sy, 0.1775)), hull=False)
    p.add(M.box(length - 0.3, 0.06, 0.05, "steel", at=(0, 0.0, 0.085)), hull=False)            # 랙 기어
    p.add(M.box(length - 0.4, 0.22, 0.10, "plastic_black", 0.02, at=(0, -width / 2 - 0.16, 0.05)))   # 케이블 베어
    for sx in (-length / 2 + 0.06, length / 2 - 0.06):                                         # 스토퍼
        p.add(M.box(0.10, width - 0.1, 0.12, "safety_yellow", 0.01, at=(sx, 0, 0.12)))
    return a


def riser(h, size, name):
    a = Asset(name, height=h)
    p = a.part()
    p.add(M.slab(size, size, 0.04, 0.06, "steel_dark", at=(0, 0, 0.02)))
    p.add(M.box(size * 0.7, size * 0.7, h - 0.08, "paint_grey", 0.03, at=(0, 0, h / 2)))
    p.add(M.slab(size * 0.95, size * 0.95, 0.04, 0.06, "steel_dark", at=(0, 0, h - 0.02)))
    return a


def gantry_carriage():
    """갠트리 보를 타는 대차. 원점은 거꾸로 매달린 로봇의 베이스 면이다."""
    a = Asset("gantry_carriage")
    p = a.part()
    p.add(M.box(1.0, 1.0, 0.10, "steel_dark", 0.015, at=(0, 0, 0.05)))
    for sx in (-0.34, 0.34):
        p.add(M.box(0.06, 0.9, 0.52, "steel_dark", 0.01, at=(sx, 0, 0.36)))
        for sy in (-0.3, 0.3):
            p.add(M.cyl(0.05, 0.04, "steel", seg=14, axis="x", at=(sx * 0.84, sy, 0.50)), hull=False)
    for sy in (-0.3, 0.3):
        p.add(M.box(0.30, 0.16, 0.11, "steel", 0.01, at=(0, sy, 0.155)), hull=False)
    p.add(M.box(0.16, 0.30, 0.22, "plastic_black", 0.02, at=(0.45, 0, 0.47)))                 # 주행 모터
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
            p.add(M.box(0.30, 0.30, top, "paint_blue", 0.02, at=(sx, sy, top / 2)))
            p.add(M.slab(0.6, 0.6, 0.03, 0.05, "steel_dark", at=(sx, sy, 0.015)), hull=False)
        p.add(M.box(0.30, 2 * g["post_y"] + 0.30, 0.40, "paint_blue", 0.02, at=(sx, 0, top + 0.20)))
    bx, by, bz = g["beam"]
    p.add(M.box(bx, by, bz, "paint_blue", 0.02, at=(0, beam_y, g["z_beam"] + bz / 2)))
    for sy in (-0.2, 0.2):
        p.add(M.box(bx - 0.8, 0.05, 0.03, "chrome", at=(0, beam_y + sy, g["z_beam"] - 0.015)), hull=False)
    p.add(M.box(bx - 1.0, 0.18, 0.10, "plastic_black", 0.02, at=(0, beam_y, top + 0.05)), hull=False)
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
