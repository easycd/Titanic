"""활엽수를 블렌더에서 빚어 SourceArt/Env/tree_kit.blend 와 tree_kit.npz 로 내보낸다. 블렌더 안에서 실행한다 (plant_kit.py 와 같다).

줄기와 가지는 뼈대 선에 스킨 모디파이어를 입힌 것이고, 수관은 잎 덩어리들을 복셀로 합친 뒤 스컬프트 모드의 메시 필터로 부풀리고 흐트러뜨린 것이다.
잎은 GN_Leaf_Scatter 가 수관 겉에 심는다. 잎의 법선은 수관에서 옮겨 와 멀리서 한 덩어리로 밝아진다.
broad_a~c 는 가까운 나무, broad_a_far~c_far 는 260 m 밖의 나무다. 키는 8 m 안팎, 원점은 땅에 닿는 자리다.
"""
import math
import os
import random

import bmesh
import bpy
import numpy as np
from mathutils import Euler, Vector, noise

OUT = globals().get("KIT_OUT") or r"C:\Project\Titanic_env_models\unreal\SourceArt\Env"
BARK = (0.069, 0.047, 0.030)
COL = bpy.data.collections.get("TreeKit") or bpy.data.collections.new("TreeKit")
if COL.name not in bpy.context.scene.collection.children:
    bpy.context.scene.collection.children.link(COL)
for o in list(COL.objects):
    bpy.data.objects.remove(o, do_unlink=True)


def obj(name, me):
    o = bpy.data.objects.new(name, me)
    COL.objects.link(o)
    return o


def active(o):
    for x in bpy.context.view_layer.objects:
        x.select_set(False)
    o.select_set(True)
    bpy.context.view_layer.objects.active = o


def bake(o):
    """모디파이어를 모두 적용한 새 메시."""
    dg = bpy.context.evaluated_depsgraph_get()
    return bpy.data.meshes.new_from_object(o.evaluated_get(dg), preserve_all_data_layers=True, depsgraph=dg)


def skeleton(rng, limbs):
    """줄기와 가지의 뼈대 (점, 선, 굵기) 와 가지 끝."""
    v, e, r, tips = [Vector((0, 0, -0.2)), Vector((0, 0, 0.35))], [(0, 1)], [0.24, 0.17], []
    p, last = Vector((0, 0, 0.35)), 1
    lean = Vector((rng.uniform(-0.12, 0.12), rng.uniform(-0.12, 0.12), 0))
    for k in range(5):
        p = p + Vector((lean.x + rng.uniform(-0.08, 0.08), lean.y + rng.uniform(-0.08, 0.08), rng.uniform(0.72, 0.9)))
        v.append(p.copy()); r.append(0.155 - 0.022 * k); e.append((last, len(v) - 1)); last = len(v) - 1
        if k < 1:
            continue
        for j in range(limbs if k < 4 else limbs + 1):
            a = 2.4 * (k * limbs + j) + rng.uniform(-0.4, 0.4)
            reach = (2.35 - 0.32 * k) * rng.uniform(0.8, 1.15)
            q, prev, w = p.copy(), last, 0.075 - 0.008 * k
            for s in range(2):                              # 가지는 뻗다가 위로 휜다
                q = q + Vector((math.cos(a) * reach / 2, math.sin(a) * reach / 2, (0.42, 0.8)[s] + 0.12 * k))
                v.append(q.copy()); r.append(w * (0.8, 0.45)[s]); e.append((prev, len(v) - 1)); prev = len(v) - 1
                a += rng.uniform(-0.35, 0.35)
            tips.append(q.copy())
    return v, e, r, tips


def trunk(v, e, r, name, ratio):
    me = bpy.data.meshes.new(name)
    me.from_pydata([p[:] for p in v], e, [])
    o = obj(name, me)
    o.modifiers.new("skin", "SKIN").use_smooth_shade = True
    for i, d in enumerate(me.skin_vertices[0].data):
        d.radius = (r[i], r[i])
        d.use_root = i == 0
    m = o.modifiers.new("dec", "DECIMATE")
    m.ratio = ratio
    return o


