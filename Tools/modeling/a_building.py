"""건물, 중이층, 천장 설비, 펜스, 천장 레일. 모두 공장 좌표 그대로 만들어 원점에 놓는다.

치수는 Content/Data/layout.json 에서 읽는다. layout/build.py 를 먼저 돌려야 한다.
"""
import json
import math
import os

import numpy as np

import mesh as M
from asset import Asset

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
B = M.box
PIT_ASSETS = ("ok_alignment_rig", "ok_roll_brake", "ok_bsr_drum")
FENCE_H = 2.1
RAIL_H = 0.30
RAIL_HULL = 0.13          # 대차가 레일 아래 플랜지를 감싸므로 충돌체는 그 위부터 둔다


def _layout():
    with open(os.path.join(ROOT, "Content", "Data", "layout.json"), encoding="utf-8") as f:
        return json.load(f)


def tiles(x0, y0, x1, y1, holes):
    """사각형에서 holes (x0, y0, x1, y1) 를 뺀 나머지를 겹치지 않는 사각형으로 나눈다."""
    xs = sorted({x0, x1} | {min(max(v, x0), x1) for h in holes for v in (h[0], h[2])})
    ys = sorted({y0, y1} | {min(max(v, y0), y1) for h in holes for v in (h[1], h[3])})
    out = []
    for ya, yb in zip(ys, ys[1:]):
        run = None
        for xa, xb in zip(xs, xs[1:]):
            cx, cy = (xa + xb) / 2, (ya + yb) / 2
            solid = not any(h[0] < cx < h[2] and h[1] < cy < h[3] for h in holes)
            if solid and run is not None:
                run[2] = xb
            elif solid:
                run = [xa, ya, xb, yb]
                out.append(run)
            else:
                run = None
    return [tuple(r) for r in out]


def _slab(p, rect, z0, z1, mat, hull=True):
    x0, y0, x1, y1 = rect
    p.add(B(x1 - x0, y1 - y0, z1 - z0, mat, at=((x0 + x1) / 2, (y0 + y1) / 2, (z0 + z1) / 2)), hull=hull)


def _outline(p, rect, mat, w=0.10, z=0.004):
    x0, y0, x1, y1 = rect
    for r in ((x0, y0, x1, y0 + w), (x0, y1 - w, x1, y1), (x0, y0 + w, x0 + w, y1 - w), (x1 - w, y0 + w, x1, y1 - w)):
        _slab(p, r, z - 0.003, z, mat, hull=False)


# ---------------------------------------------------------------- 바닥
ROAD_W, SITE = 9.0, 70.0      # 부지 도로 폭, 건물 밖으로 지면이 뻗는 거리


def _ring(p, x0, y0, x1, y1, w, z0, z1, mat, hull=True):
    """사각형 (x0, y0, x1, y1) 바깥을 폭 w 로 두르는 띠."""
    for r in ((x0 - w, y0 - w, x1 + w, y0), (x0 - w, y1, x1 + w, y1 + w), (x0 - w, y0, x0, y1), (x1, y0, x1 + w, y1)):
        _slab(p, r, z0, z1, mat, hull=hull)


def _tree(p, x, y, h=6.0):
    p.add(M.cyl(0.16, h * 0.45, "bark", seg=8, at=(x, y, h * 0.225)))
    for k, (r, z) in enumerate(((h * 0.30, 0.55), (h * 0.25, 0.75), (h * 0.16, 0.92))):
        p.add(M.sphere(r, "leaf", seg=10, rings=6, at=(x + 0.3 * (k - 1), y + 0.2 * (1 - k), h * z)), hull=False)
    p.hull_box(h * 0.5, h * 0.5, h * 0.55, at=(x, y, h * 0.72))


def _lamp_post(p, x, y, dx, dy, h=8.0):
    p.add(M.cone(0.10, 0.06, h, "galvanized", seg=8, at=(x, y, h / 2)))
    p.add(M.pipe([(x, y, h - 0.05), (x + dx * 0.4, y + dy * 0.4, h + 0.35), (x + dx * 1.6, y + dy * 1.6, h + 0.40)], 0.04,
                 "galvanized", seg=6), hull=False)
    p.add(B(0.5, 0.5, 0.10, "paint_grey", at=(x + dx * 1.7, y + dy * 1.7, h + 0.38)), hull=False)
    p.add(B(0.36, 0.36, 0.02, "lamp_white", at=(x + dx * 1.7, y + dy * 1.7, h + 0.32)), hull=False)


