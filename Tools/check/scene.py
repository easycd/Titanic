"""배치와 에셋을 읽어 특정 시각의 장면을 만든다. 검사와 미리보기가 같이 쓴다.

장면은 Inst 목록이다. Inst 하나는 에셋의 파트 하나와 그 월드 변환이다.
"""
import json
import math
import os
import pickle
import sys
from dataclasses import dataclass, field

import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.abspath(os.path.join(HERE, "..", ".."))
for sub in ("layout", "modeling"):
    sys.path.insert(0, os.path.join(HERE, "..", sub))

import mesh as M
from path import fleet_time, sample


@dataclass
class Inst:
    group: str            # 같이 움직이는 묶음 (예: vehicle#3, robot:T02-R1)
    asset: str
    part: str
    world: np.ndarray
    scale_z: float = 1.0
    tags: tuple = field(default_factory=tuple)


def load():
    layout = json.load(open(os.path.join(ROOT, "Content", "Data", "layout.json"), encoding="utf-8"))
    assets = pickle.load(open(os.path.join(ROOT, "Intermediate", "modeling", "assets.pkl"), "rb"))
    return layout, assets


def pose_matrix(x, y, z, yaw):
    return M.xform((x, y, z), M.rot("z", yaw))


def _channel_values(asset, z_track, lift, aux):
    """채널 규칙을 풀어 파트별 (이동, z 배율) 을 구한다."""
    move, scale = {}, {}
    for ch in asset.meta.get("channels", []):
        src = lift if ch["src"] == "lift" else aux
        v = ch["k"] * src + ch["b"]
        if ch["mode"] == "move_z":
            if ch.get("rel") == "world":
                v -= z_track
            move[ch["part"]] = np.array([0.0, 0.0, v])
        elif ch["mode"] == "move_y":
            move[ch["part"]] = np.array([0.0, v, 0.0])
        elif ch["mode"] == "scale_z":
            if ch.get("rel") == "gap":
                v += z_track
            scale[ch["part"]] = max(v, 0.01)
    return move, scale


def part_worlds(asset, root, move=None, joints=None):
    """파트별 월드 변환. move 는 파트 원점에 더하는 이동, joints 는 회전 관절값(도)."""
    out = {}
    move = move or {}

    def world(name):
        if name in out:
            return out[name]
        p = asset.get(name)
        m = p.local()
        if name in move:
            m = m @ M.xform(move[name])
        if joints and name in joints and p.joint and p.joint["type"] == "revolute":
            from asset import _axis_rot
            m = m @ M.xform(r=_axis_rot(np.asarray(p.joint["axis"], float), joints[name]))
        out[name] = (world(p.parent) if p.parent else root) @ m
        return out[name]

    for p in asset.parts:
        world(p.name)
    return out


def carrier_instances(layout, assets, t, only=None):
    takt = layout["meta"]["takt"]
    insts = []
    for tid, tr in layout["tracks"].items():
        if only and tid not in only:
            continue
        if tid == "vehicle":
            insts += vehicle_instances(layout, assets, t)
            continue
        asset = assets[tr["carrier"]]
        for i in range(tr["count"]):
            tau = fleet_time(t, i, takt, tr["t_start"], tr["period"])
            x, y, z, yaw, lift, aux = sample(tr["keys"], tau)
            root = pose_matrix(x, y, z, yaw)
            move, scale = _channel_values(asset, z, lift, aux)
            worlds = part_worlds(asset, root, move)
            g = f"{tid}#{i}"
            for p in asset.parts:
                insts.append(Inst(g, asset.name, p.name, worlds[p.name], scale.get(p.name, 1.0), ("carrier", tid)))
            for at in asset.meta.get("attach", []):
                m = root @ M.xform(at["pos"], M.rpy(*at["rpy"]))
                insts.append(Inst(g, at["asset"], "body", m, 1.0, ("carrier", tid)))
            for pl in tr.get("payload", []):
                if not (pl["t_on"] <= tau < pl["t_off"]):
                    continue
                if "slots" in asset.meta and pl["slot"] in asset.meta["slots"]:
                    m = worlds["frame"] @ M.xform(asset.meta["slots"][pl["slot"]])
                else:
                    m = worlds[asset.meta.get("payload_part", asset.parts[0].name)] @ \
                        M.xform((0, 0, asset.meta.get("payload_z", 0.0)))
                insts.append(Inst(g, pl["asset"], "body", m, 1.0, ("payload", tid)))
    return insts


