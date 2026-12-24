"""조명탑 2: 등판. 아래로 숙인 큰 틀에 투광등 6줄 x 10개, 줄마다 가로대, 아래와 가운데에 점검 발판과 난간. 등판 가운데 z = 38"""
wipe("MAST_head")
wipe("MAST_fx")
G = "MAST_head"
CX, CZ, LEAN, W, ROW, STEP = 1.45, 38.0, math.radians(12), 9.0, 1.12, .88


def at(y, v, out=0.0):
    """등판 위의 자리. v = 가운데에서 위로, out = 앞으로"""
    return Vector((CX + math.sin(LEAN) * v + math.cos(LEAN) * out, y, CZ + math.cos(LEAN) * v - math.sin(LEAN) * out))


def beam(name, a, b, w, d, m="galv"):
    a, b = Vector(a), Vector(b)
    o = box(name, G, m, (w, d, (b - a).length), (0, 0, 0))
    o.matrix_world = Matrix.Translation((a + b) / 2) @ (b - a).to_track_quat("Z", "X").to_matrix().to_4x4()
    return o


H = ROW * 5
for y in (-4.35, -1.5, 1.5, 4.35):                                   # 세로 기둥
    beam(f"post{y}", at(y, -H / 2 - .75, -.22), at(y, H / 2 + .5, -.22), .12, .12)
for r in range(6):                                                  # 등이 걸리는 가로대
    v = -H / 2 + ROW * r
    beam(f"bar{r}", at(-W / 2 - .05, v - .33, -.08), at(W / 2 + .05, v - .33, -.08), .09, .09)
beam("top_bar", at(-W / 2 + .1, H / 2 + .5, -.22), at(W / 2 - .1, H / 2 + .5, -.22), .10, .10)
for k, (ya, yb) in enumerate(((-4.35, -1.5), (1.5, 4.35))):              # 뒤쪽 가새
    for v0, v1 in ((-H / 2 - .5, 0), (0, H / 2 + .4)):
        beam(f"brace{k}{v0:.1f}a", at(ya, v0, -.30), at(yb, v1, -.30), .05, .05)
        beam(f"brace{k}{v0:.1f}b", at(yb, v0, -.30), at(ya, v1, -.30), .05, .05)
for v in (-2.2, 0.0, 2.2):                                           # 기둥에서 나온 팔
    z = at(0, v).z
    for s in (-1, 1):
        beam(f"arm{v}{s}", (0, s * .25, z), at(s * 1.5, v, -.26), .16, .16, "white")
    tube(f"collar{v}", G, "white", (0, 0, z - .22), (0, 0, z + .22), .50, seg=20)
for lv, v in enumerate((-H / 2 - .72, -H / 2 + ROW * 3 - .52)):          # 점검 발판. 등 뒤쪽에 0.75 m 폭
    c = at(0, v)
    x1 = c.x - .34
    x0 = x1 - .78
    box(f"deck{lv}", G, "grate", (x1 - x0, W + .3, .05), ((x0 + x1) / 2, 0, c.z))
    for x in (x0, x1):
        box(f"edge{lv}{x:.1f}", G, "galv", (.04, W + .3, .14), (x, 0, c.z + .02))
    back = x0
    for hgt in (.55, 1.1):                                          # 난간
        for y0, y1 in ((-W / 2 - .15, -.62), (.62, W / 2 + .15)) if lv == 0 else ((-W / 2 - .15, W / 2 + .15),):
            tube(f"rail{lv}{hgt}{y0:.1f}", G, "yellow", (back, y0, c.z + hgt), (back, y1, c.z + hgt), .02, seg=5)
        for s in (-1, 1):
            tube(f"side{lv}{hgt}{s}", G, "yellow", (x0, s * (W / 2 + .15), c.z + hgt), (x1, s * (W / 2 + .15), c.z + hgt), .02, seg=5)
    for i in range(8):
        y = -W / 2 - .15 + (W + .3) * i / 7
        tube(f"stan{lv}{i}", G, "yellow", (back, y, c.z), (back, y, c.z + 1.1), .02, seg=5)
c = at(0, -H / 2 - .72)                                              # 사다리에서 아래 발판으로 건너는 자리, 위 발판으로 오르는 사다리
box("landing", G, "grate", (.62, 1.24, .05), (c.x - 1.12 - .29, 0, c.z))
for s in (-1, 1):
    for hgt in (.55, 1.1):
        tube(f"land_rail{s}{hgt}", G, "yellow", (c.x - 1.72, s * .62, c.z + hgt), (c.x - 1.12, s * .62, c.z + hgt), .02, seg=5)
    tube(f"land_post{s}", G, "yellow", (c.x - 1.72, s * .62, c.z), (c.x - 1.72, s * .62, c.z + 1.1), .02, seg=5)
    tube(f"up{s}", G, "galv", (-.18, 1.6 + s * .2, c.z), (.36, 1.6 + s * .2, c.z + 4.4), .022, seg=5)
array(tube("up_rungs", G, "galv", (-.14, 1.4, c.z + .3), (-.14, 1.8, c.z + .3), .012, seg=4, caps=False), 12, (.0405, 0, .33))
# 꼭대기: 피뢰침과 항공 장애등
tube("rod", G, "galv", (0, 0, 40.6), (0, 0, 42.6), .022, .008, seg=6)
tube("beacon_base", G, "dark", (.18, 0, 40.6), (.18, 0, 40.75), .10, seg=10)
tube("beacon", G, "red", (.18, 0, 40.75), (.18, 0, 40.98), .085, .06, seg=10)
# 투광등(폭 0.76 m). 줄마다 조금씩 다르게 숙인다: 아래 줄은 가까이, 위 줄은 멀리. 좌우 끝은 바깥으로 벌린다
src = [o for o in coll("FX").objects]
for r in range(6):
    for c in range(10):
        y = (c - 4.5) * STEP
        down = math.radians(36 - 4 * r)
        turn = math.radians((c - 4.5) * 5.0)
        t = Matrix.Translation(at(y, -H / 2 + ROW * r, .10)) @ Matrix.Rotation(turn, 4, "Z") @ Matrix.Rotation(down, 4, "Y") @ Matrix.Scale(1.22, 4)
        for o in src:
            d = bpy.data.objects.new(f"{o.name}_{r}{c}", o.data)
            coll("MAST_fx").objects.link(d)
            d.matrix_world = t @ o.matrix_world
            for md in o.modifiers:
                n = d.modifiers.new(md.name, md.type)
                for p in md.bl_rna.properties:
                    if not p.is_readonly and p.identifier not in ("name", "type"):
                        try:
                            setattr(n, p.identifier, getattr(md, p.identifier))
                        except (AttributeError, TypeError):
                            pass
