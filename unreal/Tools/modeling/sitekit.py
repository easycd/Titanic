"""외부 모델(a_site)용 도구. 수십만 삼각형을 다루므로 배열을 모았다가 한 번에 메시로 만든다."""
import math

import numpy as np

import mesh as M


class Buf:
    """정점 배열을 모으는 통. 색 배율(col)은 정점마다 준다."""

    def __init__(self):
        self.v, self.n, self.uv, self.tri, self.col, self.mat = [], [], [], [], [], []
        self.count = 0
        self.hulls = []

    def add(self, v, n, uv, tri, mat, col=None):
        v = np.asarray(v, float).reshape(-1, 3)
        tri = np.asarray(tri, int).reshape(-1, 3)
        if not len(tri):
            return
        self.v.append(v)
        self.n.append(np.broadcast_to(np.asarray(n, float), v.shape))
        self.uv.append(v[:, :2] if uv is None else np.asarray(uv, float).reshape(-1, 2))
        self.tri.append(tri + self.count)
        self.col.append(np.broadcast_to(np.ones(3) if col is None else np.asarray(col, float), v.shape))
        self.mat += [mat] * len(tri) if isinstance(mat, str) else list(mat)
        self.count += len(v)

    def quads(self, p, mat, col=None, uv=None):
        """p: (Q, 4, 3) 반시계 방향 네 꼭짓점. 면마다 평평한 법선."""
        p = np.asarray(p, float).reshape(-1, 4, 3)
        if not len(p):
            return
        n = np.cross(p[:, 1] - p[:, 0], p[:, 3] - p[:, 0])
        n /= np.maximum(np.linalg.norm(n, axis=1, keepdims=True), 1e-12)
        base = np.arange(len(p))[:, None] * 4
        tri = np.concatenate([base + [0, 1, 2], base + [0, 2, 3]], axis=1).reshape(-1, 3)
        c = None
        if col is not None:
            c = np.asarray(col, float)
            c = np.repeat(c, 4, axis=0) if c.ndim == 2 and len(c) == len(p) else c
        self.add(p.reshape(-1, 3), np.repeat(n, 4, axis=0), None if uv is None else np.asarray(uv, float).reshape(-1, 2), tri, mat, c)

    def box(self, x0, y0, z0, x1, y1, z1, mat, col=None, hull=False):
        """축에 나란한 상자. 벽 UV 는 (둘레 길이, 높이) m."""
        c = [(x0, y0), (x1, y0), (x1, y1), (x0, y1)]
        self.prism(c, z0, z1, mat, mat, col, col, base=z0)
        if hull:
            self.hulls.append(np.array([(x, y, z) for x in (x0, x1) for y in (y0, y1) for z in (z0, z1)]))

    def prism(self, poly, z0, z1, wall, roof, wall_col=None, roof_col=None, base=None, roof_uv=None, floor=False):
        """다각형 기둥. 벽 UV 는 (둘레 길이, base 에서 잰 높이), 지붕은 roof_uv(없으면 xy)."""
        p = np.asarray(poly, float)
        if _area(p) < 0:
            p = p[::-1]
        q = np.roll(p, -1, axis=0)
        seg = np.hypot(*(q - p).T)
        run = np.concatenate([[0.0], np.cumsum(seg)])
        b = z0 if base is None else base
        k = len(p)
        quad = np.zeros((k, 4, 3))
        quad[:, 0, :2], quad[:, 1, :2], quad[:, 2, :2], quad[:, 3, :2] = p, q, q, p
        quad[:, 0, 2] = quad[:, 1, 2] = z0
        quad[:, 2, 2] = quad[:, 3, 2] = z1
        uv = np.zeros((k, 4, 2))
        uv[:, 0, 0] = uv[:, 3, 0] = run[:-1]
        uv[:, 1, 0] = uv[:, 2, 0] = run[1:]
        uv[:, 0, 1] = uv[:, 1, 1] = z0 - b
        uv[:, 2, 1] = uv[:, 3, 1] = z1 - b
        self.quads(quad, wall, wall_col, uv)
        if roof:
            tri = np.asarray(M._ear_clip([tuple(a) for a in p]), int).reshape(-1, 3)
            top = np.c_[p, np.full(k, z1)]
            self.add(top, (0, 0, 1), p if roof_uv is None else roof_uv(p), tri, roof, roof_col)
            if floor:
                self.add(np.c_[p, np.full(k, z0)], (0, 0, -1), p, tri[:, ::-1], roof, roof_col)

    def inst(self, tmpl, pos, yaw=None, scale=None, col=None):
        """tmpl(Mesh)을 pos (N, 3) 마다 놓는다. yaw 는 도, scale 은 N 또는 (N, 3), col 은 (N, 3).

        tmpl.col 이 있으면 음수가 아닌 정점은 그 색을 그대로 쓰고(창, 바퀴 등), 음수인 정점만 col 로 칠한다.
        음수의 크기는 밝기 배율이다(-0.7 이면 col 의 70 %).
        """
        pos = np.asarray(pos, float).reshape(-1, 3)
        n = len(pos)
        if not n:
            return
        k = len(tmpl.v)
        v = np.broadcast_to(tmpl.v, (n, k, 3)).copy()
        nr = np.broadcast_to(tmpl.n, (n, k, 3)).copy()
        if scale is not None:
            s = np.asarray(scale, float)
            v *= s[:, None, None] if s.ndim == 1 else s[:, None, :]
        if yaw is not None:
            a = np.radians(np.asarray(yaw, float))
            c, s_ = np.cos(a)[:, None], np.sin(a)[:, None]
            v[..., 0], v[..., 1] = v[..., 0] * c - v[..., 1] * s_, v[..., 0] * s_ + v[..., 1] * c
            nr[..., 0], nr[..., 1] = nr[..., 0] * c - nr[..., 1] * s_, nr[..., 0] * s_ + nr[..., 1] * c
        v += pos[:, None, :]
        tri = (tmpl.tri[None, :, :] + (np.arange(n) * k)[:, None, None]).reshape(-1, 3)
        base = np.ones((k, 3)) if tmpl.col is None else tmpl.col
        cc = np.broadcast_to(base, (n, k, 3)).copy()
        if col is not None:
            paint = (base[:, 0] < 0) if tmpl.col is not None else np.ones(k, bool)
            cc[:, paint, :] = np.asarray(col, float).reshape(n, 1, 3) * np.abs(base[paint])[None]
        self.add(v.reshape(-1, 3), nr.reshape(-1, 3), np.broadcast_to(tmpl.uv, (n, k, 2)).reshape(-1, 2), tri, tmpl.mat * n,
                 np.abs(cc).reshape(-1, 3))

    def mesh(self):
        m = M.Mesh()
        if self.v:
            m.v, m.n, m.uv = np.vstack(self.v), np.vstack(self.n), np.vstack(self.uv)
            m.tri, m.col, m.mat = np.vstack(self.tri), np.vstack(self.col), self.mat
        return m

    def into(self, part):
        """에셋 파트에 메시와 충돌체를 넣는다."""
        part.mesh = self.mesh()
        part.hulls = [np.asarray(h, float) for h in self.hulls]


