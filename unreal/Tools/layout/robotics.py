"""6축 로봇 기구학과 동작 프로그램 생성.

관절 구성은 modeling/a_robots.py 와 같다. J1 은 Z, J2·J3·J5 는 Y, J4·J6 은 X 축으로 돈다.
플랜지 좌표계는 +X 가 플랜지 바깥쪽이다. 각도는 도 단위.
"""
import math

import numpy as np

STEP = 0.5      # 프로그램 표본 간격 (초)


def rot(axis, deg):
    a = math.radians(deg)
    c, s = math.cos(a), math.sin(a)
    if axis == "x":
        return np.array([[1, 0, 0], [0, c, -s], [0, s, c]], float)
    if axis == "y":
        return np.array([[c, 0, s], [0, 1, 0], [-s, 0, c]], float)
    return np.array([[c, -s, 0], [s, c, 0], [0, 0, 1]], float)


def xf(pos=(0, 0, 0), r=None):
    m = np.eye(4)
    if r is not None:
        m[:3, :3] = r
    m[:3, 3] = pos
    return m


def pose(pos, x, z=(0, 0, 1)):
    """원점 pos, X 축이 x 방향인 변환. Z 축은 z 에 가장 가깝게 잡는다."""
    x = np.asarray(x, float)
    x = x / np.linalg.norm(x)
    z = np.asarray(z, float)
    y = np.cross(z, x)
    y = y / np.linalg.norm(y)
    z = np.cross(x, y)
    m = np.eye(4)
    m[:3, 0], m[:3, 1], m[:3, 2], m[:3, 3] = x, y, z, pos
    return m


def inv(m):
    r = m[:3, :3].T
    out = np.eye(4)
    out[:3, :3] = r
    out[:3, 3] = -r @ m[:3, 3]
    return out


def shift(m, dx=0.0, dy=0.0, dz=0.0, local=False):
    """변환을 평행 이동한 사본. local 이면 자기 축 기준."""
    out = m.copy()
    d = np.array([dx, dy, dz], float)
    out[:3, 3] += m[:3, :3] @ d if local else d
    return out


def fk(spec, q):
    """베이스 기준 플랜지 변환."""
    m = xf(r=rot("z", q[0]))
    m = m @ xf((spec["a1"], 0, spec["d1"]), rot("y", q[1]))
    m = m @ xf((0, 0, spec["a2"]), rot("y", q[2]))
    m = m @ xf((spec["d4"], 0, spec["a3"]), rot("x", q[3]))
    m = m @ xf(r=rot("y", q[4]))
    m = m @ xf((spec["d6"], 0, 0), rot("x", q[5]))
    return m


def chain(spec, q):
    """베이스 기준의 어깨, 팔꿈치, 손목, 플랜지 변환."""
    m1 = xf(r=rot("z", q[0])) @ xf((spec["a1"], 0, spec["d1"]), rot("y", q[1]))
    m2 = m1 @ xf((0, 0, spec["a2"]), rot("y", q[2]))
    m3 = m2 @ xf((spec["d4"], 0, spec["a3"]), rot("x", q[3])) @ xf(r=rot("y", q[4]))
    m4 = m3 @ xf((spec["d6"], 0, 0), rot("x", q[5]))
    return m1, m2, m3, m4


def _near(angle, ref):
    """ref 에 가장 가까운 동치 각."""
    return angle + 360.0 * round((ref - angle) / 360.0)


