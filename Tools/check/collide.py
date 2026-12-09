"""간섭 검사. 한 택트 동안의 모든 물체 충돌체를 겹쳐 본다.

    python Tools/check/collide.py [--step 0.5] [--depth] [--only T02,C13]

충돌체는 에셋의 볼록 껍질이다. 맞닿아 있는 것과 겹친 것을 가르려고 껍질을 조금 줄여서 검사한다.
"""
import ctypes
import math
import os
import subprocess
import sys
from collections import defaultdict
import multiprocessing

import numpy as np

import scene as S

SHRINK = 0.006          # 껍질을 줄이는 길이
SEATED = 0.50           # 든 부품이 제자리와 같은 방향으로 이 거리 안에 있으면 끼우는 중으로 본다
PULL_OUT = 0.45         # 공구를 축 방향으로 빼는 동안 허용하는 거리
GRIPPED = 0.03          # 공구가 부품을 잡는 자세에서 이 거리 안이면 잡고 있는 것으로 본다
FENCE_H = 2.0
WORKER_BOX = (0.44, 0.50, 1.76)

_lib = None


def lib():
    global _lib
    if _lib is None:
        so = os.path.join(S.ROOT, "Intermediate", "gjk.so")
        src = os.path.join(S.HERE, "gjk.c")
        if not os.path.exists(so) or os.path.getmtime(so) < os.path.getmtime(src):
            os.makedirs(os.path.dirname(so), exist_ok=True)
            subprocess.check_call(["gcc", "-O2", "-shared", "-fPIC", "-o", so, src, "-lm"])
        _lib = ctypes.CDLL(so)
        _lib.find_overlaps.restype = ctypes.c_int
        _lib.gjk_pair.restype = ctypes.c_int
    return _lib


def shrink(pts, d):
    c = pts.mean(axis=0)
    v = pts - c
    ln = np.linalg.norm(v, axis=1, keepdims=True)
    return c + v * np.clip(1.0 - d / np.maximum(ln, 1e-9), 0.0, 1.0)


def box_hull(sx, sy, sz, at):
    return np.array([(x, y, z) for x in (-sx / 2, sx / 2) for y in (-sy / 2, sy / 2) for z in (-sz / 2, sz / 2)]) \
        + np.asarray(at, float)


class Hulls:
    """에셋 파트별 껍질 (줄인 것)."""

    def __init__(self, assets):
        self.table = {}
        for a in assets.values():
            for p in a.parts:
                self.table[(a.name, p.name)] = [shrink(np.asarray(h, float), SHRINK) for h in p.hulls if len(h) >= 4]

    def of(self, inst):
        out = []
        w = inst.world
        for h in self.table.get((inst.asset, inst.part), ()):
            v = h * np.array([1.0, 1.0, inst.scale_z]) if inst.scale_z != 1.0 else h
            out.append(v @ w[:3, :3].T + w[:3, 3])
        return out


def static_insts(layout, assets):
    insts = S.prop_instances(layout, assets)
    extra = []
    for k, (x0, y0, x1, y1) in enumerate(layout["fences"]):
        ln = math.hypot(x1 - x0, y1 - y0)
        sx, sy = (ln, 0.05) if abs(x1 - x0) > abs(y1 - y0) else (0.05, ln)
        extra.append(("fence", ("fence", k), shrink(box_hull(sx, sy, FENCE_H, ((x0 + x1) / 2, (y0 + y1) / 2,
                                                                                 FENCE_H / 2 + 0.05)), SHRINK)))
    return insts, extra


def dynamic_insts(layout, assets, t):
    return S.carrier_instances(layout, assets, t) + S.robot_instances(layout, assets, t) + \
        S.worker_instances(layout, assets, t)


