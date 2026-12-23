"""별: 둥근 하늘(은하수의 옅은 빛)과 별마다 작은 사각형을 한 겹으로 이은 공. 별의 UV 가로에는 그 자리의 은하수 밝기를 4 단위로 얹는다. 적도 좌표: +X 적경 0시, +Y 적경 6시, +Z 하늘의 북극.
밝은 별 92개는 실제 자리(stars.csv), 나머지 2,600개는 은하수 쪽에 촘촘하게 뿌린다.
"""
import random
import numpy as np
from mathutils import noise
from mathutils.geometry import delaunay_2d_cdt
from mathutils.kdtree import KDTree

for o in [o for o in bpy.data.objects if o.name.startswith("stars")]:
    bpy.data.objects.remove(o)
TINT = dict(O=(.62, .74, 1.0), B=(.70, .80, 1.0), A=(.86, .91, 1.0), F=(1.0, .98, .95), G=(1.0, .92, .78), K=(1.0, .80, .58), M=(1.0, .66, .42))


def eq(ra, dec):
    a, d = math.radians(ra * 15), math.radians(dec)
    return Vector((math.cos(d) * math.cos(a), math.cos(d) * math.sin(a), math.sin(d)))


POLE, CORE = eq(12.857, 27.13), eq(17.761, -28.94)                   # 은하의 북극과 중심


def milky(p):
    b = math.asin(max(-1, min(1, p.dot(POLE))))
    core = max(0.0, p.dot(CORE)) ** 2
    w = .13 + .09 * core
    n = noise.fractal(p * 5, .6, 2.0, 4)
    dust = math.exp(-((b + .02 * n) / .035) ** 2) * max(0.0, .35 + .9 * noise.fractal(p * 7 + Vector((3, 3, 3)), .6, 2.0, 4))      # 가운데를 가르는 먼지 띠
    return max(0.0, math.exp(-(b / w) ** 2) * (.45 + .75 * core + .5 * n) * (1 - min(.8, dust)))


rnd = random.Random(1969)
rows = []
for line in open(bpy.app.driver_namespace["K"] + "\\stars.csv", encoding="utf-8"):
    if line.strip() and line[0] != "#":
        nm, ra, dec, mag, sp = line.strip().split(",")
        rows.append((eq(float(ra), float(dec)), float(mag), TINT[sp[0]]))
bright = [r[0] for r in rows]
while len(rows) < 2700:
    p = Vector((rnd.gauss(0, 1), rnd.gauss(0, 1), rnd.gauss(0, 1))).normalized()
    if rnd.random() > .34 + .9 * milky(p):
        continue
    mag = 2.7 + math.log10(1 + rnd.random() * (10 ** (.48 * 3.5) - 1)) / .48       # 어두울수록 많다. 2.7 ~ 6.2 등급
    if mag < 3.6 and any(p.dot(b) > .9986 for b in bright):
        continue
    rows.append((p, mag, TINT[rnd.choices("OBAFGKM", (1, 14, 22, 16, 14, 25, 8))[0]]))
# 하늘과 별이 겹치지 않게 별의 네 귀퉁이까지 넣어 공 하나를 삼각형으로 덮는다. 겹치면 그리는 순서에 따라 별이 지워진다.
# 하늘의 남극에서 평면에 비춰(원이 원으로 남는다) 들로네 삼각형으로 나눈다. 적위 -75도 아래는 울산에서 보이지 않아 비운다
rows.sort(key=lambda r: r[1])
pts, owner, edges = [], [], []
stars = []
taken = []
for p, mag, tint in rows:
    flux = 10 ** (-.4 * mag)
    s = .0030 + .0034 * min(1.0, flux) ** .5
    if any(p.dot(q) > 1 - (2.2 * (s + r)) ** 2 / 2 for q, r in taken):      # 붙은 별은 밝은 쪽만 남긴다
        continue
    taken.append((p, s))
    lum = min(1.6, flux ** .62)                                      # 눈으로 볼 때처럼 밝기 차이를 조금 좁힌다
    u = p.cross(Vector((0, 0, 1)) if abs(p.z) < .95 else Vector((1, 0, 0))).normalized()
    w = p.cross(u)
    if p.z < math.sin(math.radians(-73)):
        continue
    k = len(pts)
    edges += [(k, k + 1), (k + 1, k + 2), (k + 2, k + 3), (k + 3, k)]
    for a, b in ((-1, -1), (1, -1), (1, 1), (-1, 1)):
        pts.append((p + u * (a * s) + w * (b * s)).normalized())
        owner.append(len(stars) + 1)
    stars.append((p, u, w, s, tuple(c * lum for c in tint)))
bpy.ops.mesh.primitive_ico_sphere_add(subdivisions=5, radius=1)
dome = bpy.context.object
tree = KDTree(len(stars))
for i, r in enumerate(stars):
    tree.insert(r[0], i)
tree.balance()
for v in dome.data.vertices:
    q, i, d = tree.find(v.co)
    if d > .02 and v.co.z > math.sin(math.radians(-75)):
        pts.append(v.co.normalized())
        owner.append(0)
bpy.data.objects.remove(dome)
_, _, tris, back, _, _ = delaunay_2d_cdt([Vector((p.x / (1 + p.z), p.y / (1 + p.z))) for p in pts], edges, [], 0, 1e-7)
back = [i[0] for i in back]
verts, faces, uvs, cols, count = [], [], [], [], [0] * len(stars)
for t in tris:
    ks = [back[i] for i in t]
    vs = [pts[i] for i in ks]
    if (vs[1] - vs[0]).cross(vs[2] - vs[0]).dot(vs[0]) > 0:             # 안쪽에서 본다
        vs.reverse()
        ks.reverse()
    ids = {owner[i] for i in ks}
    star = ids.pop() if len(ids) == 1 else 0
    faces.append((len(verts), len(verts) + 1, len(verts) + 2))
    for v in vs:
        verts.append(v)
        if star:
            p, u, w, s, tint = stars[star - 1]
            uvs.append((max(-1, min(1, round(v.dot(u) / s))) + 4 * round(milky(p) * .016 / .0005), max(-1, min(1, round(v.dot(w) / s)))))
            cols.append(tint)
        else:
            m = milky(v) * .016
            uvs.append((0, 0))
            cols.append((m * .86, m * .92, m))
    if star:
        count[star - 1] += 1
me = bpy.data.meshes.new("stars")
me.from_pydata(verts, [], faces)
STARS = bpy.data.objects.new("stars", me)
coll("SKY").objects.link(STARS)
ca = me.color_attributes.new("Col", "FLOAT_COLOR", "POINT")
ca.data.foreach_set("color", np.array([(*c, 1) for c in cols], np.float32).ravel())
STAR_UV = uvs
area = sum(p.area for p in me.polygons)
print("별", len(stars), "삼각형", len(faces), "사각형이 온전한 별", sum(c == 2 for c in count), "빠진 점", len(pts) - len(set(back)), "넓이 / 4pi", round(area / (4 * math.pi), 4))
