"""자주 쓰는 설비 부품. 모양은 자세히 만들되 충돌체는 단순한 원래 도형(hull_pts)으로 둔다.

함수 인자는 mesh 의 기본 도형과 같아서 M.box / M.cyl 자리에 그대로 바꿔 넣을 수 있다.
"""
import math

import numpy as np

import mesh as M


def _box_pts(sx, sy, sz, at):
    return np.array([(x, y, z) for x in (-sx / 2, sx / 2) for y in (-sy / 2, sy / 2) for z in (-sz / 2, sz / 2)]) \
        + np.asarray(at, float)


def _along(m, axis):
    """Z 로 선 메시를 axis 방향으로 눕힌다."""
    if axis == 0:
        m.turn(pitch=90.0)
    elif axis == 1:
        m.turn(roll=-90.0)
    return m


def _dims(sx, sy, sz):
    """긴 축과 단면 크기. 단면은 (a, b) 가 Z 로 세웠을 때의 X, Y 폭이다."""
    axis = int(np.argmax([sx, sy, sz]))
    if axis == 0:
        return axis, sx, sz, sy          # pitch 90: 로컬 X -> -Z... 단면 폭은 대칭이라 순서만 맞춘다
    if axis == 1:
        return axis, sy, sx, sz
    return axis, sz, sx, sy


def sq(sx, sy, sz, mat="steel", bevel=0.0, at=(0, 0, 0), caps=True):
    """각관. 모서리가 둥글고 끝에 마개가 있다."""
    axis, ln, a, b = _dims(sx, sy, sz)
    r = min(a, b) * 0.16
    m = M.extrude(M.rounded_rect(a, b, r, 2), ln, mat, crease=50.0, z0=-ln / 2)
    if caps and min(a, b) > 0.03:
        for s in (-1, 1):
            m.add(M.box(a * 0.82, b * 0.82, 0.004, "plastic_black", at=(0, 0, s * (ln / 2 + 0.001))))
    _along(m, axis)
    m.move(*at)
    m.hull_pts = _box_pts(sx, sy, sz, at)
    return m


def alu(sx, sy, sz, mat="aluminum", bevel=0.0, at=(0, 0, 0)):
    """알루미늄 프로파일. 면마다 T 홈이 있고 끝은 검은 마개로 막는다."""
    axis, ln, a, b = _dims(sx, sy, sz)
    r = min(a, b) * 0.08
    m = M.extrude(M.rounded_rect(a, b, r, 1), ln, mat, crease=50.0, z0=-ln / 2)
    g = min(a, b) * 0.22
    for dx, dy, gx, gy in ((a / 2, 0, 0.002, g), (-a / 2, 0, 0.002, g), (0, b / 2, g, 0.002), (0, -b / 2, g, 0.002)):
        m.add(M.box(gx, gy, ln * 0.985, "steel_dark", at=(dx, dy, 0)))
    for s in (-1, 1):
        m.add(M.box(a, b, 0.005, "plastic_black", at=(0, 0, s * (ln / 2 + 0.0015))))
    _along(m, axis)
    m.move(*at)
    m.hull_pts = _box_pts(sx, sy, sz, at)
    return m


def cup(r, h, mat="rubber", seg=16, axis="z", at=(0, 0, 0), flip=False):
    """주름 흡착 컵. 축의 + 쪽이 흡착면이다. 원래 원기둥 (r, h) 안에 들어간다."""
    z0, z1 = -h / 2, h / 2
    prof = [(r * 0.30, z0), (r * 0.30, z0 + h * 0.25), (r * 0.62, z0 + h * 0.34), (r * 0.42, z0 + h * 0.46),
            (r * 0.74, z0 + h * 0.58), (r * 0.52, z0 + h * 0.70), (r * 0.98, z1 - h * 0.06), (r, z1), (r * 0.88, z1)]
    m = M.lathe(prof, seg=max(seg, 16), mat=mat, crease=30.0)
    m.add(M.cyl(r * 0.36, h * 0.22, "aluminum", seg=10, at=(0, 0, z0 + h * 0.11)))
    if flip:
        m.scale(1, 1, -1)
    hp = M.cyl(r, h, seg=12).v
    m.hull_pts = hp
    _along(m, "xyz".index(axis))
    return m.move(*at)


