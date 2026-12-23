"""달: 매끈한 구에 NASA 가 잰 색 지도와 높이 지도를 입히고, 게임용 색과 법선 그림을 굽는다.
반지름 1. +X 가 지구를 보는 면, +Y 가 달의 동쪽, +Z 가 북쪽. 원본 지도는 Saved/MoonSource 에 받아 둔다 (docs/day-night.md).
"""
import numpy as np
from pathlib import Path

NIGHT = Path(bpy.app.driver_namespace["K"]).parents[2]
SRC, ART = NIGHT / "Saved" / "MoonSource", NIGHT / "SourceArt" / "Night"
RELIEF = 1.5                                                        # 굴곡을 실제의 1.5배로. 화면에서 달이 작아 실제 높이로는 경계의 크레이터가 묻힌다
CONTRAST = 1.45                                          # 바다와 고지대의 차이. 지도는 부드럽게 보정된 것이라 보름달 사진에 맞춰 키운다

wipe("SKY")
for o in [o for o in bpy.data.objects if o.name.startswith("moon")]:
    bpy.data.objects.remove(o)
bpy.ops.mesh.primitive_uv_sphere_add(segments=160, ring_count=80, radius=1, calc_uvs=True)
GAME = put(bpy.context.object, "SKY", None, smooth=True, name="moon_game")
me = GAME.data
uv = me.uv_layers.active.data                                       # 경도 0 이 그림 가운데(+X)에 오게 다시 펼친다
for p in me.polygons:
    mid = math.atan2(p.center.y, p.center.x)
    for i in p.loop_indices:
        c = me.vertices[me.loops[i].vertex_index].co
        a = mid if math.hypot(c.x, c.y) < 1e-6 else math.atan2(c.y, c.x)
        a += math.tau * round((mid - a) / math.tau)
        uv[i].uv = (a / math.tau + .5, math.asin(max(-1, min(1, c.z))) / math.pi + .5)


def image(name, raw):
    im = bpy.data.images.get(name) or bpy.data.images.load(str(SRC / name))
    im.colorspace_settings.name = "Non-Color" if raw else "sRGB"
    return im


m = bpy.data.materials.get("moon") or bpy.data.materials.new("moon")
m.use_nodes = True
nt = m.node_tree
nt.nodes.clear()
nt.links.clear()


def node(kind, **values):
    n = nt.nodes.new(kind)
    for k, v in values.items():
        setattr(n, k, v)
    return n


def math2(op, a, b=None):
    n = node("ShaderNodeMath", operation=op)
    for i, x in enumerate((a, b)):
        if x is None:
            continue
        if isinstance(x, (int, float)):
            n.inputs[i].default_value = x
        else:
            nt.links.new(x, n.inputs[i])
    return n.outputs[0]


def dot(a, b):
    n = node("ShaderNodeVectorMath", operation="DOT_PRODUCT")
    nt.links.new(a, n.inputs[0])
    if isinstance(b, tuple):
        n.inputs[1].default_value = b
    else:
        nt.links.new(b, n.inputs[1])
    return n.outputs["Value"], n


color, height = node("ShaderNodeTexImage", image=image("lroc_color_poles_4k.tif", False)), node("ShaderNodeTexImage", image=image("ldem_16_uint.tif", True))
gamma = node("ShaderNodeGamma")
gamma.inputs[1].default_value = CONTRAST
nt.links.new(color.outputs[0], gamma.inputs[0])
bump = node("ShaderNodeBump")
bump.inputs["Strength"].default_value = 1.0
bump.inputs["Distance"].default_value = 65535 * .5 / 1737400 * RELIEF     # 원본은 0.5 m 단위
nt.links.new(height.outputs[0], bump.inputs["Height"])
geo = node("ShaderNodeNewGeometry")
# 달 표면의 밝기(롬멜-젤리거): 해와 보는 쪽의 기울기 비. 보름달이 가장자리까지 고르게 밝은 까닭이다. 게임 재질도 같은 식을 쓴다
lit, SUN = dot(bump.outputs[0], (1, 0, 0))
see, _ = dot(geo.outputs["Normal"], geo.outputs["Incoming"])
round_, ROUND = dot(geo.outputs["Normal"], (1, 0, 0))
gate = node("ShaderNodeMapRange", interpolation_type="SMOOTHSTEP")      # 밤 쪽 깊숙이 있는 비탈이 혼자 빛나지 않게 구의 기울기로 막는다
gate.inputs["From Min"].default_value, gate.inputs["From Max"].default_value = -.06, .08
nt.links.new(round_, gate.inputs["Value"])
lit = math2("MULTIPLY", math2("MAXIMUM", lit, 0.0), gate.outputs[0])
shade = math2("DIVIDE", math2("MULTIPLY", lit, 2.0), math2("ADD", math2("ADD", lit, math2("MAXIMUM", see, 0.0)), .02))
EMIT, OUT_ = node("ShaderNodeEmission"), node("ShaderNodeOutputMaterial")
nt.links.new(gamma.outputs[0], EMIT.inputs[0])
nt.links.new(shade, EMIT.inputs[1])
nt.links.new(EMIT.outputs[0], OUT_.inputs[0])
me.materials.clear()
me.materials.append(m)
white = me.color_attributes.new("Col", "FLOAT_COLOR", "POINT")          # 내보내기가 정점 색을 찾는다. 색은 그림에서 읽는다
white.data.foreach_set("color", np.ones(len(me.vertices) * 4, np.float32))


