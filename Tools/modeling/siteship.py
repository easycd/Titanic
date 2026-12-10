"""자동차 운반선(PCTC). 울산 수출 선적부두에 접안한 배의 사진을 보고 만든다.

배 좌표는 x 가 뱃머리 쪽, y 가 좌현, z 가 위다. 사진처럼 우현을 안벽에 대고 선미 램프를 안벽에 내린다.
선체 도색은 사진의 두 배를 따른다: 흰 선체에 파란 아랫단(GLOVIS), 크림색 선체에 파란 아랫단(EUKOR).
"""
import math

import numpy as np

from materials import tint as T

# 길이 방향 자리는 선미에서 잰 비율이다 (사진에서 읽은 값)
LIVERY = {
    "glovis": dict(upper="eceeed", lower="2450a8", boot="8e312a", deck="aeb4b0", house="f3f4f2", funnel="1a2847",
                   text="GLOVIS", text_span=(0.41, 0.72), text_h=7.6, text_gap=1.5, stroke=1.9,
                   door_at=0.76, door_w=8.0, door_col="2450a8", funnel_at=0.18, boat_at=0.10),
    "eukor": dict(upper="ead9a4", lower="2148a0", boot="8a2f29", deck="a3ad9f", house="f1f0ea", funnel="ead9a4",
                  text="EUKOR", text_span=(0.23, 0.45), text_h=6.0, text_gap=3.2, stroke=1.3,
                  door_at=0.12, door_w=5.0, door_col="bfa255", funnel_at=0.15, boat_at=0.80),
}

# 글자는 4 x 6 칸에 그린 획이다
GLYPH = {
    "G": [[(4, 5), (3, 6), (1, 6), (0, 5), (0, 1), (1, 0), (3, 0), (4, 1), (4, 3), (2.2, 3)]],
    "L": [[(0, 6), (0, 0), (4, 0)]],
    "O": [[(1, 0), (3, 0), (4, 1), (4, 5), (3, 6), (1, 6), (0, 5), (0, 1), (1, 0)]],
    "V": [[(0, 6), (2, 0), (4, 6)]],
    "I": [[(0.5, 6), (0.5, 0)]],
    "S": [[(4, 5), (3, 6), (1, 6), (0, 5), (0, 4), (1, 3), (3, 3), (4, 2), (4, 1), (3, 0), (1, 0), (0, 1)]],
    "E": [[(4, 6), (0, 6), (0, 0), (4, 0)], [(0, 3), (3, 3)]],
    "U": [[(0, 6), (0, 1), (1, 0), (3, 0), (4, 1), (4, 6)]],
    "K": [[(0, 6), (0, 0)], [(4, 6), (0, 2.6)], [(1.5, 3.9), (4, 0)]],
    "R": [[(0, 0), (0, 6), (3, 6), (4, 5), (4, 4), (3, 3), (0, 3)], [(2, 3), (4, 0)]],
}
WIDTH = {"I": 1.0}


class Hull:
    """높이마다 다른 선체 윤곽. 뱃머리는 위로 갈수록 뭉툭하고 앞으로 나오며, 선미는 물 가까이에서 안으로 깎인다."""

    PAR, BOW = 7, 16                                    # 평행부와 뱃머리의 단면 수

    def __init__(self, half, b, zw, deck):
        self.half, self.b, self.zw, self.deck = half, b, zw, deck

    def _f(self, z):
        return min(1.0, max(0.0, (z - self.zw) / (self.deck - self.zw)))

    def stern(self, z):
        return -self.half + 8.0 * min(1.0, max(0.0, (self.zw + 4.0 - z) / 6.5))

    def entrance(self, z):
        """뱃머리가 좁아지기 시작하는 곳, 그 길이, 곡선의 지수"""
        f = self._f(z)
        tip = self.half - 7.5 * (1.0 - f) ** 1.4
        length = 40.0 - 16.0 * f
        return tip - length, length, 1.7 + 0.9 * f

    def breadth(self, x, z):
        x0, length, p = self.entrance(z)
        t = min(1.0, max(0.0, (x - x0) / length))
        return self.b * (1.0 - t ** p) ** (1.0 / p)

    def ring(self, z):
        """선미 우현에서 뱃머리를 돌아 선미 좌현까지 (N, 2)"""
        x0, length, p = self.entrance(z)
        xs = list(np.linspace(self.stern(z), x0, self.PAR))
        ys = [self.b] * self.PAR
        for j in range(1, self.BOW + 1):
            t = math.sin(math.pi / 2 * j / self.BOW)
            xs.append(x0 + length * t)
            ys.append(self.b * max(0.0, 1.0 - t ** p) ** (1.0 / p))
        star = np.c_[xs, -np.asarray(ys)]
        port = np.c_[xs[-2::-1], np.asarray(ys[-2::-1])]
        return np.vstack([star, port])