def plate(sx, sy, sz, mat="steel_dark", bevel=0.006, at=(0, 0, 0), bolts=True, inset=None):
    """모서리에 볼트가 있는 판 (얇은 축이 두께)."""
    m = M.box(sx, sy, sz, mat, min(bevel, min(sx, sy, sz) * 0.3))
    dims = [sx, sy, sz]
    t = int(np.argmin(dims))
    u, v = [i for i in range(3) if i != t]
    ins = inset if inset is not None else min(dims[u], dims[v]) * 0.14
    if bolts and min(dims[u], dims[v]) > 0.08:
        rb = max(0.006, min(dims[u], dims[v]) * 0.035)
        for su in (-1, 1):
            for sv in (-1, 1):
                for st in (-1, 1):
                    c = [0.0, 0.0, 0.0]
                    c[u], c[v], c[t] = su * (dims[u] / 2 - ins), sv * (dims[v] / 2 - ins), st * (dims[t] / 2 + rb * 0.3)
                    m.add(M.cyl(rb, rb * 0.7, "steel", seg=6, axis="xyz"[t], at=tuple(c)))
    m.move(*at)
    m.hull_pts = _box_pts(sx, sy, sz, at)
    return m


def foot(size=0.16, t=0.012, mat="steel_dark", at=(0, 0, 0)):
    """바닥 앵커 판. 원점은 판 밑면 중심."""
    m = M.slab(size, size, t, size * 0.12, mat, at=(0, 0, t / 2))
    for sx in (-1, 1):
        for sy in (-1, 1):
            m.add(M.cyl(size * 0.07, t * 0.9, "steel", seg=6, at=(sx * size * 0.34, sy * size * 0.34, t * 1.4)))
    return m.move(*at)


def motor(r, ln, axis="x", at=(0, 0, 0), sign=1, mat="plastic_black"):
    """서보 모터. 원기둥 (r, ln) 자리에 들어간다."""
    m = M.cyl(r * 0.94, ln * 0.78, mat, seg=18, at=(0, 0, -sign * ln * 0.11), bevel=r * 0.08)
    for i in range(4):
        m.add(M.tube(r, r * 0.88, ln * 0.04, mat, seg=18, at=(0, 0, sign * ln * (-0.36 + 0.13 * i))))
    m.add(M.cyl(r * 0.86, ln * 0.22, "steel_dark", seg=18, at=(0, 0, sign * ln * 0.39), bevel=r * 0.14))
    m.add(M.box(r * 0.8, r * 0.6, r * 0.6, "steel_dark", r * 0.08, at=(r * 0.9, 0, sign * ln * 0.1)))
    hp = M.cyl(r, ln, seg=12)
    _along(hp, "xyz".index(axis))
    _along(m, "xyz".index(axis))
    m.move(*at)
    m.hull_pts = hp.v + np.asarray(at, float)
    return m


def gearbox(sx, sy, sz, mat="paint_grey", at=(0, 0, 0)):
    """감속기나 구동 유닛 상자: 둥근 모서리, 리브, 명판."""
    m = M.soft_box(sx, sy, sz, min(sx, sy, sz) * 0.12, mat, levels=1)
    axis = int(np.argmax([sx, sy, sz]))
    n = 4
    for i in range(n):
        c = [0.0, 0.0, 0.0]
        c[axis] = ([sx, sy, sz][axis]) * (-0.3 + 0.2 * i)
        d = [sx * 1.02, sy * 1.02, sz * 1.02]
        d[axis] = [sx, sy, sz][axis] * 0.04
        m.add(M.box(d[0], d[1], d[2], mat, at=tuple(c)))
    m.move(*at)
    m.hull_pts = _box_pts(sx, sy, sz, at)
    return m