def crown(rng, tips, name, voxel):
    """가지 끝마다 잎 덩어리를 붙여 합치고, 스컬프트 필터로 다듬는다."""
    bm = bmesh.new()
    for t in list(tips) + [Vector((0, 0, 4.7)), Vector((0.9, 0.5, 5.2)), Vector((-0.8, -0.6, 5.3)), Vector((0.1, 0, 6.2))]:
        rad = rng.uniform(0.9, 1.3) * (1.0 if t.z < 5.4 else 0.92)
        new = bmesh.ops.create_icosphere(bm, subdivisions=2, radius=1.0)["verts"]
        s, rot = Vector((rad, rad, rad * rng.uniform(0.62, 0.8))), Euler((rng.uniform(-0.3, 0.3), rng.uniform(-0.3, 0.3), rng.uniform(0, 6)))
        for x in new:
            x.co = (rot.to_matrix() @ Vector((x.co.x * s.x, x.co.y * s.y, x.co.z * s.z))) + t + Vector((0, 0, 0.15))
    me = bpy.data.meshes.new(name)
    bm.to_mesh(me)
    bm.free()
    o = obj(name, me)
    active(o)
    me.remesh_voxel_size = voxel
    bpy.ops.object.voxel_remesh()
    bpy.ops.object.mode_set(mode="SCULPT")
    ctx = next((dict(window=w, area=a, region=g) for w in bpy.context.window_manager.windows for a in w.screen.areas if a.type == "VIEW_3D"
                for g in a.regions if g.type == "WINDOW"), {})
    with bpy.context.temp_override(**ctx):
        for kind, k, n in (("SMOOTH", 0.8, 2), ("INFLATE", 0.10, 1), ("RANDOM", 0.10, 1), ("SMOOTH", 0.3, 1)):
            try:
                bpy.ops.sculpt.mesh_filter(type=kind, strength=k, iteration_count=n)
            except (RuntimeError, TypeError) as ex:
                print("sculpt filter", kind, str(ex)[:120])
    bpy.ops.object.mode_set(mode="OBJECT")
    for x in me.vertices:                                   # 큰 굴곡: 잎이 성긴 골과 뭉친 등성이
        d = noise.noise(x.co * 1.1 + Vector((rng.random() * 0, 7.3, 0))) * 0.34 + noise.noise(x.co * 2.6) * 0.16
        x.co += x.normal * d
    return o


def leaf_mesh(name, n):
    """잎 다발 하나. 가운데서 접힌 잎 n 장이 부챗살로 벌어진다. 길이 1."""
    bm = bmesh.new()
    for i in range(n):
        a = (i - (n - 1) / 2) * 0.95
        m = Euler((0.5 * (-1) ** i, 0.25, a)).to_matrix()
        p = [m @ Vector(c) for c in ((0, 0, 0), (0.45, -0.26, 0.10), (1.0, 0, -0.10), (0.45, 0.26, 0.10))]
        for flip in (0, 1):                                 # 양면
            q = [bm.verts.new(c) for c in (p if not flip else p[::-1])]
            bm.faces.new((q[0], q[1], q[2]))
            bm.faces.new((q[0], q[2], q[3]))
    me = bpy.data.meshes.new(name)
    bm.to_mesh(me)
    bm.free()
    o = obj(name, me)
    o.hide_render = True
    return o


