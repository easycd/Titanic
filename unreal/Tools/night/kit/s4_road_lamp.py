"""도로 가로등. 8각 테이퍼 강관 10 m, 굽은 팔 2.4 m, 납작한 LED 등. 팔 쪽이 +X. 뒤에 기존 등에 덧붙일 렌즈와 빛 번짐 판."""
for g in ("ROAD", "ROAD_lens", "STREET_lens", "FLOOD_lens", "GLOW"):
    wipe(g)
G = "ROAD"
tube("r_foot", G, "conc", (0, 0, -.4), (0, 0, .12), .30, seg=10, smooth=False)
box("r_plate", G, "galv", (.38, .38, .025), (0, 0, .132))
for x in (-.14, .14):
    for y in (-.14, .14):
        tube(f"r_bolt{x}{y}", G, "galv", (x, y, .14), (x, y, .20), .016, seg=6, smooth=False)
tube("r_shroud", G, "galv", (0, 0, .14), (0, 0, .42), .125, .115, seg=12)
tube("r_pole", G, "galv", (0, 0, .14), (0, 0, 9.0), .10, .052, seg=10)
box("r_hatch", G, "dark", (.02, .10, .34), (-.095, 0, .95), bevel=.006)
box("r_box", G, "galv", (.10, .16, .30), (-.13, 0, 1.9), bevel=.01)                     # 점멸기 상자
tube("r_sleeve", G, "galv", (0, 0, 8.80), (0, 0, 9.12), .064, seg=10)
# 팔: 곡선에 두께를 준다
cu = bpy.data.curves.new("r_arm", "CURVE")
cu.dimensions, cu.bevel_depth, cu.bevel_resolution, cu.resolution_u, cu.use_fill_caps = "3D", .036, 1, 7, True
sp = cu.splines.new("BEZIER")
sp.bezier_points.add(1)
for bp, co, h0, h1 in zip(sp.bezier_points, ((0, 0, 9.05), (1.95, 0, 9.98)), ((0, 0, 8.6), (1.0, 0, 9.90)), ((0, 0, 9.75), (2.4, 0, 10.02))):
    bp.co, bp.handle_left, bp.handle_right = co, h0, h1
o = bpy.data.objects.new("r_arm", cu)
bpy.context.scene.collection.objects.link(o)
bpy.context.view_layer.update()
me = bpy.data.meshes.new_from_object(o.evaluated_get(bpy.context.evaluated_depsgraph_get()))
bpy.data.objects.remove(o)
put(bpy.data.objects.new("r_arm", me), G, "galv", smooth=True)
# 등: 앞이 얇아지는 납작한 몸통 + 방열핀 + 목
HX, HZ = 2.40, 9.985
h = box("r_head", G, "dark", (.78, .30, .085), (HX, 0, HZ))
for v in h.data.vertices:
    if v.co.x > 0 and v.co.z > 0:
        v.co.z -= .035
    if v.co.x > 0:
        v.co.y *= .86
b = h.modifiers.new("Bevel", "BEVEL")
b.width, b.segments = .016, 2
tube("r_neck", G, "dark", (1.86, 0, 9.975), (2.08, 0, 9.985), .048, .044, seg=10)
array(box("r_fin", G, "dark", (.30, .008, .03), (HX - .15, -.105, HZ + .048)), 8, (0, .03, 0))
tube("r_cell", G, "galv", (HX - .25, 0, HZ + .04), (HX - .25, 0, HZ + .10), .035, seg=8)     # 광센서
box("r_lens", "ROAD_lens", "lens", (.52, .20, .012), (HX + .03, 0, HZ - .047))
box("s_lens", "STREET_lens", "lens", (.66, .20, .016), (0, 0, -.010))                      # 기존 가로등 머리 밑면 (0.75 x 0.28)
for s in (-1, 0, 1):
    box(f"f_lens{s}", "FLOOD_lens", "lens", (.016, .40, .19), (.012, s * .75, 0))         # 기존 투광등 앞면 (렌즈 셋)
