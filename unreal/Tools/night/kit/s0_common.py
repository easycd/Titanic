"""블렌더 안에서 쓰는 도우미 (치수에 맞춰 부품을 놓고 재질을 붙이는 일만 한다). MCP 로 단계마다 실행하고 화면을 보며 다듬는다.
재질 이름은 "언리얼 쪽 재질|칠 색". 단위 m, 등이 보는 쪽이 +X.
"""
import math
import bpy
from mathutils import Matrix, Vector


def lin(h):
    c = [int(h[i:i + 2], 16) / 255 for i in (0, 2, 4)]
    return tuple(x / 12.92 if x <= 0.04045 else ((x + 0.055) / 1.055) ** 2.4 for x in c)


def mat(kind, hexc, metal=0.0, rough=0.5, emit=0.0):
    name = f"{kind}|{hexc}"
    m = bpy.data.materials.get(name) or bpy.data.materials.new(name)
    m.use_nodes = True
    b = next(n for n in m.node_tree.nodes if n.type == "BSDF_PRINCIPLED")
    b.inputs["Base Color"].default_value = (*lin(hexc), 1)
    b.inputs["Metallic"].default_value = metal
    b.inputs["Roughness"].default_value = rough
    b.inputs["Emission Color"].default_value = (*lin(hexc), 1)
    b.inputs["Emission Strength"].default_value = emit
    return m


M = dict(galv=mat("t_metal", "b9bec1", .6, .45), white=mat("t_metal", "dfe2e2", .2, .42), dark=mat("t_metal", "2c3034", .4, .5),
         conc=mat("g_hard", "8b8a85", 0, .9), lens=mat("lens", "ffffff", 0, .2, 3.0), grate=mat("t_metal", "7d8286", .6, .6),
         red=mat("t_gloss", "b3261e", 0, .4), yellow=mat("t_metal", "e2b100", .1, .5))


def coll(name):
    c = bpy.data.collections.get(name)
    if not c:
        c = bpy.data.collections.new(name)
        bpy.context.scene.collection.children.link(c)
    return c


def put(o, group, m, bevel=0.0, seg=1, smooth=False, name=None):
    for c in list(o.users_collection):
        c.objects.unlink(o)
    coll(group).objects.link(o)
    if name:
        o.name = name
    if m:
        o.data.materials.clear()
        o.data.materials.append(M[m])
    for p in o.data.polygons:
        p.use_smooth = smooth
    if bevel:
        b = o.modifiers.new("Bevel", "BEVEL")
        b.width, b.segments, b.limit_method, b.harden_normals = bevel, seg, "ANGLE", True
        for p in o.data.polygons:
            p.use_smooth = True
    return o


def box(name, group, m, size, at, rot=(0, 0, 0), bevel=0.0):
    bpy.ops.mesh.primitive_cube_add(size=1, location=at, rotation=rot)
    o = bpy.context.object
    o.scale = size
    bpy.ops.object.transform_apply(location=False, rotation=False, scale=True)
    return put(o, group, m, bevel, name=name)


def tube(name, group, m, a, b, r0, r1=None, seg=8, caps=True, smooth=True):
    a, b = Vector(a), Vector(b)
    d = b - a
    bpy.ops.mesh.primitive_cone_add(vertices=seg, radius1=r0, radius2=r0 if r1 is None else r1, depth=d.length, end_fill_type="NGON" if caps else "NOTHING")
    o = bpy.context.object
    o.data.transform(Matrix.Translation((a + b) / 2) @ d.to_track_quat("Z", "Y").to_matrix().to_4x4())      # 점에 바로 담아 배열 방향이 월드 축이 되게 한다
    o.matrix_world = Matrix.Identity(4)
    put(o, group, m, smooth=smooth, name=name)
    for p in o.data.polygons:
        if len(p.vertices) > 4:
            p.use_smooth = False
    return o


def array(o, count, step):
    a = o.modifiers.new("Array", "ARRAY")
    a.count, a.use_relative_offset, a.use_constant_offset, a.constant_offset_displace = count, False, True, step
    return o


def wipe(group):
    for o in list(coll(group).objects):
        bpy.data.objects.remove(o, do_unlink=True)