def _site(p, bx, by, apron):
    """에이프런 밖: 연석, 부지를 한 바퀴 도는 도로와 차선, 주차장, 잔디, 가로수와 가로등."""
    x0, y0, x1, y1 = -apron, -apron, bx + apron, by + apron
    _ring(p, x0, y0, x1, y1, 0.20, -0.60, 0.0, "concrete")                        # 연석
    c = 0.20
    _ring(p, x0 - c, y0 - c, x1 + c, y1 + c, ROAD_W, -0.60, -0.15, "asphalt")
    m = c + ROAD_W / 2                                      # 중앙선
    for r in ((x0 - m, y0 - m, x1 + m, y0 - m), (x0 - m, y1 + m, x1 + m, y1 + m)):
        n = int((r[2] - r[0]) / 6.0)
        for k in range(n):
            xa = r[0] + 1.5 + k * 6.0
            _slab(p, (xa, r[1] - 0.07, xa + 3.0, r[1] + 0.07), -0.149, -0.146, "line_yellow", hull=False)
    for xc in (x0 - m, x1 + m):
        n = int((y1 - y0 + 2 * m) / 6.0)
        for k in range(n):
            ya = y0 - m + 1.5 + k * 6.0
            _slab(p, (xc - 0.07, ya, xc + 0.07, ya + 3.0), -0.149, -0.146, "line_yellow", hull=False)
    for off in (c + 0.25, c + ROAD_W - 0.25):               # 가장자리 선
        _ring(p, x0 - off, y0 - off, x1 + off, y1 + off, 0.12, -0.149, -0.146, "line_white", hull=False)
    r0 = c + ROAD_W
    gx0, gy0, gx1, gy1 = x0 - r0, y0 - r0, x1 + r0, y1 + r0
    _ring(p, gx0, gy0, gx1, gy1, 0.18, -0.60, -0.03, "concrete")                  # 바깥 연석
    _ring(p, gx0 - 0.18, gy0 - 0.18, gx1 + 0.18, gy1 + 0.18, SITE - apron - r0, -0.60, -0.08, "grass")
    # 직원 주차장: +Y 쪽 잔디 위
    px0, px1, py0 = bx * 0.15, bx * 0.85, gy1 + 4.0
    _slab(p, (px0, gy1 + 0.18, px1, py0 + 17.0), -0.079, -0.06, "asphalt", hull=False)
    n = int((px1 - px0 - 2.0) / 2.6)
    for row in (py0, py0 + 11.0):
        _slab(p, (px0 + 1.0, row + 2.45, px0 + 1.0 + n * 2.6, row + 2.55), -0.059, -0.056, "line_white", hull=False)
        for k in range(n + 1):
            xa = px0 + 1.0 + k * 2.6
            _slab(p, (xa - 0.05, row, xa + 0.05, row + 5.0), -0.059, -0.056, "line_white", hull=False)
    step = 14.0
    k = 0
    xa = gx0 + 6.0
    while xa < gx1 - 4.0:                                   # 가로수와 가로등
        if not (px0 - 2.0 < xa < px1 + 2.0):
            _tree(p, xa, gy1 + 5.0, 5.5 + (k % 3) * 0.6)
        _tree(p, xa + 3.0, gy0 - 5.0, 5.5 + ((k + 1) % 3) * 0.6)
        if k % 2 == 0:
            _lamp_post(p, xa + 7.0, gy1 + 1.2, 0, -1)
            _lamp_post(p, xa + 7.0, gy0 - 1.2, 0, 1)
        xa += step
        k += 1
    ya = gy0 + 8.0
    while ya < gy1 - 6.0:
        _tree(p, gx0 - 5.0, ya, 5.5 + (k % 3) * 0.6)
        _tree(p, gx1 + 5.0, ya + 4.0, 5.5 + ((k + 1) % 3) * 0.6)
        if k % 2 == 0:
            _lamp_post(p, gx0 - 1.2, ya + 7.0, 1, 0)
            _lamp_post(p, gx1 + 1.2, ya + 7.0, -1, 0)
        ya += step
        k += 1