def cabinet(sx, sy, sz, mat="panel_grey", at=(0, 0, 0), front="x", lamp=None, screen=False):
    """제어반. front 쪽 면에 문 선, 손잡이, 환기구를 단다. 원점은 상자 중심."""
    m = M.box(sx, sy, sz, mat, 0.008)
    f = 1 if not front.startswith("-") else -1
    ax = "xy".index(front[-1])
    w = sy if ax == 0 else sx
    d = sx if ax == 0 else sy

    def put(part, u, z, depth=0.0):
        """문 면 위의 (가로 u, 높이 z) 에 놓는다."""
        if ax == 0:
            return part.move(f * (d / 2 + depth), u, z)
        return part.turn(yaw=90.0).move(u, f * (d / 2 + depth), z)

    m.add(put(M.box(0.004, w * 0.90, sz * 0.90, mat, 0.002), 0, 0, 0.002))                    # 문
    m.add(put(M.box(0.005, 0.004, sz * 0.90, "steel_dark"), 0.0 if w > 0.7 else w * 0.40, 0, 0.004))
    m.add(put(M.box(0.022, 0.03, 0.12, "steel_dark", 0.006), w * 0.36 if w <= 0.7 else 0.06, 0, 0.012))     # 손잡이
    for k in range(5):                                                                        # 환기구
        m.add(put(M.box(0.004, w * 0.36, 0.008, "steel_dark"), -w * 0.18, -sz * 0.36 + k * 0.022, 0.005))
    if screen:
        m.add(put(M.box(0.008, min(0.30, w * 0.5), min(0.20, sz * 0.2), "screen", 0.003), -w * 0.12, sz * 0.24, 0.006))
        m.add(put(M.cyl(0.02, 0.02, "safety_red", seg=12, axis="x"), w * 0.30, sz * 0.24, 0.012))
    if lamp:
        zc = sz / 2
        for i, c in enumerate(("lamp_red", "lamp_amber", "lamp_green")):
            m.add(M.cyl(0.03, 0.05, c, seg=14, at=(0, 0, zc + 0.10 + 0.052 * (2 - i))))
        m.add(M.cyl(0.012, 0.08, "steel", seg=8, at=(0, 0, zc + 0.04)))
    m.move(*at)
    m.hull_pts = _box_pts(sx, sy, sz, at)
    return m


def caster(r=0.05, at=(0, 0, 0)):
    """바퀴. 원점은 붙는 면(위) 중심, 바닥은 z = -2.4r 쯤."""
    m = M.box(r * 1.4, r * 1.4, r * 0.12, "steel", at=(0, 0, -r * 0.06))
    for sy in (-1, 1):
        m.add(M.box(r * 0.9, r * 0.1, r * 1.5, "steel", at=(-r * 0.2, sy * r * 0.5, -r * 0.85)))
    m.add(M.cyl(r, r * 0.7, "rubber", seg=18, axis="y", at=(-r * 0.3, 0, -r * 1.4), bevel=r * 0.15))
    m.add(M.cyl(r * 0.45, r * 0.74, "steel", seg=12, axis="y", at=(-r * 0.3, 0, -r * 1.4)))
    return m.move(*at)


def changer(r=0.085, at=(0, 0, 0)):
    """로봇 플랜지에 붙는 툴 체인저 (축 +X, 두께 0.03)."""
    m = M.cyl(r, 0.012, "steel", seg=24, at=(0, 0, 0.006), bevel=0.002)
    m.add(M.cyl(r * 0.92, 0.016, "steel_dark", seg=24, at=(0, 0, 0.021), bevel=0.003))
    m.add(M.bolts(r * 0.74, 6, r=r * 0.09, h=0.004, mat="steel", z=0.028))
    m.add(M.box(r * 0.9, r * 0.5, 0.026, "plastic_black", 0.004, at=(0, r * 1.05, 0.015)))     # 전기 모듈
    m.add(M.box(r * 0.7, r * 0.4, 0.024, "paint_blue", 0.004, at=(0, -r * 1.02, 0.015)))       # 공압 모듈
    return m.turn(pitch=90.0).move(*at)


def hose(points, r=0.006, mat="plastic_blue"):
    return M.pipe(points, r, mat, seg=6)


def roller(r, ln, axis="y", at=(0, 0, 0), mat="galvanized"):
    """컨베이어 롤러: 몸통과 양 끝 축."""
    m = M.cyl(r, ln * 0.94, mat, seg=16, bevel=r * 0.15)
    m.add(M.cyl(r * 0.3, ln, "steel_dark", seg=8))
    hp = M.cyl(r, ln, seg=12)
    _along(hp, "xyz".index(axis))
    _along(m, "xyz".index(axis))
    m.move(*at)
    m.hull_pts = hp.v + np.asarray(at, float)
    return m


