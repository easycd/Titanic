"""별: 둥근 하늘(은하수의 옅은 빛)과 별마다 작은 사각형. 적도 좌표: +X 적경 0시, +Y 적경 6시, +Z 하늘의 북극.
밝은 별 92개는 실제 자리(stars.csv), 나머지 2,600개는 은하수 쪽에 촘촘하게 뿌린다. 하늘 삼각형이 별보다 먼저 온다.
"""
import random
import numpy as np
from mathutils import noise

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


bpy.ops.mesh.primitive_ico_sphere_add(subdivisions=6, radius=1)
dome = bpy.context.object
dv = [v.co.copy() for v in dome.data.vertices]
df = [tuple(reversed(p.vertices)) for p in dome.data.polygons]          # 안쪽에서 본다
bpy.data.objects.remove(dome)
verts, faces, uvs, cols = list(dv), list(df), [(0, 0)] * len(dv), []
for p in dv:
    m = milky(p) * .016
    cols.append((m * .86, m * .92, m * 1.0))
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
for p, mag, tint in rows:
    flux = 10 ** (-.4 * mag)
    lum = min(1.6, flux ** .62)                                      # 눈으로 볼 때처럼 밝기 차이를 조금 좁힌다
    s = .0030 + .0034 * min(1.0, flux) ** .5
    u = p.cross(Vector((0, 0, 1)) if abs(p.z) < .95 else Vector((1, 0, 0))).normalized()
    w = p.cross(u)
    k = len(verts)
    for a, b in ((-1, -1), (1, -1), (1, 1), (-1, 1)):
        verts.append(p * .95 + u * (a * s) + w * (b * s))
        uvs.append((a, b))
        cols.append(tuple(c * lum for c in tint))
    faces.append((k + 3, k + 2, k + 1, k))                            # 앞면이 가운데(보는 사람) 쪽
me = bpy.data.meshes.new("stars")
me.from_pydata(verts, [], faces)
STARS = bpy.data.objects.new("stars", me)
coll("SKY").objects.link(STARS)
ca = me.color_attributes.new("Col", "FLOAT_COLOR", "POINT")
ca.data.foreach_set("color", np.array([(*c, 1) for c in cols], np.float32).ravel())
STAR_UV = uvs
n = me.polygons[len(df)].normal
print("하늘", len(df), "별", len(rows), "안쪽을 보는가", n.dot(rows[0][0]) < 0, me.polygons[0].normal.dot(dv[df[0][0]]) < 0)
