"""달 2: 조각한 면에 색을 칠한다 (정점 색). 고지대, 바다, 크레이터 둘레의 밝은 가루, 뻗어 나간 줄무늬. 그다음 게임용으로 면을 줄인다."""
import random
import numpy as np
from mathutils import noise


def smooth(a, b, x):
    t = np.clip((x - a) / (b - a), 0, 1)
    return t * t * (3 - 2 * t)


for o in [o for o in bpy.data.objects if o.name.startswith("moon_game")]:
    bpy.data.objects.remove(o)
me = MOON.data
V = np.empty(len(me.vertices) * 3)
me.vertices.foreach_get("co", V)
V = V.reshape(-1, 3)
P = V / np.linalg.norm(V, axis=1, keepdims=True)
front = P[:, 0] > -.25                                              # 뒷면은 보이지 않는다


def fbm(freq, octaves, off=(0, 0, 0)):
    out = np.zeros(len(P))
    for i in np.nonzero(front)[0]:
        out[i] = noise.fractal(Vector(P[i] * freq) + Vector(off), .55, 2.0, octaves)
    return out


wx, wy, big, fine = fbm(4, 5, (3, 1, 7)), fbm(4, 5, (9, 5, 2)), fbm(3, 5, (1, 8, 4)), fbm(22, 4, (5, 5, 5))


def local(lat, lon):
    c = ll(lat, lon)
    e = Vector((-math.sin(math.radians(lon)), math.cos(math.radians(lon)), 0))
    n = c.cross(e)
    d = np.degrees(np.arccos(np.clip(P @ np.array(c), -1, 1)))
    a = np.arctan2(P @ np.array(n), P @ np.array(e))
    return d, a


sea = np.zeros(len(P))
for la, lo, e, n, w in SEAS:
    d, a = local(la, lo)
    q = np.hypot((d * np.cos(a) + wx * 4.2) / e, (d * np.sin(a) + wy * 4.2) / n)       # 가장자리를 노이즈로 흐트러뜨린다
    sea = np.maximum(sea, min(w, 1.0) * smooth(1.24, .80, q + fine * .22))
for la, lo, km in ((51.62, -9.38, 101), (-5.38, -68.37, 150), (-44.4, -55.1, 110), (-1.6, -66.5, 60)):      # 바닥이 검은 크레이터
    d, a = local(la, lo)
    sea = np.maximum(sea, .95 * smooth(1.05, .80, d / (km / 2 / 30.3)))
south, _ = local(-40, 0)
high = .47 + .08 * big + .10 * fine + .09 * smooth(45, 10, south)
mare = .145 + .05 * big + .02 * fine
lum = high * (1 - sea) + mare * sea
glow = np.zeros(len(P))
for la, lo, km, reach, amp, arms, seed in (                              # 새 크레이터의 가루와 줄무늬: 자리, 지름, 줄 길이(도), 밝기, 줄 수
        (-43.3, -11.22, 85, 70, .60, 14, 1), (9.62, -20.08, 96, 14, .40, 17, 2), (8.12, -38.02, 30, 11, .36, 12, 3), (23.73, -47.48, 40, 7, .50, 9, 4),
        (16.08, 46.88, 27, 8, .45, 6, 5), (-8.86, 61.04, 132, 9, .22, 9, 6), (-32.5, 54.1, 72, 13, .30, 9, 7), (-24.7, -65.4, 70, 11, .30, 9, 8),
        (-11.45, 26.28, 99, 5, .16, 7, 9), (32.8, 22.0, 18, 5, .16, 5, 10), (46, 45, 30, 9, .22, 7, 11), (62, 50, 40, 12, .22, 7, 12)):
    d, a = local(la, lo)
    r = km / 2 / 30.3
    rnd = random.Random(seed)
    streak = np.zeros(len(P))
    for k in range(arms):
        t = math.tau * (k + rnd.uniform(-.35, .35)) / arms
        long = reach * rnd.uniform(.35, 1.0)
        off = np.abs((a - t + math.pi) % math.tau - math.pi) * np.sin(np.radians(d)) * 57.3      # 줄에서 벗어난 거리(도)
        wide = (.5 + .035 * d) * rnd.uniform(.7, 1.3)
        streak = np.maximum(streak, np.exp(-(off / wide) ** 2) * smooth(long, long * .25, d) * rnd.uniform(.5, 1))
    halo = np.exp(-np.maximum(d - r, 0) / (r * (2.4 if seed == 1 else 1.5)))
    core = smooth(r * 1.15, r * .9, d)
    ring = np.exp(-((d - r * 1.9) / (r * .5)) ** 2) * (.10 if seed == 1 else 0)               # 티코 둘레의 어두운 고리
    glow = np.maximum(glow, amp * np.maximum(np.maximum(halo * (.75 + .6 * fine), core * .9), streak * (.72 + .9 * fine))) - ring * .3
lum = lum + glow * (.75 + .25 * (1 - sea))
rnd = random.Random(21)
for _ in range(170):                                                # 작은 새 크레이터의 밝은 점
    p = Vector((abs(rnd.gauss(0, 1)), rnd.gauss(0, 1), rnd.gauss(0, 1))).normalized()
    d = np.degrees(np.arccos(np.clip(P @ np.array(p), -1, 1)))
    lum = lum + rnd.uniform(.06, .22) * np.exp(-(d / rnd.uniform(.35, .8)) ** 2)
lum = np.clip(lum, .07, 1.0)
tr, _ = local(8, 30)
blue = sea * smooth(17, 8, tr)                                       # 고요의 바다는 푸른 기, 고지대와 맑음의 바다는 누런 기
rgb = np.stack([lum * (1.0 - .07 * blue), lum * (.965 - .01 * blue), lum * (.90 + .06 * blue)], 1)
for a in list(me.color_attributes):
    me.color_attributes.remove(a)
ca = me.color_attributes.new("Col", "FLOAT_COLOR", "POINT")
ca.data.foreach_set("color", np.concatenate([rgb, np.ones((len(P), 1))], 1).astype(np.float32).ravel())
m = bpy.data.materials.get("moon") or bpy.data.materials.new("moon")
m.use_nodes = True
nt = m.node_tree
nt.nodes.clear()
at, bs, ot = nt.nodes.new("ShaderNodeVertexColor"), nt.nodes.new("ShaderNodeEmission"), nt.nodes.new("ShaderNodeOutputMaterial")
at.layer_name = "Col"
nt.links.new(at.outputs[0], bs.inputs[0])
nt.links.new(bs.outputs[0], ot.inputs[0])
me.materials.clear()
me.materials.append(m)
# 게임용: 앞면은 촘촘하게 두고 뒷면을 크게 줄인다. 조각한 원본은 그대로 남긴다
GAME = MOON.copy()
GAME.data = me.copy()
GAME.name = "moon_game"
coll("SKY").objects.link(GAME)
vg = GAME.vertex_groups.new(name="back")
for lo_, hi_, w in ((-2, -.05, 1.0), (-.05, 2, .22)):
    vg.add([int(i) for i in np.nonzero((P[:, 0] > lo_) & (P[:, 0] <= hi_))[0]], w, "REPLACE")
dc = GAME.modifiers.new("Decimate", "DECIMATE")
dc.ratio, dc.vertex_group, dc.vertex_group_factor = .2, "back", 1.0
bpy.context.view_layer.update()
g_ = GAME.evaluated_get(bpy.context.evaluated_depsgraph_get()).data
print("게임용 면", len(g_.polygons), "앞면", sum(1 for p in g_.polygons if p.center.x > 0))
GAME.location.y = 2.3