def floor(L):
    bx, by = L["building"]["size"]
    a = Asset("bldg_floor")
    p = a.part()
    pits = []
    for pr in L["props"]:
        if pr["asset"] in PIT_ASSETS:
            xs = [q[0] for q in pr["footprint"]]
            ys = [q[1] for q in pr["footprint"]]
            pits.append((min(xs), min(ys), max(xs), max(ys)))
    for r in tiles(0.0, 0.0, bx, by, pits):
        _slab(p, r, -0.60, 0.0, "floor_epoxy")
    apron, t = 14.0, L["building"]["wall_t"]
    for r in ((-apron, -apron, bx + apron, -t), (-apron, by + t, bx + apron, by + apron),
              (-apron, -t, -t, by + t), (bx + t, -t, bx + apron, by + t)):
        _slab(p, r, -0.60, 0.0, "concrete")
    _slab(p, (-t, -t, bx + t, by + t), -0.90, -0.60, "concrete")                # 기초
    _site(p, bx, by, apron)
    for z in L["zones"]:
        kind = z["kind"]
        if kind == "walkway":
            _slab(p, z["rect"], 0.001, 0.004, "floor_green", hull=False)
            _outline(p, z["rect"], "line_white", w=0.08, z=0.006)
        elif kind == "agv":
            _outline(p, z["rect"], "floor_blue", w=0.12)
        elif kind == "robot_cell":
            _outline(p, z["rect"], "line_yellow", w=0.10)
        elif kind == "backup":
            _outline(p, z["rect"], "line_red", w=0.10)
        else:
            _outline(p, z["rect"], "line_white", w=0.10)
    for s in L["stations"]:                                 # 공정 경계선
        if s.get("moving"):
            half = L["meta"]["pitch"] / 2
            for dx in (-half,):
                _slab(p, (s["x"] + dx - 0.04, s["y"] - 2.2, s["x"] + dx + 0.04, s["y"] + 2.2), 0.001, 0.004, "line_yellow",
                      hull=False)
    return a


# ---------------------------------------------------------------- 외벽과 기둥
def _wall_pieces(length, height, openings, bands):
    """벽을 따라 (u0, u1, z0, z1, 재질) 조각을 만든다. 개구부 자리는 비운다."""
    us = sorted({0.0, length} | {v for o in openings for v in (o["pos"] - o["width"] / 2, o["pos"] + o["width"] / 2)})
    out = []
    for u0, u1 in zip(us, us[1:]):
        uc = (u0 + u1) / 2
        gaps = [(o["sill"], o["sill"] + o["height"]) for o in openings if abs(uc - o["pos"]) < o["width"] / 2]
        zs = sorted({0.0, height} | {v for g in gaps for v in g} | {v for b in bands for v in b[:2]})
        for z0, z1 in zip(zs, zs[1:]):
            zc = (z0 + z1) / 2
            if any(g[0] < zc < g[1] for g in gaps):
                continue
            mat = next((b[2] for b in bands if b[0] < zc < b[1]), "panel_white")
            out.append((u0, u1, z0, z1, mat))
    return out