_FRAME_MATS = {"paint_blue", "safety_yellow", "paint_green", "safety_orange", "paint_grey", "steel", "steel_dark",
               "galvanized", "paint_white", "paint_navy", "paint_dark", "safety_red"}


def box(sx, sy, sz, mat="steel", bevel=0.0, at=(0, 0, 0)):
    """M.box 자리에 쓰는 상자. 길쭉한 부재는 각관이나 알루미늄 프로파일로, 나머지는 모서리를 살짝 깎아 만든다."""
    d = sorted([sx, sy, sz])
    slender = d[2] >= 3.5 * d[1] and 0.025 <= d[0] and d[1] <= 0.22 and d[1] <= 3.0 * d[0]
    if slender and mat == "aluminum":
        return alu(sx, sy, sz, mat, at=at)
    if slender and mat in _FRAME_MATS:
        return sq(sx, sy, sz, mat, at=at, caps=d[1] <= 0.12)
    b = bevel if bevel > 0 else min(0.004, d[0] * 0.2)
    m = M.box(sx, sy, sz, mat, b, at=at)
    m.hull_pts = _box_pts(sx, sy, sz, at) if bevel <= 0 else None
    return m


def cyl(r, h, mat="steel", seg=24, axis="z", at=(0, 0, 0), bevel=0.0):
    """M.cyl 자리에 쓰는 원기둥. 모서리를 살짝 깎고 분할을 늘린다. 충돌체는 원래 분할 그대로다."""
    old = M.cyl(r, h, mat, seg, axis, at, bevel)
    b = bevel if bevel > 0 else min(0.004, r * 0.15, h * 0.15)
    m = M.cyl(r, h, mat, max(seg, 16 if r < 0.05 else 24), axis, at, b)
    m.hull_pts = old.v
    return m


def face(w, h, y=0.0, sign=-1, z0=0.0, mat="panel_grey", doors=1, vents=True, handle=True, label=None):
    """상자 앞면(±Y)에 붙이는 문짝 장식: 문 틈, 손잡이, 환기구, 명판. 폭 w, 높이 h, 밑변 z0."""
    m = M.Mesh()
    d = sign * 0.003
    dw = w / doors
    for i in range(doors):
        x = -w / 2 + dw * (i + 0.5)
        m.add(M.box(dw - 0.016, 0.006, h - 0.02, mat, 0.002, at=(x, y + d, z0 + h / 2)))
        if handle:
            hx = x + (dw / 2 - 0.05) * (1 if i % 2 == 0 else -1) * (1 if doors > 1 else 1)
            m.add(M.box(0.022, 0.024, min(0.14, h * 0.2), "steel", 0.005, at=(hx, y + sign * 0.016, z0 + h * 0.55)))
        if vents and h > 0.6:
            for k in range(5):
                m.add(M.box(dw * 0.5, 0.004, 0.008, "steel_dark", at=(x, y + sign * 0.007, z0 + 0.08 + k * 0.022)))
        for hz in (0.18, 0.82):                             # 경첩
            hx = x - (dw / 2 - 0.012) * (1 if i % 2 == 0 else -1)
            m.add(M.cyl(0.008, 0.06, "steel", seg=8, at=(hx, y + sign * 0.009, z0 + h * hz)))
    if label:
        m.add(M.box(min(0.16, w * 0.4), 0.004, 0.05, label, at=(0, y + sign * 0.008, z0 + h - 0.08)))
    return m


def stack_light(at=(0, 0, 0), r=0.028):
    """3색 경광등. 원점은 봉 밑."""
    m = M.cyl(r * 0.4, 0.10, "steel", seg=8, at=(0, 0, 0.05))
    for i, c in enumerate(("lamp_green", "lamp_amber", "lamp_red")):
        m.add(M.cyl(r, 0.05, c, seg=14, at=(0, 0, 0.125 + 0.052 * i)))
    m.add(M.cyl(r * 1.05, 0.012, "plastic_black", seg=14, at=(0, 0, 0.125 + 0.052 * 3 - 0.02)))
    return m.move(*at)