def worker_boxes(layout, t):
    out = []
    for w in layout["workers"]:
        x, y, yaw, state = S.worker_pose(w, t)
        b = box_hull(*WORKER_BOX, (0, 0, WORKER_BOX[2] / 2 + 0.01))
        out.append((f"worker:{w['id']}", ("worker", w["id"], state), shrink(b @ S.M.rot("z", yaw).T + (x, y, 0), SHRINK)))
    return out


class Frame:
    def __init__(self):
        self.pts, self.offs, self.group, self.dyn, self.info = [], [0], [], [], []
        self.gid = {}

    def add(self, group, tags, asset, pts, dyn, world=None):
        self.pts.append(pts)
        self.offs.append(self.offs[-1] + len(pts))
        self.group.append(self.gid.setdefault(group, len(self.gid)))
        self.dyn.append(1 if dyn else 0)
        self.info.append((group, tags, asset, world))

    def overlaps(self, max_out=200000):
        if not self.pts:
            return []
        pts = np.ascontiguousarray(np.vstack(self.pts), dtype=np.float64)
        offs = np.asarray(self.offs, dtype=np.int32)
        group = np.asarray(self.group, dtype=np.int32)
        dyn = np.asarray(self.dyn, dtype=np.uint8)
        out = np.zeros(2 * max_out, dtype=np.int32)
        n = lib().find_overlaps(pts.ctypes.data_as(ctypes.c_void_p), offs.ctypes.data_as(ctypes.c_void_p),
                                ctypes.c_int(len(self.group)), group.ctypes.data_as(ctypes.c_void_p),
                                dyn.ctypes.data_as(ctypes.c_void_p), out.ctypes.data_as(ctypes.c_void_p),
                                ctypes.c_int(max_out))
        return out[:2 * min(n, max_out)].reshape(-1, 2)

    def depth(self, i, j):
        """겹친 깊이의 대략. 껍질을 더 줄여도 겹치는 가장 큰 단계를 돌려준다."""
        best = 0.0
        for d in (0.01, 0.02, 0.04, 0.08, 0.15):
            a = np.ascontiguousarray(shrink(self.pts[i], d))
            b = np.ascontiguousarray(shrink(self.pts[j], d))
            if not lib().gjk_pair(a.ctypes.data_as(ctypes.c_void_p), ctypes.c_int(len(a)),
                                  b.ctypes.data_as(ctypes.c_void_p), ctypes.c_int(len(b))):
                break
            best = d
        return best


# ---------------------------------------------------------------- 허용하는 접촉
def _seated(layout, assets, held, other, t):
    """로봇이 든 부품이 그 차량의 제자리(또는 거치대의 놓인 자리) 가까이에 있는가."""
    asset = held[2]
    w = held[3]
    og, otags = other[0], other[1]
    if og.startswith("vehicle#"):
        root = S.vehicle_root(layout, int(og.split("#")[1]), t)
        rel = np.linalg.inv(root) @ w
        for c in assets["gv90"].meta["components"]:
            if c["asset"] != asset:
                continue
            want = S.M.xform(c["pos"], S.M.rpy(*c["rpy"]))
            if np.linalg.norm(rel[:3, 3] - want[:3, 3]) < SEATED and np.trace(rel[:3, :3].T @ want[:3, :3]) > 2.999:
                return True
    return False


def _gripping(grips, robot, part):
    """로봇 공구가 그 부품을 잡는 자세에 있는가. 잡기 직전과 놓은 직후에 공구가 부품 안에 들어가 있는 경우다."""
    rid = robot[1][1]
    flange = grips["flange"].get(rid)
    if flange is None or part[3] is None:
        return False
    rel = np.linalg.inv(flange) @ part[3]
    for asset, grip in grips["grip"].get(rid, ()):
        if asset != part[2] or np.trace(rel[:3, :3].T @ grip[:3, :3]) < 2.999:
            continue
        d = rel[:3, 3] - grip[:3, 3]                        # 공구 축(플랜지 X) 방향으로 빼는 중이면 d[0] 만 커진다
        if -GRIPPED < d[0] < PULL_OUT and abs(d[1]) < GRIPPED and abs(d[2]) < GRIPPED:
            return True
    return False