def build(buf, s, zw, quay_z, gap, q):
    """s: 배치(x, y, yaw, length, beam, livery), zw: 수면, quay_z: 안벽 윗면, gap: 안벽과 뱃전 사이, q: 안벽이 있는 쪽(좌현 +1, 우현 -1)"""
    lv = LIVERY[s.get("livery", "glovis")]
    a = math.radians(s["yaw"])
    u, w = np.array([math.cos(a), math.sin(a)]), np.array([-math.sin(a), math.cos(a)])
    o = np.array([s["x"], s["y"]])
    half, b, length = s["length"] / 2, s["beam"] / 2, s["length"]
    deck, zb = zw + 28.0, zw + 12.5                     # 맨 위 갑판, 파란 아랫단의 위
    hull = Hull(half, b, zw, deck)

    def P(x, y, z):
        c = o + u * x + w * y
        return (float(c[0]), float(c[1]), float(z))

    def face(pts, out, mat, col):
        """배 좌표의 네 꼭짓점. out(배 좌표) 쪽을 보게 감는 방향을 맞춘다."""
        p = np.array(pts, float)
        if float(np.dot(np.cross(p[1] - p[0], p[3] - p[0]), out)) < 0:
            pts = pts[::-1]
        buf.quads([[P(*v) for v in pts]], mat, col)

    def both(pts, mat, col):
        buf.quads([[P(*v) for v in pts], [P(*v) for v in pts[::-1]]], mat, col)

    def box(x0, x1, y0, y1, z0, z1, mat, col, solid=False, roof_col=None):
        c = [P(x0, y0, 0)[:2], P(x1, y0, 0)[:2], P(x1, y1, 0)[:2], P(x0, y1, 0)[:2]]
        buf.prism(c, z0, z1, mat, mat, col, col if roof_col is None else roof_col, base=z0)
        if solid:
            buf.hulls.append(np.array([(x, y, z) for x, y in c for z in (z0, z1)]))

    def side(x0, x1, z0, z1, sgn, mat, col, off=0.05):
        y = sgn * (b + off)
        face([(x0, y, z0), (x1, y, z0), (x1, y, z1), (x0, y, z1)], (0, sgn, 0), mat, col)

    # ---- 선체: 아래부터 수선 띠, 파란 아랫단, 위쪽 선체
    for z0, z1, col, steps in ((zw - 2.5, zw + 1.2, lv["boot"], 3), (zw + 1.2, zb, lv["lower"], 5), (zb, deck, lv["upper"], 6)):
        zs = np.linspace(z0, z1, steps)
        grid = np.array([[(*r, z) for r in hull.ring(z)] for z in zs])              # (층, 둘레, 3)
        di = np.gradient(grid, axis=1)
        dl = np.gradient(grid, axis=0)
        n = np.cross(di, dl)
        n /= np.maximum(np.linalg.norm(n, axis=2, keepdims=True), 1e-9)
        nl, ni = grid.shape[:2]
        v = np.array([P(*p) for p in grid.reshape(-1, 3)])
        nw = np.c_[np.outer(n[..., 0].ravel(), u) + np.outer(n[..., 1].ravel(), w), n[..., 2].ravel()]
        idx = np.arange(nl * ni).reshape(nl, ni)
        a0, a1, a2, a3 = idx[:-1, :-1].ravel(), idx[:-1, 1:].ravel(), idx[1:, 1:].ravel(), idx[1:, :-1].ravel()
        buf.add(v, nw, v[:, :2], np.r_[np.c_[a0, a1, a2], np.c_[a0, a2, a3]], "t_matte", T(col))
        for k in range(steps - 1):                                                  # 선미 판
            xa, xb = hull.stern(zs[k]), hull.stern(zs[k + 1])
            face([(xa, -b, zs[k]), (xa, b, zs[k]), (xb, b, zs[k + 1]), (xb, -b, zs[k + 1])], (-1, 0, 0), "t_matte", T(col))
    top = hull.ring(deck)
    cap = np.array([P(0.0, 0.0, deck)] + [P(x, y, deck) for x, y in top])
    k = len(top)
    fan = [(0, i + 1, i + 2) for i in range(k - 1)] + [(0, k, 1)]
    buf.add(cap, (0, 0, 1), cap[:, :2], fan, "t_matte", T(lv["deck"]))
    x0, ln, _ = hull.entrance(deck)
    outline = [(-half, -b), (x0, -b), (x0 + ln * 0.42, -b * 0.93), (x0 + ln * 0.78, -b * 0.62), (half, 0.0),
               (x0 + ln * 0.78, b * 0.62), (x0 + ln * 0.42, b * 0.93), (x0, b), (-half, b)]
    buf.hulls.append(np.array([P(x, y, z) for x, y in outline for z in (zw - 2.5, deck)]))

    # ---- 갑판 난간: 가로대 두 줄과 기둥
    rail = [(x * (1.0 - 0.3 / half), y * (1.0 - 0.3 / b)) for x, y in top]
    rail.append(rail[0])
    white = T("f0f1ef")
    for (xa, ya), (xb, yb) in zip(rail[:-1], rail[1:]):
        seg = math.hypot(xb - xa, yb - ya)
        if seg < 1e-6:
            continue
        for z in (deck + 0.55, deck + 1.08):
            both([(xa, ya, z), (xb, yb, z), (xb, yb, z + 0.07), (xa, ya, z + 0.07)], "t_matte", white)
        dx, dy = (xb - xa) / seg * 0.04, (yb - ya) / seg * 0.04
        for t in np.arange(0.0, 1.0, min(1.0, 2.4 / seg)):
            x, y = xa + (xb - xa) * t, ya + (yb - ya) * t
            both([(x - dx, y - dy, deck), (x + dx, y + dy, deck), (x + dx, y + dy, deck + 1.15), (x - dx, y - dy, deck + 1.15)], "t_matte", white)
            both([(x + dy, y - dx, deck), (x - dy, y + dx, deck), (x - dy, y + dx, deck + 1.15), (x + dy, y - dx, deck + 1.15)], "t_matte", white)

    # ---- 뱃머리 쪽 거주구와 선교
    house, glass, dark = T(lv["house"]), T("5f7885"), T("1b1f23")
    h1, h2, h3 = deck + 3.2, deck + 6.0, deck + 8.9
    box(half - 44.0, half - 12.0, -b * 0.90, b * 0.90, deck, h1, "t_matte", house, solid=True)
    box(half - 40.0, half - 14.0, -b * 0.82, b * 0.82, h1, h2, "t_matte", house, solid=True)
    xw0, xw1, yw = half - 27.0, half - 16.5, b + 1.6
    box(xw0, xw1, -yw, yw, h2, h3, "t_matte", house, solid=True)
    for sgn in (1, -1):                                                             # 선교 창
        face([(xw0 + 0.4, sgn * (yw + 0.03), h2 + 1.2), (xw1 - 0.4, sgn * (yw + 0.03), h2 + 1.2),
              (xw1 - 0.4, sgn * (yw + 0.03), h2 + 2.4), (xw0 + 0.4, sgn * (yw + 0.03), h2 + 2.4)], (0, sgn, 0), "b_glass", glass)
        for z0, x_from, x_to, yy in ((deck + 1.3, half - 43.0, half - 13.0, b * 0.90), (h1 + 1.1, half - 39.0, half - 15.0, b * 0.82)):
            for x in np.arange(x_from, x_to - 1.0, 2.6):                            # 거주구 창
                face([(x, sgn * (yy + 0.03), z0), (x + 1.0, sgn * (yy + 0.03), z0), (x + 1.0, sgn * (yy + 0.03), z0 + 0.8),
                      (x, sgn * (yy + 0.03), z0 + 0.8)], (0, sgn, 0), "b_glass", dark)
    for x, out in ((xw1 + 0.03, 1), (xw0 - 0.03, -1)):
        face([(x, -yw + 0.4, h2 + 1.2), (x, yw - 0.4, h2 + 1.2), (x, yw - 0.4, h2 + 2.4), (x, -yw + 0.4, h2 + 2.4)], (out, 0, 0), "b_glass", glass)
    xm = half - 23.0                                                                # 레이더 마스트
    box(xm - 0.35, xm + 0.35, -0.35, 0.35, h3, h3 + 9.0, "t_metal", white)
    box(xm - 0.2, xm + 0.2, -3.6, 3.6, h3 + 5.2, h3 + 5.5, "t_metal", white)
    box(xm + 0.3, xm + 1.1, -2.2, 2.2, h3 + 6.6, h3 + 6.9, "t_metal", white)
    for y in (-4.5, 4.5):                                                           # 위성 안테나 덮개
        box(xm - 4.0, xm - 2.4, y - 0.8, y + 0.8, h3, h3 + 1.9, "t_matte", white)
    for y in (-b * 0.45, b * 0.45):                                                 # 뱃머리 계류 장치
        box(half - 9.0, half - 6.0, y - 1.2, y + 1.2, deck, deck + 1.4, "t_metal", T("5a6066"))

    # ---- 굴뚝, 가운데 마스트, 갑판 위 환기구와 계단실
    xf = -half + length * lv["funnel_at"]
    yf = -q * b * 0.42                                                              # 안벽 반대쪽으로 치우친다
    box(xf - 6.0, xf + 6.0, yf - 4.0, yf + 4.0, deck, deck + 6.6, "t_matte", T(lv["funnel"]), solid=True)
    box(xf - 6.0, xf + 6.0, yf - 4.0, yf + 4.0, deck + 6.6, deck + 8.2, "t_matte", T("15171a"))
    for dx in (-2.4, 0.6, 3.2):
        box(xf + dx - 0.55, xf + dx + 0.55, yf - 0.55, yf + 0.55, deck + 8.2, deck + 10.4, "t_metal", T("2a2d30"))
    box(9.7, 10.3, -0.3, 0.3, deck, deck + 12.0, "t_metal", white)
    box(9.8, 10.2, -2.6, 2.6, deck + 9.0, deck + 9.25, "t_metal", white)
    for x in np.arange(-half + 14.0, half - 50.0, 10.0):
        for sgn in (1, -1):
            if abs(x - xf) < 9.0 and sgn * yf > 0:
                continue
            box(x - 0.9, x + 0.9, sgn * (b - 3.9), sgn * (b - 2.1), deck, deck + 2.0, "t_matte", white)
            box(x - 1.1, x + 1.1, sgn * (b - 4.1), sgn * (b - 1.9), deck + 2.0, deck + 2.35, "t_matte", T("d5d8d5"))
    for x in (-half * 0.36, 0.0, half * 0.36):
        box(x - 2.6, x + 2.6, -1.8, 1.8, deck, deck + 2.6, "t_matte", house, solid=True)

    # ---- 뱃전: 측면 램프 문(접어 올린 상태), 구명정 자리, 환기구, 글자
    xd = -half + length * lv["door_at"]
    xl = -half + length * lv["boat_at"]
    span = [(-half + length * f) for f in lv["text_span"]]
    for sgn in (1, -1):
        taken = [(xl - 0.5, xl + 11.5)]
        face([(xl, sgn * (b + 0.04), deck - 7.6), (xl + 11.0, sgn * (b + 0.04), deck - 7.6), (xl + 11.0, sgn * (b + 0.04), deck - 3.6),
              (xl, sgn * (b + 0.04), deck - 3.6)], (0, sgn, 0), "t_matte", T("14171a"))
        ya, yb = sorted((sgn * (b - 0.6), sgn * (b + 0.3)))
        box(xl + 1.3, xl + 9.7, ya, yb, deck - 6.9, deck - 4.7, "t_matte", T("cf5a22"))
        if sgn == q:                                                                # 측면 램프는 안벽 쪽에만 있다
            ya, yb = sorted((sgn * b, sgn * (b + 0.32)))
            box(xd - lv["door_w"] / 2, xd + lv["door_w"] / 2, ya, yb, zb - 0.6, deck - 0.9, "t_matte", T(lv["door_col"]))
            taken.append((xd - lv["door_w"] / 2 - 0.5, xd + lv["door_w"] / 2 + 0.5))
        x_end = hull.entrance(deck - 2.6)[0] - 2.0
        for x in np.arange(-half + 12.0, x_end, 7.0):                               # 갑판 바로 아래 환기구 줄
            if not any(lo - 1.8 < x < hi for lo, hi in taken):
                side(x, x + 1.8, deck - 2.6, deck - 1.8, sgn, "t_matte", T("22272b"))

        # 글자. 우현은 뱃머리가 오른쪽, 좌현은 뱃머리가 왼쪽으로 보이므로 좌현에서는 x 를 뒤집어 쓴다
        text = lv["text"]
        widths = [WIDTH.get(c, 4.0) for c in text]
        ux = (span[1] - span[0]) / (sum(widths) + lv["text_gap"] * (len(text) - 1))
        uz = lv["text_h"] / 6.0
        zc = (zb + deck) / 2 - lv["text_h"] / 2 + 0.6
        th = lv["stroke"]
        run = 0.0
        for c, wd in zip(text, widths):
            for stroke in GLYPH[c]:
                pts = [((span[0] + (run + gx) * ux) if sgn < 0 else (span[1] - (run + gx) * ux), zc + gz * uz) for gx, gz in stroke]
                for (xa, za), (xb, zb_) in zip(pts[:-1], pts[1:]):
                    d = np.array([xb - xa, zb_ - za])
                    d /= np.linalg.norm(d)
                    nrm = np.array([-d[1], d[0]]) * th / 2
                    e = d * th * 0.42
                    quad = [np.array([xa, za]) - e - nrm, np.array([xb, zb_]) + e - nrm, np.array([xb, zb_]) + e + nrm, np.array([xa, za]) - e + nrm]
                    face([(p[0], sgn * (b + 0.06), p[1]) for p in quad], (0, sgn, 0), "t_matte", T(lv["lower"]))
            run += wd + lv["text_gap"]

    # ---- 선미 램프: 안벽 쪽 선미 모서리에서 비스듬히 뒤로 내린다
    sill, land = zw + 5.2, quay_z + 0.05
    phi = math.radians(38.0)
    d = np.array([-math.cos(phi), q * math.sin(phi)])
    e = np.array([-d[1], d[0]])
    hinge = np.array([-half + 3.0, q * (b - 5.0)])
    reach = (gap + 7.0 + 5.0) / math.sin(phi)
    end = hinge + d * reach
    tip = end + d * 3.2                                                             # 끝의 덧판
    wr = 4.6
    drop = 0.35 / max(reach, 1.0)
    door_h = 7.6
    face([(-half - 0.06, q * (b - 10.8), sill), (-half - 0.06, q * (b - 0.2), sill), (-half - 0.06, q * (b - 0.2), sill + door_h),
          (-half - 0.06, q * (b - 10.8), sill + door_h)], (-1, 0, 0), "t_matte", T("0d0f12"))
    side(-half + 0.2, -half + 8.6, sill, sill + door_h, q, "t_matte", T("0d0f12"), off=0.07)

    def slab(c0, c1, z0, z1, half_w, thick, mat, col, shift=0.0, solid=False):
        """c0(z0) 에서 c1(z1) 로 가는 판. shift 는 가운데 선에서 옆으로 옮긴 거리."""
        p = [(*(c0 + e * (shift - half_w)), z0), (*(c0 + e * (shift + half_w)), z0), (*(c1 + e * (shift + half_w)), z1), (*(c1 + e * (shift - half_w)), z1)]
        low = [(x, y, z - thick) for x, y, z in p]
        face(p, (0, 0, 1), mat, col)
        face(low, (0, 0, -1), mat, col)
        for i in range(4):
            j = (i + 1) % 4
            mid = (np.array(p[i][:2]) + np.array(p[j][:2])) / 2 - (c0 + c1) / 2 - e * shift
            face([low[i], low[j], p[j], p[i]], (mid[0], mid[1], 0.0), mat, col)
        if solid:
            buf.hulls.append(np.array([P(*v) for v in p + low]))

    slab(hinge, end, sill, land + 0.12, wr, 0.55, "t_matte", T("6f675a"), solid=True)
    slab(end, tip, land + 0.12, land + 0.02, wr, 0.14, "t_matte", T("6f675a"))
    for sh in (-wr + 0.16, wr - 0.16):                                              # 양옆 노란 턱
        slab(hinge, end, sill + 0.4, land + 0.52, 0.16, 0.4, "t_matte", T("c9a332"), shift=sh)
    for sh in (-wr, wr):                                                            # 문틀 위에서 램프 끝으로 가는 와이어
        p0, p1 = hinge + e * sh * 0.96, end + e * sh
        both([(*p0, sill + door_h - 0.3), (*p1, land + 0.55), (*p1, land + 0.68), (*p0, sill + door_h - 0.17)], "t_metal", T("3b4045"))
    for y in (q * (b - 0.9), q * (b - 10.2)):                                       # 선미 램프 기둥
        ya, yb = sorted((y - 0.4, y + 0.4))
        box(-half + 0.6, -half + 1.4, ya, yb, deck, deck + 3.8, "t_metal", white)
    ya, yb = sorted((q * (b - 0.9), q * (b - 10.2)))
    box(-half + 0.7, -half + 1.3, ya, yb, deck + 3.4, deck + 3.8, "t_metal", white)
    for y in (-b * 0.55, 0.0, b * 0.55):                                            # 선미 계류줄 구멍
        if abs(y - q * (b - 5.5)) > 6.5:
            face([(-half - 0.05, y - 0.9, zw + 13.4), (-half - 0.05, y + 0.9, zw + 13.4), (-half - 0.05, y + 0.9, zw + 14.5),
                  (-half - 0.05, y - 0.9, zw + 14.5)], (-1, 0, 0), "t_matte", T("15181b"))

    # ---- 계류줄과 그 끝의 계선주
    yq = q * (b + gap + 0.9)
    lines = [((half - 14.0, q * hull.breadth(half - 14.0, zw + 15.0), zw + 15.0), (half + 22.0, yq, quay_z + 0.45)),
             ((half - 21.0, q * hull.breadth(half - 21.0, zw + 15.0), zw + 15.0), (half - 52.0, yq, quay_z + 0.45)),
             ((-half + 12.0, q * b, zw + 14.0), (-half + 50.0, yq, quay_z + 0.45)),
             ((-half, q * (b - 14.0), zw + 14.0), (-half - 44.0, yq, quay_z + 0.45))]
    rope = T("c4bc9c")
    for p0, p1 in lines:
        p0, p1 = np.array(p0), np.array(p1)
        run = float(np.linalg.norm(p1 - p0))
        pts = [p0 + (p1 - p0) * t - np.array([0.0, 0.0, 0.035 * run * 4 * t * (1 - t)]) for t in np.linspace(0.0, 1.0, 7)]
        hor = np.array([-(p1 - p0)[1], (p1 - p0)[0], 0.0])
        hor *= 0.04 / np.linalg.norm(hor)
        up = np.array([0.0, 0.0, 0.04])
        for pa, pb in zip(pts[:-1], pts[1:]):
            both([tuple(pa - hor), tuple(pb - hor), tuple(pb + hor), tuple(pa + hor)], "t_matte", rope)
            both([tuple(pa - up), tuple(pb - up), tuple(pb + up), tuple(pa + up)], "t_matte", rope)
        ya, yb = sorted((p1[1] - 0.3, p1[1] + 0.3))
        box(p1[0] - 0.3, p1[0] + 0.3, ya, yb, quay_z, quay_z + 0.62, "t_matte", T("2b2f33"), solid=True)
