"""시간 기준 경로. 키 하나는 [t, x, y, z, yaw, lift, aux] 이고 사이 구간은 선형 보간한다.

단위는 m, 초, 도. yaw 는 +X 에서 반시계 방향이며 누적값이라 360 을 넘을 수 있다.
"""
import math

ARC_STEP_DEG = 3.0


class Path:
    def __init__(self, t, x, y, yaw=0.0, z=0.0, lift=0.0, aux=0.0):
        self.keys = [[float(t), float(x), float(y), float(z), float(yaw), float(lift), float(aux)]]

    @property
    def t(self):
        return self.keys[-1][0]

    @property
    def pos(self):
        k = self.keys[-1]
        return k[1], k[2]

    @property
    def yaw(self):
        return self.keys[-1][4]

    def _push(self, t, **ch):
        k = list(self.keys[-1])
        if t < k[0] - 1e-6:
            raise ValueError(f"시간이 거꾸로 감: {k[0]:.2f} -> {t:.2f}")
        k[0] = float(t)
        idx = {"x": 1, "y": 2, "z": 3, "yaw": 4, "lift": 5, "aux": 6}
        for name, v in ch.items():
            if v is not None:
                k[idx[name]] = float(v)
        self.keys.append(k)
        return self

    def _end_time(self, dist, speed, dur, until):
        if until is not None:
            return until
        if dur is not None:
            return self.t + dur
        return self.t + dist / speed

    def wait(self, dur=None, until=None, lift=None, aux=None, z=None, yaw=None):
        """제자리에서 시간만 보낸다. lift, aux, z, yaw 를 주면 그 사이에 바꾼다."""
        return self._push(self._end_time(0.0, 1.0, dur, until), lift=lift, aux=aux, z=z, yaw=yaw)

    def move(self, x, y, speed=None, dur=None, until=None, yaw=None, lift=None, aux=None, z=None):
        """직선 이동. yaw 를 주면 이동하면서 그 값까지 돌린다."""
        x0, y0 = self.pos
        d = math.hypot(x - x0, y - y0)
        return self._push(self._end_time(d, speed, dur, until), x=x, y=y, yaw=yaw, lift=lift, aux=aux, z=z)

    def arc(self, cx, cy, sweep, speed=None, dur=None, until=None, lift=None, z=None):
        """(cx, cy) 를 중심으로 sweep 도만큼 돈다. 양수가 반시계. yaw 는 접선을 따른다."""
        x0, y0 = self.pos
        r = math.hypot(x0 - cx, y0 - cy)
        a0 = math.atan2(y0 - cy, x0 - cx)
        length = abs(math.radians(sweep)) * r
        t0 = self.t
        t1 = self._end_time(length, speed, dur, until)
        yaw0 = self.yaw
        k0 = self.keys[-1]
        n = max(1, int(math.ceil(abs(sweep) / ARC_STEP_DEG)))
        for i in range(1, n + 1):
            f = i / n
            a = a0 + math.radians(sweep) * f
            self._push(
                t0 + (t1 - t0) * f,
                x=cx + r * math.cos(a),
                y=cy + r * math.sin(a),
                yaw=yaw0 + sweep * f,
                lift=None if lift is None else k0[5] + (lift - k0[5]) * f,
                z=None if z is None else k0[3] + (z - k0[3]) * f,
            )
        return self

    def extend(self, keys):
        for k in keys:
            if k[0] < self.t - 1e-6:
                raise ValueError("이어 붙이는 키의 시간이 앞섬")
            self.keys.append(list(k))
        return self

    def cleaned(self):
        """시간이 같은 중복 키를 지운 목록."""
        out = [self.keys[0]]
        for k in self.keys[1:]:
            if k[0] - out[-1][0] < 1e-9:
                out[-1] = k
            else:
                out.append(k)
        return [[round(v, 4) for v in k] for k in out]


def sample(keys, t):
    """t 시각의 [x, y, z, yaw, lift, aux]."""
    if t <= keys[0][0]:
        return keys[0][1:]
    if t >= keys[-1][0]:
        return keys[-1][1:]
    lo, hi = 0, len(keys) - 1
    while hi - lo > 1:
        mid = (lo + hi) // 2
        if keys[mid][0] <= t:
            lo = mid
        else:
            hi = mid
    a, b = keys[lo], keys[hi]
    f = (t - a[0]) / (b[0] - a[0])
    return [a[i] + (b[i] - a[i]) * f for i in range(1, 7)]


def window(keys, t0, t1):
    """[t0, t1] 구간만 잘라낸 키. 양 끝은 보간해서 넣는다."""
    out = [[t0] + sample(keys, t0)]
    out += [list(k) for k in keys if t0 < k[0] < t1]
    out.append([t1] + sample(keys, t1))
    return out


def fleet_time(t, index, takt, t_start, period):
    """index 번째 캐리어가 전역 시각 t 에 따라야 할 경로상의 시각."""
    return t_start + (t - index * takt - t_start) % period