def shell(L):
    bd = L["building"]
    bx, by = bd["size"]
    t, h = bd["wall_t"], bd["z_roof"]
    a = Asset("bldg_shell")
    p = a.part()
    wb = bd["window_band"]
    frames = {  # 벽: (길이, 벽 좌표 u 와 두께 방향 d 를 월드로 옮기는 함수). d 는 안쪽 면이 0, 바깥이 +
        "W": (by, lambda u, d: (-d, u)), "E": (by, lambda u, d: (bx + d, u)),
        "S": (bx, lambda u, d: (u, -d)), "N": (bx, lambda u, d: (u, by + d)),
    }
    for wall, (length, to) in frames.items():
        ops = [o for o in bd["openings"] if o["wall"] == wall]
        bands = [(0.0, 1.2, "panel_grey")]
        if wall in wb["walls"]:
            bands.append((wb["z0"], wb["z1"], "glass"))
        along_x = wall in "SN"
        ext = t if along_x else 0.0                        # 모서리는 남북 벽이 덮는다
        for u0, u1, z0, z1, mat in _wall_pieces(length, h, ops, bands):
            if u0 == 0.0:
                u0 -= ext
            if u1 == length:
                u1 += ext
            th = 0.06 if mat == "glass" else t
            c = to((u0 + u1) / 2, t / 2)
            size = (u1 - u0, th) if along_x else (th, u1 - u0)
            p.add(B(size[0], size[1], z1 - z0, mat, at=(c[0], c[1], (z0 + z1) / 2)), hull=False)
            hs = (u1 - u0, t) if along_x else (t, u1 - u0)
            p.hull_box(hs[0], hs[1], z1 - z0, at=(c[0], c[1], (z0 + z1) / 2))
        for o in ops:
            u, w, z0, z1 = o["pos"], o["width"], o["sill"], o["sill"] + o["height"]
            for du in (-w / 2 - 0.05, w / 2 + 0.05):       # 문틀
                c = to(u + du, t / 2)
                size = (0.10, t + 0.04) if along_x else (t + 0.04, 0.10)
                p.add(B(size[0], size[1], z1 - z0, "safety_yellow" if o["kind"] != "exit" else "paint_dark",
                        at=(c[0], c[1], (z0 + z1) / 2)), hull=False)
            c = to(u, t / 2)
            size = (w + 0.2, t + 0.04) if along_x else (t + 0.04, w + 0.2)
            p.add(B(size[0], size[1], 0.10, "paint_dark", at=(c[0], c[1], z1 + 0.05)), hull=False)
            if o["kind"] == "exit":                        # 밖으로 열린 문짝
                c = to(u - w / 2 + 0.03, t + w / 2)
                size = (0.05, w) if along_x else (w, 0.05)
                p.add(B(size[0], size[1], z1 - z0 - 0.02, "safety_green", at=(c[0], c[1], (z0 + z1) / 2)))
            else:                                          # 셔터 상자는 벽 바깥에 단다
                c = to(u, t + 0.2)
                size = (w + 0.3, 0.4) if along_x else (0.4, w + 0.3)
                p.add(B(size[0], size[1], 0.4, "panel_grey", at=(c[0], c[1], z1 + 0.3)))
    cs, zt = bd["col_size"], bd["z_truss"]
    for c in bd["columns"]:
        p.add(M.ibeam(zt, h=cs, w=cs, t=0.03, mat="paint_grey", axis="z").move(c["x"], c["y"], zt / 2), hull=False)
        p.add(B(cs + 0.02, cs + 0.02, 1.2, "safety_yellow", at=(c["x"], c["y"], 0.6)), hull=False)
        p.add(B(cs + 0.2, cs + 0.2, 0.03, "steel_dark", at=(c["x"], c["y"], 0.015)), hull=False)
        p.hull_box(cs, cs, zt, at=(c["x"], c["y"], zt / 2))
    return a


# ---------------------------------------------------------------- 지붕
def _strut(p, p0, p1, r=0.06, mat="paint_white"):
    p.add(M.pipe([p0, p1], r, mat, seg=4), hull=False)


def _truss(p, a0, a1, fixed, axis, z0, z1, step=3.0):
    """평행현 트러스. axis 가 'x' 면 X 방향으로 a0..a1, fixed 는 다른 축 좌표."""
    def pt(u, z):
        return (u, fixed, z) if axis == "x" else (fixed, u, z)

    n = max(1, int(round((a1 - a0) / step)))
    du = (a1 - a0) / n
    _strut(p, pt(a0, z0), pt(a1, z0), 0.09)
    _strut(p, pt(a0, z1), pt(a1, z1), 0.09)
    for k in range(n + 1):
        u = a0 + k * du
        _strut(p, pt(u, z0), pt(u, z1), 0.05)
        if k < n:
            lo, hi = (z0, z1) if k % 2 == 0 else (z1, z0)
            _strut(p, pt(u, lo), pt(u + du, hi), 0.05)
    size = (a1 - a0, 0.2, z1 - z0 + 0.2) if axis == "x" else (0.2, a1 - a0, z1 - z0 + 0.2)
    c = pt((a0 + a1) / 2, (z0 + z1) / 2)
    p.hull_box(size[0], size[1], size[2], at=c)


