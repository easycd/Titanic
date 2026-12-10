"""에셋 구조. 에셋은 파트 트리이고, 파트마다 메시와 충돌용 볼록 껍질을 가진다."""
import math

import numpy as np

import mesh as M

# 껍질을 줄일 때 쓰는 방향 표본
_DIRS = []
for _i in range(40):
    _z = 1 - 2 * (_i + 0.5) / 40
    _r = math.sqrt(1 - _z * _z)
    _a = _i * math.pi * (3 - math.sqrt(5))
    _DIRS.append((_r * math.cos(_a), _r * math.sin(_a), _z))
_DIRS += [(1, 0, 0), (-1, 0, 0), (0, 1, 0), (0, -1, 0), (0, 0, 1), (0, 0, -1)]
_DIRS = np.asarray(_DIRS, float)


def hull_of(points, max_pts=32):
    """점 집합의 볼록 껍질 꼭짓점. 많으면 여러 방향의 극점만 남긴다."""
    pts = np.unique(np.round(np.asarray(points, float), 5), axis=0)
    if len(pts) <= 8:
        return pts
    try:
        from scipy.spatial import ConvexHull
        pts = pts[ConvexHull(pts).vertices]
    except Exception:
        pass
    if len(pts) > max_pts:
        idx = np.unique(np.argmax(pts @ _DIRS.T, axis=0))
        pts = pts[idx]
    return pts


def box_pts(sx, sy, sz, at=(0, 0, 0), r=None):
    p = np.array([(x, y, z) for x in (-sx / 2, sx / 2) for y in (-sy / 2, sy / 2) for z in (-sz / 2, sz / 2)])
    if r is not None:
        p = p @ np.asarray(r).T
    return p + np.asarray(at, float)


class Part:
    def __init__(self, name, parent=None, pos=(0, 0, 0), rpy=(0, 0, 0), joint=None):
        self.name = name
        self.parent = parent
        self.pos = tuple(float(v) for v in pos)
        self.rpy = tuple(float(v) for v in rpy)
        self.joint = joint            # dict(type="revolute"|"prismatic", axis=(x,y,z), lo, hi)
        self.mesh = M.Mesh()
        self.hulls = []

    def add(self, m, hull=True):
        """메시를 붙인다. hull=True 면 그 메시의 볼록 껍질을 충돌체로 넣는다."""
        self.mesh.add(m)
        if hull is True:
            self.hulls.append(hull_of(m.v if m.hull_pts is None else m.hull_pts))
        elif hull is not False and hull is not None:
            self.hulls.append(hull_of(hull))
        return self

    def hull(self, pts):
        self.hulls.append(hull_of(pts))
        return self

    def hull_box(self, sx, sy, sz, at=(0, 0, 0), r=None):
        self.hulls.append(box_pts(sx, sy, sz, at, r))
        return self

    def local(self):
        return M.xform(self.pos, M.rpy(*self.rpy))


class Asset:
    def __init__(self, name, kind="static", **meta):
        self.name = name
        self.kind = kind
        self.meta = meta
        self.parts = []

    def part(self, name="body", parent=None, pos=(0, 0, 0), rpy=(0, 0, 0), joint=None):
        p = Part(name, parent, pos, rpy, joint)
        self.parts.append(p)
        return p

    def get(self, name):
        return next(p for p in self.parts if p.name == name)

    def world(self, name, joints=None):
        """관절값을 넣었을 때 파트의 에셋 기준 변환."""
        p = self.get(name)
        m = p.local()
        if p.joint is not None and joints and name in joints:
            q = joints[name]
            ax = np.asarray(p.joint["axis"], float)
            if p.joint["type"] == "revolute":
                m = m @ M.xform(r=_axis_rot(ax, q))
            else:
                m = m @ M.xform(pos=ax * q)
        if p.parent:
            return self.world(p.parent, joints) @ m
        return m

    def bounds(self):
        lo, hi = np.full(3, 1e9), np.full(3, -1e9)
        for p in self.parts:
            if len(p.mesh.v):
                w = self.world(p.name)
                v = p.mesh.v @ w[:3, :3].T + w[:3, 3]
                lo, hi = np.minimum(lo, v.min(axis=0)), np.maximum(hi, v.max(axis=0))
        return lo, hi

    def describe(self):
        lo, hi = self.bounds()
        return dict(
            name=self.name, kind=self.kind, meta=self.meta,
            bounds=[[round(float(v), 4) for v in lo], [round(float(v), 4) for v in hi]],
            parts=[dict(
                name=p.name, parent=p.parent, pos=list(p.pos), rpy=list(p.rpy), joint=p.joint,
                mesh=f"{self.name}__{p.name}" if len(self.parts) > 1 else self.name,
                tris=int(len(p.mesh.tri)),
                hulls=[[[round(float(c), 4) for c in pt] for pt in h] for h in p.hulls],
            ) for p in self.parts],
        )


def _axis_rot(axis, deg):
    axis = axis / np.linalg.norm(axis)
    a = math.radians(deg)
    k = np.array([[0, -axis[2], axis[1]], [axis[2], 0, -axis[0]], [-axis[1], axis[0], 0]])
    return np.eye(3) + math.sin(a) * k + (1 - math.cos(a)) * (k @ k)