def steady_time(layout):
    """모든 캐리어가 주기 운행에 들어간 시각. 경로가 주기 함수라서 0 부터 정상 상태다."""
    return 0.0


def vehicle_root(layout, i, t):
    tr = layout["tracks"]["vehicle"]
    tau = fleet_time(t, i, layout["meta"]["takt"], tr["t_start"], tr["period"])
    x, y, z, yaw, _, _ = sample(tr["keys"], tau)
    return pose_matrix(x, y, z, yaw)


def vehicle_instances(layout, assets, t):
    takt = layout["meta"]["takt"]
    tr = layout["tracks"]["vehicle"]
    car = assets["gv90"]
    insts = []
    for i in range(tr["count"]):
        tau = fleet_time(t, i, takt, tr["t_start"], tr["period"])
        if tau > tr["keys"][-1][0]:
            continue                                       # 출고 뒤 다음 투입을 기다리는 슬롯
        x, y, z, yaw, _, _ = sample(tr["keys"], tau)
        root = pose_matrix(x, y, z, yaw)
        for c in car.meta["components"]:
            spans = tr["bom"].get(c["name"], [])
            if not any(a <= tau < b for a, b in spans):
                continue
            m = root @ M.xform(c["pos"], M.rpy(*c["rpy"]))
            insts.append(Inst(f"vehicle#{i}", c["asset"], "body", m, 1.0, ("vehicle", c["name"])))
    return insts


def robot_base_x(r, t):
    tr = r["track"]
    if tr is None:
        return r["x"]
    tau = (t - tr["t_in"]) % tr["period"]
    a, b = tr["t_start"], tr["t_start"] + tr["t_track"]
    if tau < a:
        f = 0.0
    elif tau < b:
        f = (tau - a) / tr["t_track"]
    else:
        f = max(0.0, 1.0 - (tau - b) / tr["t_return"])
    return r["x"] + tr["dir"] * tr["length"] * f


def robot_tau(layout, r, t):
    """공정에 차량이 들어온 뒤 지난 시간."""
    period = r["program"]["period"]
    return (t - r["t_in"]) % period


def robot_joints(r, tau):
    """프로그램 키 사이를 선형으로 잇는다. 키는 이미 가감속이 들어간 표본이다."""
    keys = r["program"]["keys"]
    if tau <= keys[0][0]:
        return keys[0][1:7]
    for a, b in zip(keys, keys[1:]):
        if a[0] <= tau <= b[0]:
            f = (tau - a[0]) / max(b[0] - a[0], 1e-9)
            return [a[k] + (b[k] - a[k]) * f for k in range(1, 7)]
    return keys[-1][1:7]


def _m34(v):
    m = np.eye(4)
    m[:3, :] = np.asarray(v, float).reshape(3, 4)
    return m


def _between(tau, a, b):
    """주기를 넘어가는 구간도 다룬다."""
    return a <= tau < b if a <= b else (tau >= a or tau < b)


def robot_instances(layout, assets, t):
    insts = []
    for r in layout["robots"]:
        asset = assets[f"robot_{r['model']}"]
        x = robot_base_x(r, t)
        g = f"robot:{r['id']}"
        tag = ("robot", r["id"])
        if r["mount"] == "gantry":
            root = M.xform((x, r["y"], r["z"]), M.rot("z", r["yaw"]) @ M.rot("x", 180.0))
        else:
            root = pose_matrix(x, r["y"], r["z"], r["yaw"])
        tau = robot_tau(layout, r, t)
        q = robot_joints(r, tau)
        worlds = part_worlds(asset, root, joints={f"j{k + 1}": q[k] for k in range(6)})
        for p in asset.parts:
            insts.append(Inst(g, asset.name, p.name, worlds[p.name], 1.0, tag + (p.name,)))
        insts.append(Inst(g, f"tool_{r['tool']}", "body", worlds["j6"], 1.0, tag + ("tool",)))
        for e in r["extras"]:
            insts.append(Inst(g, e["asset"], "body", pose_matrix(x, r["y"], e["z"], r["yaw"]), 1.0, tag + ("base",)))
        for pl in r["payload"]:
            if _between(tau, pl["t_on"], pl["t_off"]):
                insts.append(Inst(g, pl["asset"], "body", worlds["j6"] @ _m34(pl["grip"]), 1.0,
                                  ("held", r["id"], pl["asset"])))
            elif pl["stage"] is not None and _between(tau, pl["stage_from"], pl["t_on"]):
                insts.append(Inst(f"staged:{r['id']}", pl["asset"], "body", _m34(pl["stage"]), 1.0,
                                  ("staged", r["id"], pl["asset"])))
    return insts