def roof(L):
    bd = L["building"]
    bx, by = bd["size"]
    zt, zr, t = bd["z_truss"], bd["z_roof"], bd["wall_t"]
    a = Asset("bldg_roof")
    p = a.part()
    z0, z1 = zt + 0.10, zr - 0.25
    for x in bd["col_x"]:
        _truss(p, 0.0, by, min(max(x, 0.12), bx - 0.12), "y", z0, z1)
    for y in bd["col_y"]:
        _truss(p, 0.0, bx, min(max(y, 0.12), by - 0.12), "x", z0 + 0.25, z1 - 0.25, step=4.0)
    y = 4.5
    while y < by:                                          # 중도리
        if all(abs(y - cy) > 0.5 for cy in bd["col_y"]):
            p.add(B(bx, 0.10, 0.14, "galvanized", at=(bx / 2, y, zr - 0.08)), hull=False)
        y += 4.5
    sky = [(s["x"] - s["w"] / 2, s["y"] - s["d"] / 2, s["x"] + s["w"] / 2, s["y"] + s["d"] / 2) for s in bd["skylights"]]
    for r in tiles(-t, -t, bx + t, by + t, sky):
        _slab(p, r, zr, zr + 0.15, "roof_metal")
    for r in sky:
        _slab(p, r, zr + 0.05, zr + 0.10, "glass")
        _outline(p, (r[0] - 0.1, r[1] - 0.1, r[2] + 0.1, r[3] + 0.1), "galvanized", w=0.1, z=zr + 0.22)
    return a


# ---------------------------------------------------------------- 중이층
def _handrail(p, x0, y0, x1, y1, z, mat="safety_yellow"):
    ln = math.hypot(x1 - x0, y1 - y0)
    if ln < 0.05:
        return
    n = max(1, int(math.ceil(ln / 1.5)))
    for k in range(n + 1):
        x, y = x0 + (x1 - x0) * k / n, y0 + (y1 - y0) * k / n
        p.add(B(0.04, 0.04, 1.1, mat, at=(x, y, z + 0.55)), hull=False)
    for h, r in ((1.1, 0.022), (0.55, 0.014)):
        p.add(M.pipe([(x0, y0, z + h), (x1, y1, z + h)], r, mat, seg=6), hull=False)
    along_x = abs(x1 - x0) > abs(y1 - y0)
    kick = (ln, 0.01, 0.10) if along_x else (0.01, ln, 0.10)
    p.add(B(kick[0], kick[1], kick[2], mat, at=((x0 + x1) / 2, (y0 + y1) / 2, z + 0.05)), hull=False)
    size = (ln, 0.05, 1.12) if along_x else (0.05, ln, 1.12)
    p.hull_box(size[0], size[1], size[2], at=((x0 + x1) / 2, (y0 + y1) / 2, z + 0.56))


def _rail_runs(a0, a1, gaps):
    """a0..a1 에서 gaps 구간을 뺀 나머지."""
    out, cur = [], a0
    for g0, g1 in sorted(gaps):
        if g0 > cur:
            out.append((cur, min(g0, a1)))
        cur = max(cur, g1)
    if cur < a1:
        out.append((cur, a1))
    return out