def _area(p):
    return 0.5 * float(np.sum(p[:, 0] * np.roll(p[:, 1], -1) - np.roll(p[:, 0], -1) * p[:, 1]))


def area(poly):
    return abs(_area(np.asarray(poly, float)))


def painted(m, col=None):
    """틀 메시에 정점 색을 단다. col 이 없으면 놓을 때 주는 색으로 칠할 정점(-1)이다."""
    m = m.copy()
    m.col = np.full((len(m.v), 3), -1.0) if col is None else np.broadcast_to(np.asarray(col, float), (len(m.v), 3)).copy()
    return m


def obb(poly):
    """넓이가 가장 작은 둘러싼 사각형. (중심, 긴 축 단위벡터, 긴 반폭, 짧은 반폭)."""
    p = np.asarray(poly, float)
    best = None
    d = np.roll(p, -1, axis=0) - p
    for e in d:
        ln = math.hypot(e[0], e[1])
        if ln < 0.5:
            continue
        u = e / ln
        w = np.array([-u[1], u[0]])
        a, b = p @ u, p @ w
        size = (a.max() - a.min()) * (b.max() - b.min())
        if best is None or size < best[0]:
            best = (size, u, w, a.min(), a.max(), b.min(), b.max())
    if best is None:
        c = p.mean(axis=0)
        return c, np.array([1.0, 0.0]), 1.0, 1.0
    _, u, w, a0, a1, b0, b1 = best
    c = u * (a0 + a1) / 2 + w * (b0 + b1) / 2
    if a1 - a0 >= b1 - b0:
        return c, u, (a1 - a0) / 2, (b1 - b0) / 2
    return c, w, (b1 - b0) / 2, (a1 - a0) / 2


