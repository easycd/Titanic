"""조명탑 1: 기초, 굵은 강관 기둥, 밑판과 앵커, 점검문, 등받이 울타리가 있는 사다리. 기둥 꼭대기 z = 40.6"""
wipe("MAST_shaft")
G = "MAST_shaft"
o = tube("footing", G, "conc", (0, 0, -.6), (0, 0, .55), 1.2, 1.12, seg=8, smooth=False)
o.rotation_euler[2] += math.pi / 8
R0, R1, TOP = .72, .40, 40.6                                      # 기둥 밑과 위의 반지름


def rad(z):
    return R0 + (R1 - R0) * (z - .6) / (TOP - .6)


for i, (a, b) in enumerate(((.6, 11.2), (11.2, 22.0), (22.0, 32.0), (32.0, TOP))):      # 네 토막을 이어 세운다. 이음매는 위 토막이 겹친 턱
    tube(f"shaft{i}", G, "white", (0, 0, a), (0, 0, b), rad(a) + (.012 if i % 2 == 0 else 0), rad(b) + (.012 if i % 2 == 0 else 0), seg=20, caps=(i == 3))
tube("base_plate", G, "galv", (0, 0, .55), (0, 0, .61), 1.02, seg=20, smooth=False)
for i in range(12):
    a = math.tau * (i + .5) / 12
    c, s = math.cos(a), math.sin(a)
    tube(f"bolt{i}", G, "galv", (c * .92, s * .92, .6), (c * .92, s * .92, .74), .035, seg=6, smooth=False)
    bpy.ops.mesh.primitive_plane_add(size=1)                        # 밑판의 보강 리브 (직각 삼각형)
    a2 = math.tau * i / 12
    v = [Vector((R0 - .02, 0, .61)), Vector((1.0, 0, .61)), Vector((R0 - .02, 0, 1.15))]
    me = bpy.data.meshes.new("rib")
    t = .014
    me.from_pydata([p + Vector((0, k, 0)) for k in (-t, t) for p in v], [], [(0, 1, 2), (3, 5, 4), (0, 3, 4, 1), (1, 4, 5, 2), (2, 5, 3, 0)])
    r = bpy.context.object
    r.data = me
    r.rotation_euler[2] = a2
    put(r, G, "white", name=f"rib{i}")
# 점검문과 분전함은 양옆
box("hatch", G, "galv", (.42, .05, 1.0), (0, -rad(1.9), 1.9), bevel=.012)
box("panel_box", G, "dark", (.62, .32, .95), (0, rad(1.9) + .02, 1.95), bevel=.015)
# 사다리: 뒤쪽 바깥. 2.6 m 위부터 등받이 고리
X = -(R0 + .30)
Z0, Z1 = .9, 34.55
for s in (-1, 1):
    tube(f"rail{s}", G, "galv", (X, s * .21, Z0), (-(rad(Z1) + .30), s * .21, Z1), .024, seg=6, caps=False)
n = int((Z1 - Z0) / .33)
rung = tube("rungs", G, "galv", (X, -.21, Z0 + .2), (X, .21, Z0 + .2), .012, seg=5, caps=False)
array(rung, n, ((rad(Z0) - rad(Z1)) * .33 / (Z1 - Z0), 0, .33))
for k in range(int((Z1 - 2.9) / 1.35)):                         # 고리
    z = 2.9 + 1.35 * k
    x = -(rad(z) + .30)
    me = bpy.data.meshes.new("hoop")
    pts, faces = [], []
    for i in range(9):
        a = math.pi * i / 8
        for dz in (-.025, .025):
            pts.append((x - math.sin(a) * .70, math.cos(a) * .36, z + dz))
    for i in range(8):
        faces += [(2 * i, 2 * i + 1, 2 * i + 3, 2 * i + 2)]
    me.from_pydata(pts, [], faces)
    h = bpy.data.objects.new("hoop", me)
    put(h, G, "galv", name=f"hoop{k}")
    h.modifiers.new("Thick", "SOLIDIFY").thickness = .008
    if k % 3 == 0:                                                  # 기둥에 묶는 브래킷
        for s in (-1, 1):
            tube(f"br{k}{s}", G, "galv", (x, s * .21, z), (-(rad(z) - .03), s * .21, z), .02, seg=5, caps=False)
for a in (30, 90, 150):                                             # 고리를 잇는 세로 띠
    a = math.radians(a)
    p = lambda z: (-(rad(z) + .30) - math.sin(a) * .70, math.cos(a) * .36, z)
    tube(f"strap{a:.1f}", G, "galv", p(2.9), p(Z1 - .1), .014, seg=4, caps=False)