def mezzanine(L):
    mz = L["building"]["mezzanine"]
    x0, x1, y0, y1, z = mz["x0"], mz["x1"], mz["y0"], mz["y1"], mz["z"]
    a = Asset("bldg_mezzanine")
    p = a.part()
    holes = [tuple(h) for h in mz["holes"]]
    cs_b = L["building"]["col_size"] / 2 + 0.03
    cols = [(c["x"], c["y"]) for c in L["building"]["columns"]
            if x0 - 0.3 <= c["x"] <= x1 + 0.3 and y0 - 0.3 <= c["y"] <= y1 + 0.3]
    col_holes = [(cx - cs_b, cy - cs_b, cx + cs_b, cy + cs_b) for cx, cy in cols]     # 건물 기둥이 바닥판을 뚫고 올라간다
    for r in tiles(x0, y0, x1, y1, holes + col_holes):
        _slab(p, r, z - 0.20, z, "concrete")
    tab = tuple(mz["tab"])
    _slab(p, tab, z - 0.20, z, "concrete")
    cs = mz["col_size"]
    for c in mz["columns"]:
        p.add(B(cs, cs, z - 0.6, "paint_grey", at=(c["x"], c["y"], (z - 0.6) / 2)))
        p.add(B(cs + 0.02, cs + 0.02, 1.0, "safety_yellow", at=(c["x"], c["y"], 0.5)), hull=False)
    xs = sorted({c["x"] for c in mz["columns"]})
    ys = sorted({c["y"] for c in mz["columns"]})
    for y in ys:                                           # 큰 보. 리프터 구멍에서 끊는다
        for u0, u1 in _rail_runs(x0, x1, [(h[0], h[2]) for h in holes if h[1] - 0.2 < y < h[3] + 0.2]):
            p.add(M.ibeam(u1 - u0, h=0.40, w=0.25, t=0.02, mat="paint_grey", axis="x").move((u0 + u1) / 2, y, z - 0.40),
                  hull=False)
            p.hull_box(u1 - u0, 0.25, 0.40, at=((u0 + u1) / 2, y, z - 0.40))
    for x in xs:                                           # 작은 보
        xx = min(max(x, x0 + 0.1), x1 - 0.1)
        if any(h[0] - 0.1 < xx < h[2] + 0.1 for h in holes):
            continue
        p.add(B(0.16, y1 - y0 - 0.7, 0.30, "paint_grey", at=(xx, (y0 + y1) / 2, z - 0.35)), hull=False)
    stairs = mz["stairs"]
    west = [s for s in stairs if s["x"] < x0]
    gaps_w = [(s["y"] - s["width"] / 2, s["y"] + s["width"] / 2) for s in west]
    gaps_n = [(h[0], h[2]) for h in holes if h[3] > y1 - 0.4]
    g = cs_b + 0.04
    gaps_n += [(cx - g, cx + g) for cx, cy in cols if abs(cy - y1) < 0.3]
    gaps_w += [(cy - g, cy + g) for cx, cy in cols if abs(cx - x0) < 0.3]
    gaps_e = [(tab[1], tab[3])] + [(cy - g, cy + g) for cx, cy in cols if abs(cx - x1) < 0.3]
    for u0, u1 in _rail_runs(y0, y1, gaps_w):
        _handrail(p, x0 + 0.03, u0, x0 + 0.03, u1, z)
    for u0, u1 in _rail_runs(y0, y1, gaps_e):
        _handrail(p, x1 - 0.03, u0, x1 - 0.03, u1, z)
    for u0, u1 in _rail_runs(x0, x1, gaps_n):
        _handrail(p, u0, y1 - 0.03, u1, y1 - 0.03, z)
    _handrail(p, tab[0], tab[3] - 0.03, tab[2], tab[3] - 0.03, z)
    _handrail(p, tab[2] - 0.03, tab[1], tab[2] - 0.03, tab[3], z)
    east = [s for s in stairs if s["x"] > x1][0]
    _handrail(p, tab[0], tab[1] + 0.03, east["x"] - east["width"] / 2, tab[1] + 0.03, z)
    for h in holes:                                        # 리프터 구멍 둘레
        _handrail(p, h[0] - 0.05, h[1] - 0.05, h[2] + 0.05, h[1] - 0.05, z)
        _handrail(p, h[0] - 0.05, h[1] - 0.05, h[0] - 0.05, min(h[3], y1), z)
        _handrail(p, h[2] + 0.05, h[1] - 0.05, h[2] + 0.05, min(h[3], y1), z)
    for o in L["building"]["openings"]:                    # 도크 앞 팔레트 자리 표시
        if o["kind"] == "dock":
            _outline(p, (o["pos"] - 1.6, 0.6, o["pos"] + 1.6, 4.0), "line_yellow", w=0.10, z=z + 0.004)
    return a