def bake(name, kind, raw, size=(2048, 1024)):
    im = bpy.data.images.get(name)
    if im:
        bpy.data.images.remove(im)
    im = bpy.data.images.new(name, *size, alpha=False)
    im.colorspace_settings.name = "Non-Color" if raw else "sRGB"
    t = node("ShaderNodeTexImage", image=im)
    nt.nodes.active = t
    for o in bpy.context.selected_objects:
        o.select_set(False)
    GAME.select_set(True)
    bpy.context.view_layer.objects.active = GAME
    s = bpy.context.scene
    old = s.render.engine
    s.render.engine = "CYCLES"
    s.cycles.samples = 4
    if kind == "NORMAL":
        # 법선은 확산 재질로 굽는다
        d = node("ShaderNodeBsdfDiffuse")
        nt.links.new(bump.outputs[0], d.inputs["Normal"])
        nt.links.new(d.outputs[0], OUT_.inputs[0])
        bpy.ops.object.bake(type="NORMAL", normal_space="OBJECT", margin=4, use_clear=True)
        nt.nodes.remove(d)
    else:
        for l in list(EMIT.inputs[1].links):
            nt.links.remove(l)
        EMIT.inputs[1].default_value = 1.0
        bpy.ops.object.bake(type="EMIT", margin=4, use_clear=True)
        nt.links.new(shade, EMIT.inputs[1])
    nt.links.new(EMIT.outputs[0], OUT_.inputs[0])
    s.render.engine = old
    nt.nodes.remove(t)
    im.filepath_raw = str(ART / f"{name}.png")
    im.file_format = "PNG"
    im.save()
    a = np.empty(size[0] * size[1] * 4, np.float32)
    im.pixels.foreach_get(a)
    print(name, np.round(a.reshape(-1, 4).mean(0), 3), np.round(a.reshape(-1, 4).std(0), 3))


def phase(deg):
    """해가 달의 앞면에서 deg 만큼 비껴 비춘다. 0 = 보름, 90 = 반달"""
    SUN.inputs[1].default_value = ROUND.inputs[1].default_value = (math.cos(math.radians(deg)), math.sin(math.radians(deg)), .03)


def picture(path, deg, size=900):
    phase(deg)
    s = bpy.context.scene
    cam = bpy.data.objects.get("moon_cam") or bpy.data.objects.new("moon_cam", bpy.data.cameras.new("moon_cam"))
    if cam.name not in s.collection.objects:
        s.collection.objects.link(cam)
    cam.data.type, cam.data.ortho_scale = "ORTHO", 2.2
    cam.location = (5, 0, 0)
    cam.rotation_euler = (math.pi / 2, 0, math.pi / 2)
    keep = {o: o.hide_render for o in bpy.data.objects}
    for o in keep:
        o.hide_render = o not in (GAME, cam)
    old = (s.camera, s.render.engine, s.view_settings.view_transform, s.world)
    s.camera, s.render.engine, s.world = cam, "CYCLES", None
    s.cycles.samples = 16
    s.view_settings.view_transform = "Standard"
    s.render.resolution_x = s.render.resolution_y = size
    s.render.resolution_percentage = 100
    s.render.image_settings.file_format = "PNG"
    s.render.filepath = path
    bpy.ops.render.render(write_still=True)
    s.camera, s.render.engine, s.view_settings.view_transform, s.world = old
    for o, h in keep.items():
        o.hide_render = h


bake("MoonColor", "EMIT", False)
bake("MoonNormal", "NORMAL", True)
for deg in (0, 25, 85):
    picture(str(SRC / f"render_{deg}.png"), deg)
phase(0)