WALK_BACK = 1.2      # 작업자가 공정 시작점으로 돌아가는 속도 (m/s)


SIDE_STEP = 0.5      # 차를 따라갈 때 한 번에 옮기는 거리 (m)
STEP_TIME = 1.0      # 그 한 걸음에 걸리는 시간 (s)


def follow_steps(s, dist, speed):
    """차가 s 만큼 갔을 때 따라가는 작업자가 간 거리와 걸음 진행도(0~1, 서 있으면 0).

    차는 계속 흐르지만 사람은 서서 일하다가 차가 반걸음 앞서면 한 걸음 옮긴다. 시작과 끝은 차와 같다.
    """
    n = max(1, int(round(dist / SIDE_STEP)))
    length = dist / n
    u = min(max(s / length, 0.0), float(n))
    k = math.floor(u)
    f = u - k
    width = min(1.0, STEP_TIME * speed / length)
    g = min(max((f - 0.5) / width + 0.5, 0.0), 1.0)
    return length * (k + g * g * (3.0 - 2.0 * g)), (g if 0.0 < g < 1.0 else 0.0)


def worker_pose(w, t):
    """작업자의 (x, y, yaw, 상태). 이동 라인에서는 차량을 따라 걷고 남는 시간에 돌아온다."""
    wk = w["walk"]
    if not wk:
        return w["x"], w["y"], w["yaw"], w["pose"]
    tau = (t - wk["t_in"]) % wk["period"]
    dist = wk["speed"] * wk["t_work"]
    a, b = wk["t_start"], wk["t_start"] + wk["t_work"]
    if tau < a:
        return w["x"], w["y"], w["yaw"], "idle"
    if tau < b:
        gone, _ = follow_steps(dist * (tau - a) / wk["t_work"], dist, wk["speed"])
        return w["x"] + wk["dir"] * gone, w["y"], w["yaw"], "work"
    f = 1.0 - (tau - b) * WALK_BACK / max(dist, 1e-6)
    if f <= 0.0:
        return w["x"], w["y"], w["yaw"], "idle"
    return w["x"] + wk["dir"] * dist * f, w["y"], 90.0 - 90.0 * wk["dir"] + 180.0, "walk"


def worker_instances(layout, assets, t):
    insts = []
    for w in layout["workers"]:
        x, y, yaw, state = worker_pose(w, t)
        if "worker" in assets:
            a = assets["worker"]
            root = pose_matrix(x, y, 0.0, yaw)
            joints = a.meta["poses"].get(state, {})
            for part in a.parts:
                insts.append(Inst("worker:" + w["id"], "worker", part.name, root @ a.world(part.name, joints), 1.0,
                                  ("worker", w["id"], state)))
    return insts


def prop_instances(layout, assets):
    insts = []
    for p in layout["props"]:
        if p["asset"] not in assets:
            continue
        a = assets[p["asset"]]
        root = pose_matrix(p["x"], p["y"], p["z"], p["yaw"])
        for part in a.parts:
            insts.append(Inst("prop:" + p["id"], a.name, part.name, root @ part.local(), 1.0, ("prop", p.get("tag"))))
    for name in layout.get("baked", []):
        if name in assets:
            for part in assets[name].parts:
                insts.append(Inst("site:" + name, name, part.name, np.eye(4), 1.0, ("site",)))
    return insts


def render_items(insts, assets, box=None):
    """Inst 목록을 렌더러 입력으로 바꾼다. box=(x0, y0, x1, y1) 밖의 것은 뺀다."""
    items = []
    for it in insts:
        w = it.world
        if box is not None and not (box[0] <= w[0, 3] <= box[2] and box[1] <= w[1, 3] <= box[3]) \
                and not it.group.startswith("site:"):
            continue
        m = assets[it.asset].get(it.part).mesh
        if len(m.tri) == 0:
            continue
        v = m.v * np.array([1.0, 1.0, it.scale_z])
        v = v @ w[:3, :3].T + w[:3, 3]
        n = m.n @ w[:3, :3].T
        items.append((v, n, m.tri, m.mat))
    return items