# ---------------------------------------------------------------- 조명과 스프링클러
def services(L):
    bd = L["building"]
    a = Asset("bldg_services")
    p = a.part()
    lt = bd["lights"]
    for i in range(lt["nx"]):
        for j in range(lt["ny"]):
            x, y, z = lt["x0"] + i * lt["dx"], lt["y0"] + j * lt["dy"], lt["z"]
            p.add(B(1.4, 0.35, 0.10, "paint_white", at=(x, y, z + 0.05)))
            p.add(B(1.3, 0.28, 0.01, "lamp_white", at=(x, y, z - 0.005)), hull=False)
            for dx in (-0.5, 0.5):
                p.add(B(0.012, 0.012, bd["z_truss"] + 0.1 - z - 0.10, "steel",
                        at=(x + dx, y, (bd["z_truss"] + 0.1 + z + 0.10) / 2)), hull=False)
    sp = bd["sprinklers"]
    x_end = sp["x0"] + (sp["nx"] - 1) * sp["dx"]
    for j in range(sp["ny"]):
        y, z = sp["y0"] + j * sp["dy"], sp["z"]
        p.add(M.cyl(0.03, x_end - sp["x0"] + 1.0, "safety_red", seg=8, axis="x", at=((sp["x0"] + x_end) / 2, y, z)),
              hull=False)
        p.hull_box(x_end - sp["x0"] + 1.0, 0.06, 0.06, at=((sp["x0"] + x_end) / 2, y, z))
        for i in range(sp["nx"]):
            x = sp["x0"] + i * sp["dx"]
            p.add(M.cyl(0.012, 0.10, "chrome", seg=6, at=(x, y, z - 0.08)), hull=False)
            p.add(M.cyl(0.035, 0.008, "chrome", seg=8, at=(x, y, z - 0.134)), hull=False)
    y_end = sp["y0"] + (sp["ny"] - 1) * sp["dy"]
    xm = sp["x0"] + 0.5
    p.add(M.cyl(0.05, y_end - sp["y0"], "safety_red", seg=8, axis="y", at=(xm, (sp["y0"] + y_end) / 2, z + 0.10)), hull=False)
    p.hull_box(0.10, y_end - sp["y0"], 0.10, at=(xm, (sp["y0"] + y_end) / 2, z + 0.10))
    a.meta["sprinklers"] = dict(sp)
    return a


# ---------------------------------------------------------------- 펜스
def fences(L):
    a = Asset("fences")
    p = a.part()
    for x0, y0, x1, y1 in L["fences"]:
        ln = math.hypot(x1 - x0, y1 - y0)
        along_x = abs(x1 - x0) > abs(y1 - y0)
        cx, cy = (x0 + x1) / 2, (y0 + y1) / 2

        def put(u, w, hgt, z, mat, thick=0.04):
            """구간 중심에서 u 만큼 떨어진 곳에 길이 w 인 부재."""
            size = (w, thick) if along_x else (thick, w)
            at = (cx + u, cy, z) if along_x else (cx, cy + u, z)
            p.add(B(size[0], size[1], hgt, mat, at=at), hull=False)

        n = max(1, int(math.ceil(ln / 2.0)))
        for k in range(n + 1):
            put(-ln / 2 + k * ln / n, 0.05, FENCE_H, FENCE_H / 2, "safety_yellow", 0.05)
        for z in (0.16, 1.10, FENCE_H - 0.03):
            put(0.0, ln, 0.03, z, "paint_dark", 0.03)
        m = int(ln / 0.15)
        for k in range(1, m):
            put(-ln / 2 + k * ln / m, 0.006, FENCE_H - 0.22, (FENCE_H + 0.16) / 2 - 0.02, "paint_dark", 0.006)
        for z in np.arange(0.46, FENCE_H - 0.1, 0.30):
            put(0.0, ln, 0.006, float(z), "paint_dark", 0.006)
        size = (ln, 0.05, FENCE_H) if along_x else (0.05, ln, FENCE_H)
        p.hull_box(size[0], size[1], size[2], at=(cx, cy, FENCE_H / 2))
    return a


# ---------------------------------------------------------------- 천장 레일
def _simplify(pts, tol=0.02):
    """꺾이지 않는 점은 뺀다 (Douglas-Peucker)."""
    pts = [np.asarray(q, float) for q in pts]
    if len(pts) < 3:
        return pts
    a, b = pts[0], pts[-1]
    d = b - a
    n = np.linalg.norm(d)
    dist = [np.linalg.norm(q - a) if n < 1e-9 else abs(d[0] * (q[1] - a[1]) - d[1] * (q[0] - a[0])) / n for q in pts]
    i = int(np.argmax(dist))
    if dist[i] <= tol:
        return [a, b]
    return _simplify(pts[:i + 1], tol)[:-1] + _simplify(pts[i:], tol)