def obb_hull(poly, z0, z1):
    c, u, hu, hw = obb(poly)
    w = np.array([-u[1], u[0]])
    return np.array([(*(c + su * hu * u + sw * hw * w), z) for su in (-1, 1) for sw in (-1, 1) for z in (z0, z1)])


def resample(pts, step):
    """꺾인 선을 step 이하 간격으로 다시 찍는다. (점, 누적 길이)."""
    p = np.asarray(pts, float)
    seg = np.hypot(*np.diff(p, axis=0).T)
    keep = np.concatenate([[True], seg > 1e-6])
    p = p[keep]
    if len(p) < 2:
        return p, np.zeros(len(p))
    seg = np.hypot(*np.diff(p, axis=0).T)
    run = np.concatenate([[0.0], np.cumsum(seg)])
    out = [0.0]
    for a, b in zip(run[:-1], run[1:]):
        k = max(1, int(math.ceil((b - a) / step)))
        out += [a + (b - a) * (i + 1) / k for i in range(k)]
    s = np.asarray(out)
    return np.c_[np.interp(s, run, p[:, 0]), np.interp(s, run, p[:, 1])], s


def normals(p):
    """꺾인 선의 점마다 왼쪽 단위 법선 (이웃 구간의 평균)."""
    d = np.diff(p, axis=0)
    d /= np.maximum(np.hypot(*d.T), 1e-9)[:, None]
    t = np.vstack([d[:1], (d[:-1] + d[1:]) / 2, d[-1:]])
    t /= np.maximum(np.hypot(*t.T), 1e-9)[:, None]
    return np.c_[-t[:, 1], t[:, 0]], t


def ribbon(buf, p, z, s, width, mat, col=None, offset=0.0, skirt=0.0, top=True):
    """중심선 p (n, 2), 높이 z (n), 누적 길이 s (n) 를 따라 폭 width 의 띠. UV 는 (폭 0~1, 길이 m).
    top 이 거짓이면 윗면 없이 옆면과 밑면만 만든다 (윗면을 roadkit 이 따로 만들 때)."""
    n = len(p)
    if n < 2:
        return
    nl, _ = normals(p)
    c = p + nl * offset
    left, right = c + nl * width / 2, c - nl * width / 2
    v = np.zeros((2 * n, 3))
    v[0::2, :2], v[1::2, :2] = left, right
    v[0::2, 2] = v[1::2, 2] = z
    uv = np.zeros((2 * n, 2))
    uv[0::2, 0], uv[1::2, 0] = 0.0, 1.0
    uv[0::2, 1] = uv[1::2, 1] = s
    i = np.arange(n - 1) * 2
    tri = np.concatenate([np.c_[i, i + 1, i + 3], np.c_[i, i + 3, i + 2]])
    if top:
        buf.add(v, (0, 0, 1), uv, tri, mat, col)
    if skirt > 0:                                         # 옆면과 밑면 (다리 상판)
        for a, b in ((left, 1), (right, -1)):
            q = np.zeros((n - 1, 4, 3))
            q[:, 0, :2], q[:, 1, :2] = (a[:-1], a[1:]) if b < 0 else (a[1:], a[:-1])
            q[:, 2, :2], q[:, 3, :2] = q[:, 1, :2], q[:, 0, :2]
            zz = (z[:-1], z[1:]) if b < 0 else (z[1:], z[:-1])
            q[:, 0, 2], q[:, 1, 2] = zz[0] - skirt, zz[1] - skirt
            q[:, 2, 2], q[:, 3, 2] = zz[1], zz[0]
            buf.quads(q, "g_hard", col=(0.35, 0.35, 0.34))
        q = np.zeros((n - 1, 4, 3))
        q[:, 0, :2], q[:, 1, :2], q[:, 2, :2], q[:, 3, :2] = left[:-1], left[1:], right[1:], right[:-1]
        q[:, 0, 2], q[:, 1, 2], q[:, 2, 2], q[:, 3, 2] = z[:-1] - skirt, z[1:] - skirt, z[1:] - skirt, z[:-1] - skirt
        buf.quads(q, "g_hard", col=(0.28, 0.28, 0.27))


def rnd(seed, n):
    return np.random.default_rng(seed).random(n)