def gn_scatter():
    """GN_Leaf_Scatter: 수관 겉에 점을 고르게 뿌리고 잎 다발을 비스듬히 세운다."""
    g = bpy.data.node_groups.get("GN_Leaf_Scatter")
    if g:
        bpy.data.node_groups.remove(g)
    g = bpy.data.node_groups.new("GN_Leaf_Scatter", "GeometryNodeTree")
    io = g.interface
    io.new_socket("Geometry", in_out="INPUT", socket_type="NodeSocketGeometry")
    io.new_socket("Leaf", in_out="INPUT", socket_type="NodeSocketObject")
    for nm, val in (("Distance", 0.25), ("Density", 40.0), ("Scale Min", 0.3), ("Scale Max", 0.55)):
        io.new_socket(nm, in_out="INPUT", socket_type="NodeSocketFloat").default_value = val
    io.new_socket("Seed", in_out="INPUT", socket_type="NodeSocketInt")
    io.new_socket("Geometry", in_out="OUTPUT", socket_type="NodeSocketGeometry")
    N, L = g.nodes, g.links
    a, z = N.new("NodeGroupInput"), N.new("NodeGroupOutput")
    d = N.new("GeometryNodeDistributePointsOnFaces")
    d.distribute_method = "POISSON"
    inst, info, real = N.new("GeometryNodeInstanceOnPoints"), N.new("GeometryNodeObjectInfo"), N.new("GeometryNodeRealizeInstances")
    rot, rnd, sc = N.new("FunctionNodeRotateRotation"), N.new("FunctionNodeRandomValue"), N.new("FunctionNodeRandomValue")
    rnd.data_type = "FLOAT_VECTOR"
    eul = N.new("FunctionNodeEulerToRotation")
    rot.rotation_space = "LOCAL"
    s = lambda n, name, kind=None: next(k for k in n.inputs if k.name == name and k.enabled)
    L.new(a.outputs["Geometry"], s(d, "Mesh"))
    L.new(a.outputs["Distance"], s(d, "Distance Min"))
    L.new(a.outputs["Density"], s(d, "Density Max"))
    L.new(a.outputs["Seed"], s(d, "Seed"))
    L.new(a.outputs["Leaf"], info.inputs["Object"])
    vec = [k for k in rnd.inputs if k.enabled]
    vec[0].default_value, vec[1].default_value = (-0.9, -1.35, 0.0), (0.9, -0.15, 6.283)   # 겉에서 0~80도 눕는다
    L.new(next(k for k in rnd.outputs if k.enabled), eul.inputs[0])
    L.new(d.outputs["Rotation"], rot.inputs[0])
    L.new(eul.outputs[0], rot.inputs[1])
    fl = [k for k in sc.inputs if k.enabled]
    L.new(a.outputs["Scale Min"], fl[0])
    L.new(a.outputs["Scale Max"], fl[1])
    L.new(d.outputs["Points"], inst.inputs["Points"])
    L.new(info.outputs["Geometry"], inst.inputs["Instance"])
    L.new(rot.outputs[0], inst.inputs["Rotation"])
    L.new(next(k for k in sc.outputs if k.enabled), inst.inputs["Scale"])
    L.new(inst.outputs["Instances"], real.inputs[0])
    L.new(real.outputs[0], z.inputs[0])
    return g


def tris(me):
    """메시를 (정점, 법선, 삼각형) 으로. 모서리마다 나눈 법선을 쓴다."""
    me.calc_loop_triangles()
    v = np.array([me.vertices[l.vertex_index].co[:] for l in me.loops])
    n = np.array([c.vector[:] for c in me.corner_normals])
    return v, n, np.array([t.loops[:] for t in me.loop_triangles])