def rail_paths(L):
    """천장 레일 경로. (레일 높이, [(x, y), ...]) 목록."""
    out = []
    for tid, tr in L["tracks"].items():
        zs = {round(k[3], 3) for k in tr["keys"]}
        if min(zs) < 3.0:
            continue
        pts = []
        for k in tr["keys"]:
            q = (round(k[1], 4), round(k[2], 4))
            if not pts or math.hypot(q[0] - pts[-1][0], q[1] - pts[-1][1]) > 1e-3:
                pts.append(q)
        out.append((tid, max(zs), [tuple(q) for q in _simplify(pts)]))
    return out


def _near(q, segs, d):
    for a, b in segs:
        ab = np.subtract(b, a)
        t = float(np.clip(np.dot(np.subtract(q, a), ab) / max(float(ab @ ab), 1e-9), 0.0, 1.0))
        if np.linalg.norm(np.subtract(q, a) - t * ab) < d:
            return True
    return False


def rails(L):
    bd = L["building"]
    zt, z_purlin = bd["z_truss"], bd["z_roof"] - 0.15
    sp = bd["sprinklers"]
    pipe_y = [sp["y0"] + j * sp["dy"] for j in range(sp["ny"])]
    lt = bd["lights"]
    paths = rail_paths(L)
    done = []                                              # 이미 깐 구간 (겹치는 왕복 구간을 걸러 낸다)
    a = Asset("rails")
    p = a.part()
    top = max(z for _, z, _ in paths)
    upper = [(q0, q1) for _, z, pts in paths if z == top for q0, q1 in zip(pts, pts[1:])]
    for tid, z, pts in paths:
        for q0, q1 in zip(pts, pts[1:]):
            ln = math.hypot(q1[0] - q0[0], q1[1] - q0[1])
            mid = ((q0[0] + q1[0]) / 2, (q0[1] + q1[1]) / 2)
            key = (round(z, 2), round(mid[0], 1), round(mid[1], 1), round(ln, 1))
            if ln < 1e-3 or key in done:
                continue
            done.append(key)
            yaw = math.degrees(math.atan2(q1[1] - q0[1], q1[0] - q0[0]))
            beam = M.ibeam(ln + 0.02, h=RAIL_H, w=0.14, t=0.014, mat="safety_yellow", axis="x")
            p.add(beam.turn(yaw=yaw).move(mid[0], mid[1], z + RAIL_H / 2), hull=False)
            hb = M.box(ln, 0.14, RAIL_H - RAIL_HULL).turn(yaw=yaw).move(mid[0], mid[1], z + (RAIL_H + RAIL_HULL) / 2)
            p.hull(hb.v)
            n = max(1, int(ln // 6.0))                     # 트러스에 매다는 봉
            for k in range(n):
                f = (k + 0.5) / n
                x, y = q0[0] + (q1[0] - q0[0]) * f, q0[1] + (q1[1] - q0[1]) * f
                if z < top and _near((x, y), upper, 1.6):
                    continue                               # 위로 도어 캐리어가 지나는 자리
                if any(abs(y - py) < 0.12 for py in pipe_y):
                    y += 0.25 if abs(q1[1] - q0[1]) > abs(q1[0] - q0[0]) else 0.0
                if any(abs(y - py) < 0.12 for py in pipe_y):
                    continue
                lx = (x - lt["x0"]) / lt["dx"]
                ly = (y - lt["y0"]) / lt["dy"]
                if abs(lx - round(lx)) * lt["dx"] < 0.9 and abs(ly - round(ly)) * lt["dy"] < 0.4:
                    continue                               # 조명 바로 밑
                under = any(abs(x - c) < 0.2 for c in bd["col_x"]) or any(abs(y - c) < 0.2 for c in bd["col_y"])
                z1 = zt if under else z_purlin              # 트러스 밑이면 하현재에, 아니면 중도리에 건다
                p.add(M.cyl(0.016, z1 - z - RAIL_H, "steel", seg=6, at=(x, y, (z1 + z + RAIL_H) / 2)), hull=False)
                p.hull_box(0.03, 0.03, z1 - z - RAIL_H, at=(x, y, (z1 + z + RAIL_H) / 2))
    return a


def assets():
    L = _layout()
    return [floor(L), shell(L), roof(L), mezzanine(L), services(L), fences(L), rails(L)]