def allowed(layout, assets, fx_of, grips, a, b, t):
    """설계상 맞닿는 쌍이면 True."""
    for x, y in ((a, b), (b, a)):
        xg, xt = x[0], x[1]
        yg, yt = y[0], y[1]
        if xt and xt[0] == "robot" and yt and yt[0] in ("staged", "vehicle") and _gripping(grips, x, y):
            return True
        if xt and xt[0] in ("held", "payload") and _seated(layout, assets, x, y, t):
            return True                                    # 로봇이 끼우는 부품, 매리지 AGV 가 올리는 섀시
        if xt and xt[0] == "held":
            # 집거나 거는 순간의 거치대, 도어 캐리어
            if yg.startswith("prop:") and fx_of.get(yg) == xt[1]:
                return True
        if xt and xt[0] == "staged" and yg.startswith("prop:") and fx_of.get(yg) == xt[1]:
            return True
    return False


def frame_at(layout, assets, hulls, static, t):
    f = Frame()
    for it in dynamic_insts(layout, assets, t):
        if it.asset == "worker":
            continue
        for h in hulls.of(it):
            f.add(it.group, it.tags, it.asset, h, True, it.world)
    for g, tags, h in worker_boxes(layout, t):
        f.add(g, tags, "worker", h, True)
    for g, tags, asset, h in static:
        f.add(g, tags, asset, h, False)
    return f


_ctx = {}


def _work(t):
    layout, assets, hulls, static, fx_of, want_depth = (_ctx[k] for k in ("layout", "assets", "hulls", "static",
                                                                          "fx_of", "depth"))
    f = frame_at(layout, assets, hulls, static, t)
    grips = dict(flange={}, grip={r["id"]: [(pl["asset"], S._m34(pl["grip"])) for pl in r["payload"]]
                                  for r in layout["robots"]})
    for info in f.info:
        if info[1] and info[1][0] == "robot" and info[1][-1] == "tool":
            grips["flange"][info[1][1]] = info[3]
    found = {}
    for i, j in f.overlaps():
        a, b = f.info[i], f.info[j]
        if allowed(layout, assets, fx_of, grips, a, b, t):
            continue
        key = tuple(sorted(((a[0], a[2]), (b[0], b[2]))))
        d = f.depth(i, j) if want_depth else 0.0
        c = (f.pts[i].mean(axis=0) + f.pts[j].mean(axis=0)) / 2
        if key not in found or d > found[key][0]:
            found[key] = (d, [round(float(v), 2) for v in c])
    return t, found


def run(step=0.5, want_depth=True, procs=20, t0=None, span=None):
    layout, assets = S.load()
    hulls = Hulls(assets)
    st_insts, extra = static_insts(layout, assets)
    static = []
    for it in st_insts:
        for h in hulls.of(it):
            static.append((it.group, it.tags, it.asset, h))
    static += [(g, tags, "fence", h) for g, tags, h in extra]
    fx_of = {}
    for p in layout["props"]:
        for fx in layout.get("fixtures", []):
            if fx["asset"] == p["asset"] and abs(fx["x"] - p["x"]) < 1e-3 and abs(fx["y"] - p["y"]) < 1e-3:
                fx_of["prop:" + p["id"]] = fx["robot"]
    _ctx.update(layout=layout, assets=assets, hulls=hulls, static=static, fx_of=fx_of, depth=want_depth)

    # 고정물끼리는 한 번만 본다
    f = Frame()
    for g, tags, asset, h in static:
        f.add(g, tags, asset, h, True)
    fixed = {}
    for i, j in f.overlaps():
        a, b = f.info[i], f.info[j]
        key = tuple(sorted(((a[0], a[2]), (b[0], b[2]))))
        d = f.depth(i, j) if want_depth else 0.0
        if key not in fixed or d > fixed[key][0]:
            fixed[key] = (d, [round(float(v), 2) for v in (f.pts[i].mean(axis=0) + f.pts[j].mean(axis=0)) / 2])

    takt = layout["meta"]["takt"]
    t0 = S.steady_time(layout) if t0 is None else t0
    span = takt if span is None else span
    times = [t0 + k * step for k in range(int(round(span / step)))]
    moving = defaultdict(lambda: [0.0, None, []])
    with multiprocessing.get_context("fork").Pool(procs) as pool:
        for t, found in pool.imap_unordered(_work, times, chunksize=4):
            for key, (d, c) in found.items():
                m = moving[key]
                if d >= m[0]:
                    m[0], m[1] = d, c
                m[2].append(t - t0)
    return fixed, moving, len(static)