def ik(spec, target, seed, limits, elbow=1):
    """플랜지 목표(베이스 기준 4x4)의 관절각. seed 에 가까운 해를 고른다. 못 닿으면 None."""
    r = target[:3, :3]
    p = target[:3, 3]
    w = p - spec["d6"] * r[:, 0]
    l1 = spec["a2"]
    l2 = math.hypot(spec["d4"], spec["a3"])
    alpha0 = math.degrees(math.atan2(spec["d4"], spec["a3"]))
    best, best_cost = None, 1e18
    for back in (False, True):
        q1 = math.degrees(math.atan2(w[1], w[0])) if math.hypot(w[0], w[1]) > 1e-6 else seed[0]
        rad = math.hypot(w[0], w[1])
        if back:
            q1 += 180.0
            rad = -rad
        q1 = _near(q1, seed[0])
        if q1 > limits[0][1]:
            q1 -= 360.0
        elif q1 < limits[0][0]:
            q1 += 360.0
        rr = rad - spec["a1"]
        h = w[2] - spec["d1"]
        d2 = rr * rr + h * h
        cg = (d2 - l1 * l1 - l2 * l2) / (2 * l1 * l2)
        if abs(cg) > 1.0:
            continue
        gamma = elbow * math.acos(cg)
        th1 = math.atan2(rr, h) - math.atan2(l2 * math.sin(gamma), l1 + l2 * math.cos(gamma))
        q2 = math.degrees(th1)
        q3 = math.degrees(gamma) - alpha0
        m = (rot("z", q1) @ rot("y", q2 + q3)).T @ r
        for sign in (1, -1):
            cb = max(-1.0, min(1.0, m[0, 0]))
            q5 = sign * math.degrees(math.acos(cb))
            if abs(math.sin(math.radians(q5))) < 1e-5:
                q4 = seed[3]
                q6 = math.degrees(math.atan2(m[2, 1], m[1, 1])) - q4
            else:
                q4 = math.degrees(math.atan2(sign * m[1, 0], -sign * m[2, 0]))
                q6 = math.degrees(math.atan2(sign * m[0, 1], sign * m[0, 2]))
            q = [q1, q2, q3, _near(q4, seed[3]), q5, _near(q6, seed[5])]
            if any(not (lo - 1e-6 <= v <= hi + 1e-6) for v, (lo, hi) in zip(q, limits)):
                continue
            cost = sum(wt * (a - b) ** 2 for a, b, wt in zip(q, seed, (4, 2, 2, 1, 1, 1)))
            if cost < best_cost:
                best, best_cost = q, cost
    return best


def _smooth(u):
    return u * u * (3 - 2 * u)


def _rotvec(r):
    """회전 행렬을 축·각 벡터로."""
    c = max(-1.0, min(1.0, (np.trace(r) - 1) / 2))
    ang = math.acos(c)
    if ang < 1e-9:
        return np.zeros(3)
    if math.pi - ang < 1e-6:
        w, v = np.linalg.eigh((r + np.eye(3)) / 2)
        return v[:, int(np.argmax(w))] * ang
    ax = np.array([r[2, 1] - r[1, 2], r[0, 2] - r[2, 0], r[1, 0] - r[0, 1]]) / (2 * math.sin(ang))
    return ax * ang


def _from_rotvec(v):
    ang = np.linalg.norm(v)
    if ang < 1e-12:
        return np.eye(3)
    k = v / ang
    kx = np.array([[0, -k[2], k[1]], [k[2], 0, -k[0]], [-k[1], k[0], 0]])
    return np.eye(3) + math.sin(ang) * kx + (1 - math.cos(ang)) * (kx @ kx)


def blend(a, b, u):
    """두 변환 사이를 u 만큼 보간한다. 위치는 직선, 자세는 최단 회전."""
    out = np.eye(4)
    out[:3, 3] = a[:3, 3] + (b[:3, 3] - a[:3, 3]) * u
    out[:3, :3] = a[:3, :3] @ _from_rotvec(_rotvec(a[:3, :3].T @ b[:3, :3]) * u)
    return out


