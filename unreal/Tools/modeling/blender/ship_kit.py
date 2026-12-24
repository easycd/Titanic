"""자동차 운반선 두 척의 겉모양을 SourceArt/Env/ship_kit.npz 로 내보낸다.

    blender -b SourceArt/Env/ship_kit.blend -P Tools/modeling/blender/ship_kit.py

ship_kit.blend 의 COL_S1(GLOVIS), COL_S2(EUKOR)를 읽는다. 배 좌표는 x 가 뱃머리, y 가 좌현, z 가 위이고 원점은 배 가운데의 수면이다.
차가 다니는 배 안은 siteship.py 가 만든다. 여기서는 물에 잠겨 안 보이는 면과 선미 문 안쪽 면을 버리고, 선체를 도색 경계에서 자르고,
재질 이름을 materials.py 의 이름과 정점 색으로 바꾼다. siteship.py 가 이 파일을 읽는다.
"""
import os

import bmesh
import bpy
import numpy as np

ROOT = os.path.abspath(os.path.join(os.path.dirname(bpy.data.filepath), "..", ".."))
UNDER = -1.6                                            # 이보다 아래에만 있는 면은 버린다 (수면 0)
BANDS = (1.5, 16.5)                                     # 수선 띠와 아랫단, 아랫단과 윗단의 경계 높이
PAINT = {"MAT_S1_Hull": ("a03028", "0c46a8", "e6e8e6"), "MAT_S2_Hull": ("6e211d", "123463", "d8cda4")}
DROP = {"MAT_InsideWhite"}                              # 선미 문을 낸 자리의 안쪽 면. 버리면 문이 뚫린다
MATS = {"MAT_Glass": "car_glass", "MAT_GlassLit": "car_glass", "MAT_LampWarm": "lamp_white", "MAT_FloodLamp": "lamp_white",
        "MAT_Bronze": "t_metal", "MAT_DarkSteel": "t_metal", "MAT_Wire": "t_metal", "MAT_RampPlate": "t_metal"}


def linear(h):
    c = [int(h[i:i + 2], 16) / 255 for i in (0, 2, 4)]
    return [v / 12.92 if v <= 0.04045 else ((v + 0.055) / 1.055) ** 2.4 for v in c]


def base_color(m):
    b = next(n for n in m.node_tree.nodes if n.type == "BSDF_PRINCIPLED")
    return list(b.inputs["Base Color"].default_value)[:3]


def corners(ob):
    """면을 삼각형으로 나눈 모서리마다의 자리, 법선, 재질 번호. 좌표는 배 기준이다."""
    me = ob.data.copy()
    names = [m.name for m in me.materials]
    if ob.name.endswith("_Hull"):
        bm = bmesh.new()
        bm.from_mesh(me)
        for z in BANDS:
            bmesh.ops.bisect_plane(bm, geom=bm.verts[:] + bm.edges[:] + bm.faces[:], dist=1e-4, plane_co=(0, 0, z), plane_no=(0, 0, 1))
        bm.to_mesh(me)
        bm.free()
        me.set_sharp_from_angle(angle=np.radians(35))
    me.calc_loop_triangles()
    lt = me.loop_triangles
    vi, li, mi = np.empty(len(lt) * 3, int), np.empty(len(lt) * 3, int), np.empty(len(lt), int)
    lt.foreach_get("vertices", vi)
    lt.foreach_get("loops", li)
    lt.foreach_get("material_index", mi)
    co, no = np.empty(len(me.vertices) * 3), np.empty(len(me.loops) * 3)
    me.vertices.foreach_get("co", co)
    me.corner_normals.foreach_get("vector", no)
    p, n = co.reshape(-1, 3)[vi].reshape(-1, 3, 3), no.reshape(-1, 3)[li].reshape(-1, 3, 3)
    bpy.data.meshes.remove(me)
    return p, n, mi, names


def ship(key):
    out = dict(p=[], n=[], uv=[], c=[], m=[], skin=[])
    table = []
    for ob in bpy.data.collections["COL_" + key].objects:
        if ob.type != "MESH":
            continue
        p, n, mi, names = corners(ob)
        area = np.linalg.norm(np.cross(p[:, 1] - p[:, 0], p[:, 2] - p[:, 0]), axis=1)
        keep = (area > 1e-7) & (p[:, :, 2].max(axis=1) > UNDER)
        keep &= ~np.isin(mi, [i for i, x in enumerate(names) if x in DROP])
        p, n, mi = p[keep], n[keep], mi[keep]
        col, mat = np.zeros((len(p), 3)), np.zeros(len(p), int)
        for i, name in enumerate(names):
            at = mi == i
            to = "ship_hull" if name in PAINT else MATS.get(name, "t_matte")
            if to not in table:
                table.append(to)
            mat[at] = table.index(to)
            if name in PAINT:
                tone = np.array([linear(h) for h in PAINT[name]])
                col[at] = tone[np.digitize(p[at][:, :, 2].mean(axis=1), BANDS)]
            else:
                col[at] = base_color(bpy.data.materials[name])
        # UV 는 배 기준 m 다: 옆면은 (x, z), 선미 판은 (y, z), 갑판은 (x, y)
        f = np.cross(p[:, 1] - p[:, 0], p[:, 2] - p[:, 0])
        f = np.abs(f / np.linalg.norm(f, axis=1, keepdims=True))
        uv = p[:, :, [0, 2]].copy()
        back = (f[:, 0] > 0.8) & (p[:, :, 0].mean(axis=1) < -80)
        uv[back] = p[back][:, :, [1, 2]]
        flat = f[:, 2] > 0.8
        uv[flat] = p[flat][:, :, [0, 1]]
        for k, v in zip(("p", "n", "uv", "c", "m", "skin"), (p, n, uv, np.repeat(col[:, None], 3, axis=1), mat, np.full(len(p), ob.name.endswith("_Hull")))):
            out[k].append(v)
        print(f"  {ob.name:24s} {len(p):6d}")
    o = {k: np.concatenate(v) for k, v in out.items()}
    row = np.concatenate([np.round(o[k].reshape(-1, w), 4) for k, w in (("p", 3), ("n", 3), ("uv", 2), ("c", 3))], axis=1).astype(np.float32)
    v, inv = np.unique(row, axis=0, return_inverse=True)
    print(key, "삼각형", len(o["m"]), "정점", len(v), table)
    return {f"{key}_v": v[:, :3], f"{key}_n": v[:, 3:6], f"{key}_uv": v[:, 6:8], f"{key}_c": v[:, 8:11],
            f"{key}_tri": inv.reshape(-1, 3).astype(np.int32), f"{key}_mat": o["m"].astype(np.uint8), f"{key}_skin": o["skin"], f"{key}_mats": np.array(table)}


np.savez_compressed(os.path.join(ROOT, "SourceArt", "Env", "ship_kit.npz"), **ship("S1"), **ship("S2"))