def _label(g):
    """슬롯 번호를 지워 같은 종류끼리 묶는다."""
    return g.split("#")[0] if "#" in g else g


def report(fixed, moving, limit=80):
    print(f"고정물끼리 겹침 {len(fixed)}건")
    for (a, b), (d, c) in sorted(fixed.items(), key=lambda kv: -kv[1][0])[:limit]:
        print(f"  {a[0]}[{a[1]}] x {b[0]}[{b[1]}]  깊이>={d:.2f}  위치 {c}")
    merged = defaultdict(lambda: [0.0, None, set(), 0])
    for (a, b), (d, c, ts) in moving.items():
        key = ((_label(a[0]), a[1]), (_label(b[0]), b[1]))
        m = merged[key]
        if d >= m[0]:
            m[0], m[1] = d, c
        m[2].update(round(t % 120.0, 1) for t in ts)
        m[3] += 1
    print(f"움직이는 물체 겹침 {len(merged)}종 ({len(moving)}쌍)")
    for (a, b), (d, c, ts, n) in sorted(merged.items(), key=lambda kv: -kv[1][0])[:limit]:
        ts = sorted(ts)
        print(f"  {a[0]}[{a[1]}] x {b[0]}[{b[1]}]  깊이>={d:.2f}  쌍 {n}  시각 {ts[0]}~{ts[-1]} ({len(ts)}회)  위치 {c}")
    return len(fixed) + len(merged)


if __name__ == "__main__":
    args = sys.argv[1:]
    step = float(args[args.index("--step") + 1]) if "--step" in args else 0.5
    fixed, moving, n_static = run(step, "--no-depth" not in args)
    total = report(fixed, moving, limit=int(args[args.index("--limit") + 1]) if "--limit" in args else 80)
    sys.exit(1 if total else 0)


def probe(t, a_sub, b_sub, layout=None, assets=None):
    """t 시각에 이름에 a_sub, b_sub 가 든 물체끼리 겹치는 껍질의 범위를 찍는다."""
    if layout is None:
        layout, assets = S.load()
    hulls = Hulls(assets)
    st_insts, extra = static_insts(layout, assets)
    static = [(it.group, it.tags, it.asset, h) for it in st_insts for h in hulls.of(it)]
    static += [(g, tags, "fence", h) for g, tags, h in extra]
    f = frame_at(layout, assets, hulls, static, t)
    for i, j in f.overlaps():
        a, b = f.info[i], f.info[j]
        name_a, name_b = f"{a[0]}[{a[2]}]{a[1]}", f"{b[0]}[{b[2]}]{b[1]}"
        if not ((a_sub in name_a and b_sub in name_b) or (a_sub in name_b and b_sub in name_a)):
            continue
        print(name_a, np.round(f.pts[i].min(axis=0), 3), np.round(f.pts[i].max(axis=0), 3))
        print("   x", name_b, np.round(f.pts[j].min(axis=0), 3), np.round(f.pts[j].max(axis=0), 3), "d", f.depth(i, j))