class Program:
    """한 주기 동작. 단계는 시간 순서로 넣는다.

    frames: 이름 -> f(tau) 4x4. "base" 는 로봇 베이스, "world" 는 고정 좌표.
    """

    def __init__(self, spec, limits, frames, home, period, elbow=1):
        self.spec, self.limits, self.frames, self.period, self.elbow = spec, limits, frames, period, elbow
        self.steps = [(0.0, "q", None, list(home))]
        self.payload = []
        self.errors = []
        self._last = None

    def q(self, t, joints):
        self.steps.append((t, "q", None, list(joints)))
        self._last = None
        return self

    def ptp(self, t, frame, target):
        self.steps.append((t, "ptp", frame, target))
        self._last = (frame, target)
        return self

    def lin(self, t, frame, target):
        self.steps.append((t, "lin", frame, target))
        self._last = (frame, target)
        return self

    def hold(self, t):
        """마지막 목표를 그 좌표계에서 유지한다 (움직이는 차량을 따라갈 때 쓴다)."""
        frame, target = self._last
        return self.lin(t, frame, target)

    def grab(self, t, asset, grip, stage=None, stage_from=None):
        """t 부터 부품을 든다. grip 은 플랜지 기준 부품 원점. stage 는 집기 전 부품이 놓인 월드 변환."""
        self.payload.append(dict(asset=asset, grip=grip, t_on=t, t_off=None, stage=stage, stage_from=stage_from))
        return self

    def release(self, t):
        self.payload[-1]["t_off"] = t
        return self

    def _frame(self, name, t):
        return np.eye(4) if name == "world" else self.frames[name](t)

    def _solve(self, name, target, t, seed):
        goal = inv(self.frames["base"](t)) @ self._frame(name, t) @ target
        return ik(self.spec, goal, seed, self.limits, self.elbow)

    def solve(self):
        """표본 키 [tau, q1..q6] 목록을 만든다."""
        cur = list(self.steps[0][3])
        t_prev = 0.0
        keys = [[0.0] + cur]
        for t, kind, frame, target in self.steps[1:]:
            if t < t_prev - 1e-9:
                raise ValueError(f"단계 시간이 거꾸로 감: {t_prev} -> {t}")
            n = max(1, int(math.ceil((t - t_prev) / STEP - 1e-9)))
            if kind in ("q", "ptp"):
                goal = target if kind == "q" else self._solve(frame, target, t, cur)
                if goal is None:
                    self.errors.append(f"{t:.1f}s 목표에 닿지 않음")
                    goal = cur
                for i in range(1, n + 1):
                    u = _smooth(i / n)
                    keys.append([t_prev + (t - t_prev) * i / n] + [a + (b - a) * u for a, b in zip(cur, goal)])
                cur = list(goal)
            else:
                start = inv(self._frame(frame, t_prev)) @ self.frames["base"](t_prev) @ fk(self.spec, cur)
                failed = False
                for i in range(1, n + 1):
                    ti = t_prev + (t - t_prev) * i / n
                    sol = self._solve(frame, blend(start, target, _smooth(i / n)), ti, cur)
                    if sol is None:
                        failed = True
                        sol = cur
                    cur = list(sol)
                    keys.append([ti] + cur)
                if failed:
                    self.errors.append(f"{t_prev:.1f}~{t:.1f}s 직선 구간에서 닿지 않음")
            t_prev = t
        if t_prev < self.period:
            keys.append([self.period] + cur)
        return _prune(keys)


def _prune(keys, tol=0.03):
    """직선 보간으로 대신할 수 있는 키를 뺀다."""
    out = [keys[0]]
    i = 0
    while i < len(keys) - 1:
        j = i + 1
        while j + 1 < len(keys):
            a, b = keys[i], keys[j + 1]
            ok = True
            for k in range(i + 1, j + 1):
                f = (keys[k][0] - a[0]) / (b[0] - a[0])
                if any(abs(a[c] + (b[c] - a[c]) * f - keys[k][c]) > tol for c in range(1, 7)):
                    ok = False
                    break
            if not ok:
                break
            j += 1
        out.append(keys[j])
        i = j
    return [[round(v, 3) for v in k] for k in out]
