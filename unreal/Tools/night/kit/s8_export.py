"""내보내기: 모디파이어를 적용한 결과를 삼각형으로 풀어 GLB 로 쓰고, 충돌체와 원본 .blend 를 함께 남긴다."""
import json
import sys
from pathlib import Path
from types import SimpleNamespace
import numpy as np

ROOT = Path(bpy.app.driver_namespace["K"]).parents[2]
OUT = ROOT / "SourceArt" / "Night"
sys.path.insert(0, str(ROOT / "Tools" / "modeling"))
from gltf import write_glb


def flat(objs, world=True):
    """(점, 법선, 재질, 색) 을 삼각형 꼭짓점마다"""
    dg = bpy.context.evaluated_depsgraph_get()
    vs, ns, ms, cs = [], [], [], []
    for o in objs:
        ev = o.evaluated_get(dg)
        me = ev.to_mesh()
        me.calc_loop_triangles()
        T = np.empty(len(me.loop_triangles) * 3, np.int64)
        me.loop_triangles.foreach_get("loops", T)
        mi = np.empty(len(me.loop_triangles), np.int64)
        me.loop_triangles.foreach_get("material_index", mi)
        L = np.empty(len(me.loops), np.int64)
        me.loops.foreach_get("vertex_index", L)
        C = np.empty(len(me.vertices) * 3)
        me.vertices.foreach_get("co", C)
        N = np.empty(len(me.loops) * 3)
        me.corner_normals.foreach_get("vector", N)
        C, N = C.reshape(-1, 3)[L[T]], N.reshape(-1, 3)[T]
        if world:
            M4 = np.array(o.matrix_world)
            C = C @ M4[:3, :3].T + M4[:3, 3]
            N = N @ np.linalg.inv(M4[:3, :3])
            N /= np.maximum(np.linalg.norm(N, axis=1, keepdims=True), 1e-9)
        at = me.color_attributes.get("Col")
        if at:
            K4 = np.empty(len(me.vertices) * 4, np.float32)
            at.data.foreach_get("color", K4)
            col = K4.reshape(-1, 4)[L[T], :3]
            names = np.array(["g_hard"] * len(mi))
        else:
            slot = [m.name for m in me.materials]
            names = np.array([slot[i].split("|")[0] for i in mi], dtype="<U16")
            col = np.array([lin(slot[i].split("|")[1]) if "|" in slot[i] else (1, 1, 1) for i in mi]).repeat(3, 0)
            names[names == "lens"] = "g_hard"
        vs.append(C); ns.append(N); ms.append(names); cs.append(col)
        ev.to_mesh_clear()
    return np.concatenate(vs), np.concatenate(ns), np.concatenate(ms), np.concatenate(cs)


def save(name, objs, world=True, uv=None):
    v, n, m, c = flat(objs, world)
    if uv is None:                                                 # 면이 보는 축으로 펼친 1 m 단위 UV
        ax = np.argmax(np.abs(n), axis=1)
        uv = np.where((ax == 0)[:, None], v[:, [1, 2]], np.where((ax == 1)[:, None], v[:, [0, 2]], v[:, [0, 1]]))
    key = np.concatenate([np.round(v, 6), np.round(n, 3), np.round(uv, 5), np.round(c, 5), np.repeat(np.unique(m, return_inverse=True)[1], 3)[:, None]], 1)
    _, first, inv = np.unique(key, axis=0, return_index=True, return_inverse=True)
    tri = inv.reshape(-1, 3)
    good = (tri[:, 0] != tri[:, 1]) & (tri[:, 1] != tri[:, 2]) & (tri[:, 0] != tri[:, 2])
    mesh = SimpleNamespace(v=v[first], n=n[first], uv=uv[first], tri=tri[good], mat=[str(x) for x in m[good]], col=c[first])
    write_glb(str(OUT / f"{name}.glb"), mesh, name)
    print(f"{name}: 삼각형 {good.sum()}, 점 {len(first)}, 범위 {np.round(v.min(0), 2)} ~ {np.round(v.max(0), 2)}, {(OUT / f'{name}.glb').stat().st_size // 1024} KB")


def split(groups):
    objs = [o for g in groups for o in coll(g).objects]
    return [o for o in objs if o.data.materials[0].name.split("|")[0] != "lens"], [o for o in objs if o.data.materials[0].name.split("|")[0] == "lens"]


LC = bpy.context.view_layer.layer_collection.children
for c in LC:
    c.exclude = False
bpy.context.view_layer.update()
body, lens = split(["MAST_shaft", "MAST_head", "MAST_fx"])
save("surroundings__lamp_mast", body)
save("surroundings__lamp_mast_lens", lens)
save("surroundings__lamp_road", list(coll("ROAD").objects))
save("surroundings__lamp_road_lens", list(coll("ROAD_lens").objects))
save("surroundings__lamp_street_lens", list(coll("STREET_lens").objects))
save("surroundings__lamp_flood_lens", list(coll("FLOOD_lens").objects))
save("sky__moon", [GAME], world=False)
SN = [i for p in STARS.data.polygons for i in p.vertices]
STARS.data.calc_loop_triangles()
save("sky__stars", [STARS], uv=np.array([STAR_UV[i] for t in STARS.data.loop_triangles for i in t.vertices], float))
# 빛 번짐 판: 네 점이 거의 한 자리에 있고 셰이더가 펼친다. UV 는 0~1, 법선은 +X
q = .01
gv = np.array([(0, -q, -q), (0, q, -q), (0, q, q), (0, -q, q)])
write_glb(str(OUT / "surroundings__lamp_glow.glb"), SimpleNamespace(v=gv, n=np.tile([1.0, 0, 0], (4, 1)), uv=np.array([(0, 0), (1, 0), (1, 1), (0, 1)], float),
          tri=np.array([(0, 1, 2), (0, 2, 3)]), mat=["g_hard"] * 2, col=np.ones((4, 3))), "surroundings__lamp_glow")


def cone(r0, z0, r1, z1, k=8, x=0.0):
    return [[round(x + math.cos(math.tau * (i + .5) / k) * r, 3), round(math.sin(math.tau * (i + .5) / k) * r, 3), z] for r, z in ((r0, z0), (r1, z1)) for i in range(k)]


def block(x0, x1, y0, y1, z0, z1):
    return [[x, y, z] for x in (x0, x1) for y in (y0, y1) for z in (z0, z1)]


panel = [[round(c, 3) for c in (CX + math.sin(LEAN) * v + math.cos(LEAN) * out, y, CZ + math.cos(LEAN) * v - math.sin(LEAN) * out)] for y in (-4.65, 4.65) for v in (-3.6, 3.4) for out in (-.35, .45)]
decks = [block(-.42, .40, -4.65, 4.65, 34.5, 35.65), block(.33, 1.13, -4.65, 4.65, 37.98, 39.15)]
hulls = {"surroundings__lamp_mast": [cone(1.2, -.6, 1.12, .6), cone(.78, .6, .46, 40.6), panel, *decks],
         "surroundings__lamp_road": [cone(.3, -.4, .3, .15), cone(.14, .15, .08, 9.1), [[0, y, z] for y in (-.05, .05) for z in (8.9, 9.15)] + [[1.9, y, z] for y in (-.05, .05) for z in (9.9, 10.05)], block(1.9, 2.8, -.16, .16, 9.9, 10.06)]}
(OUT / "hulls.json").write_text(json.dumps(hulls, separators=(",", ":")), encoding="utf-8")
bpy.context.preferences.filepaths.save_version = 0
bpy.ops.wm.save_as_mainfile(filepath=str(OUT / "night.blend"), compress=True, copy=True)