def tree(name, seed, limbs, voxel, core, leaf, dist, size, bark):
    rng = random.Random(seed)
    v, e, r, tips = skeleton(rng, limbs)
    t = trunk(v, e, r, name + "_trunk", bark)
    c = crown(rng, tips, name + "_crown", voxel)
    lo, hi = min(x.co.z for x in c.data.vertices), max(x.co.z for x in c.data.vertices)
    s = obj(name + "_leaves", c.data)                       # 잎: 수관을 바탕으로 심는다
    m = s.modifiers.new("leaves", "NODES")
    m.node_group = GN
    ids = {i.name: i.identifier for i in GN.interface.items_tree if i.in_out == "INPUT"}
    for k, val in (("Leaf", leaf), ("Distance", dist), ("Density", 60.0), ("Scale Min", size[0]), ("Scale Max", size[1]), ("Seed", seed)):
        try:
            m[ids[k]] = val
        except TypeError:
            getattr(m.properties.inputs, ids[k]).value = val
    s.update_tag()
    bpy.context.view_layer.update()
    lv, _, lt = tris(bake(s))
    kd = c.data
    ln = np.zeros_like(lv)                                  # 다발마다 가장 가까운 수관의 법선을 옮긴다
    for i, p in enumerate(lv):
        ok, _, nn, _ = c.closest_point_on_mesh(Vector(p))
        ln[i] = nn if ok else (0, 0, 1)
    ctr = np.array([0, 0, (lo + hi) / 2])
    ln = ln * 0.6 + (lv - ctr) / np.linalg.norm(lv - ctr, axis=1, keepdims=True) * 0.6
    dec = c.modifiers.new("dec", "DECIMATE")
    dec.ratio = min(1.0, core / max(1, len(kd.polygons) * 2))
    shr = c.modifiers.new("shrink", "DISPLACE")             # 속 덩어리는 잎보다 안쪽에
    shr.strength, shr.mid_level = -0.34, 0.0
    cv, cn, ct = tris(bake(c))
    tv, tn, tt = tris(bake(t))
    hgt = lambda q: np.clip((q[:, 2] - lo) / (hi - lo), 0, 1)
    jit = np.repeat(np.random.default_rng(seed).uniform(-0.09, 0.12, len(lv) // (len(leaf.data.loops)) + 1), len(leaf.data.loops))[:len(lv)]
    lc = -(0.50 + 0.42 * hgt(lv) + jit)
    cc = -(0.20 + 0.24 * hgt(cv) + 0.06 * cn[:, 2])
    parts = [(tv, tn, tt, np.tile(BARK, (len(tv), 1)), "t_matte"), (cv, cn, ct, np.repeat(cc[:, None], 3, 1), "t_leaf"),
             (lv, ln, lt, np.repeat(lc[:, None], 3, 1), "t_leaf")]
    V, N, C, I, M, base = [], [], [], [], [], 0
    for pv, pn, pt, pc, mat in parts:
        pn = pn / np.maximum(np.linalg.norm(pn, axis=1, keepdims=True), 1e-9)
        q, inv = np.unique(np.c_[pv, pn, pc].round(4), axis=0, return_inverse=True)
        V.append(q[:, :3]); N.append(q[:, 3:6]); C.append(q[:, 6:]); I.append(inv.reshape(-1)[pt] + base); M += [mat] * len(pt); base += len(q)
    V, N, C, I = np.concatenate(V), np.concatenate(N), np.concatenate(C), np.concatenate(I)
    me = bpy.data.meshes.new(name)                          # 합친 결과. 눈으로 확인하고 비교하는 용도
    me.from_pydata(V.tolist(), [], I.tolist())
    ca = me.color_attributes.new("paint", "FLOAT_COLOR", "POINT")
    tint = np.where(C < 0, -C * np.array([0.10, 0.17, 0.045]), C)
    ca.data.foreach_set("color", np.c_[tint, np.ones(len(C))].astype(np.float32).ravel())
    me.normals_split_custom_set_from_vertices(N.tolist())
    me.materials.append(SHOW)
    obj(name, me)
    for o in (t, c, s):
        o.hide_set(True)
        o.hide_render = True
    report.append((name, len(tt), len(ct), len(lt), round(hi, 1), np.abs(V[:, :2]).max().round(1)))
    for k, x in (("v", V), ("n", N), ("col", C), ("tri", I.astype(np.int32)), ("mat", np.array(M))):
        out[f"{name}.{k}"] = x


SHOW = bpy.data.materials.get("TreeShow") or bpy.data.materials.new("TreeShow")
SHOW.use_nodes = True
nt = SHOW.node_tree
bsdf = next(n for n in nt.nodes if n.type == "BSDF_PRINCIPLED")
att = nt.nodes.new("ShaderNodeAttribute")
att.attribute_name = "paint"
nt.links.new(att.outputs["Color"], bsdf.inputs["Base Color"])
bsdf.inputs["Roughness"].default_value = 0.85

GN = gn_scatter()
near, far = leaf_mesh("leaf_near", 2), leaf_mesh("leaf_far", 1)
out, report = {}, []
for i, (nm, limbs) in enumerate((("broad_a", 2), ("broad_b", 3), ("broad_c", 2))):
    tree(nm, 11 + i, limbs, 0.16, 240, near, 0.54, (0.46, 0.76), 0.18)
    tree(nm + "_far", 11 + i, limbs, 0.24, 140, far, 0.55, (0.70, 1.05), 0.06)
near.hide_set(True), far.hide_set(True)
os.makedirs(OUT, exist_ok=True)
np.savez_compressed(os.path.join(OUT, "tree_kit.npz"), **out)
print(report)
