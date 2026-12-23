"""달 1: 공 모양 바탕에 조각 붓(Draw)으로 바다 분지, 크레이터의 바닥, 테두리, 가운데 봉우리를 새긴다. 큰 것부터 작은 것 순서.
반지름 1. +X 가 지구를 보는 면, +Y 가 달의 동쪽, +Z 가 북쪽. 깊이는 눈에 보이게 실제의 두 배쯤이다.
"""
import random

KM = 1 / 1737.4
SEAS = [  # 위도, 경도, 동서 반지름, 남북 반지름(도), 짙기
    (34, -16, 18.5, 17.5, 1), (38, -52, 11, 12, .95), (18, -55, 12, 16, 1), (2, -50, 10, 11, .95), (5, -38, 11, 9, .85), (21, -41, 9, 9, .95),
    (50, -50, 9, 4.5, .9), (-9, -46, 6, 5, .75), (6, -28, 9, 5.5, .75), (-10, -23, 6, 6, .95), (-20, -15, 9.5, 10, .95), (-24.5, -38.6, 6.8, 6.8, 1),
    (27, 18, 11, 10, 1), (9, 30, 13.5, 9.5, 1.1), (2, 25, 8, 5.5, 1.1), (15, 38, 7, 6, 1.05), (17, 59, 8.6, 6.6, 1.1), (-4, 51, 9, 8, .95),
    (-14, 53, 5.5, 8, .85), (-15.2, 34.8, 5.4, 5.4, .95), (13.2, 4, 4.4, 3.4, .5), (1.8, 0, 6, 2.2, .3), (11.5, -8.5, 4.6, 4.2, .55),
    (59, -32, 11, 2.8, .8), (58, -8, 12, 3.2, .85), (56, 14, 10, 3, .8), (53, 33, 8, 2.8, .7), (-2, 87, 5, 6, .85), (13, 86, 6, 4, .8),
    (57, 81, 3.6, 3.6, .8), (-48, 92, 8, 8, .5), (45, -32, 3.8, 3.2, 1), (38, 30, 5, 3.4, .5), (19, 10, 4.5, 3.5, .8), (18, -31, 9, 5, .8), (18, 24, 4.5, 4, 1),
    (-14, -34, 6.5, 4.5, .75), (-30, -26, 5, 3, .5), (44, -20, 12, 5, .95), (9, -19, 9, 6, .6),
    (-6, 35, 5, 6, .9), (2, 42, 6, 5, 1), (6, 15, 6, 3, .4), (15, 25, 6, 5, 1.05), (-9, -34, 8, 5, .85), (16, 10, 6, 2.5, .4)]      # 끝의 줄은 바다끼리 잇는 자리
CRATERS = [  # 이름, 위도, 경도, 지름 km (위키백과 달 크레이터 목록)
    ("Tycho", -43.30, -11.22, 85.3), ("Copernicus", 9.62, -20.08, 96.1), ("Kepler", 8.12, -38.02, 29.5), ("Aristarchus", 23.73, -47.48, 40),
    ("Plato", 51.62, -9.38, 100.7), ("Grimaldi", -5.38, -68.37, 173.5), ("Langrenus", -8.86, 61.04, 132), ("Petavius", -25.39, 60.78, 184),
    ("Theophilus", -11.45, 26.28, 98.6), ("Clavius", -58.62, -14.73, 230.8), ("Ptolemaeus", -9.17, -1.83, 153.7), ("Proclus", 16.08, 46.88, 26.9),
    ("Archimedes", 29.72, -3.98, 81), ("Eratosthenes", 14.47, -11.32, 58.8), ("Longomontanus", -49.55, -21.88, 145.5), ("Schickard", -44.38, -55.12, 212),
    ("Gassendi", -17.55, -39.96, 111.4), ("Posidonius", 31.88, 29.98, 95), ("Aristoteles", 50.23, 17.32, 87.6), ("Stevinus", -32.48, 54.13, 71.5),
    ("Furnerius", -36.0, 60.54, 135), ("Byrgius", -24.73, -65.38, 84.5)]


def ll(lat, lon):
    a, b = math.radians(lat), math.radians(lon)
    return Vector((math.cos(a) * math.cos(b), math.cos(a) * math.sin(b), math.sin(a)))


def in_sea(p, grow=1.0):
    for la, lo, e, n, w in SEAS:
        c = ll(la, lo)
        if p.dot(c) < .8:
            continue
        east = Vector((-math.sin(math.radians(lo)), math.cos(math.radians(lo)), 0))
        d = p - c
        if math.hypot(math.degrees(d.dot(east)) / e, math.degrees(d.dot(c.cross(east))) / n) < grow:
            return True
    return False


class Chisel:
    """붓질 한 번 = 그 자리를 정면으로 보게 화면을 돌리고 붓을 긋는다"""

    def __init__(self, o):
        wm = bpy.context.window_manager
        self.win, self.area = next((w, a) for w in wm.windows for a in w.screen.areas if a.type == "VIEW_3D")
        self.region = next(r for r in self.area.regions if r.type == "WINDOW")
        self.rv = self.area.spaces[0].region_3d
        self.o, self.count = o, 0
        self.ctx = dict(window=self.win, area=self.area, region=self.region, object=o, active_object=o)
        with bpy.context.temp_override(**self.ctx):
            bpy.ops.object.mode_set(mode="SCULPT")
            bpy.ops.brush.asset_activate(asset_library_type="ESSENTIALS", relative_asset_identifier="brushes/essentials_brushes-mesh_sculpt.blend/Brush/Draw")
            s = bpy.context.tool_settings.sculpt
            self.brush = s.brush
            self.brush.use_locked_size = "VIEW"
            self.unified = getattr(s, "unified_paint_settings", None) or bpy.context.tool_settings.unified_paint_settings
            self.unified.use_unified_size = self.unified.use_unified_strength = False
            for ax in "xyz":
                setattr(self.o, f"use_mesh_mirror_{ax}", False)
            self.brush.use_pressure_size = self.brush.use_pressure_strength = False
        self.rv.view_perspective = "ORTHO"
        self.rv.view_location = (0, 0, 0)

    def look(self, p, span):
        """p 를 화면 가운데에, 화면 짧은 변의 절반이 span 이 되게"""
        self.rv.view_rotation = p.to_track_quat("Z", "Y")
        self.rv.view_location = p
        self.rv.view_distance = span * 6
        self.rv.update()
        from bpy_extras.view3d_utils import location_3d_to_region_2d as to2
        side = self.rv.view_rotation @ Vector((1, 0, 0))
        c = to2(self.region, self.rv, p)
        self.p, self.ax = p, (side, self.rv.view_rotation @ Vector((0, 1, 0)))
        self.c, self.px = c, (to2(self.region, self.rv, p + side * .1) - c).length * 10

    def draw(self, pts, r, power, dig):
        """pts = 화면 가운데에서 잰 (x, y), r = 붓 반지름. 단위는 달 반지름"""
        # 5.x 는 size 가 지름이다
        size = max(2, int(r * self.px * (2 if bpy.app.version >= (5, 0, 0) else 1)))
        self.brush.size = size
        self.brush.strength = power
        st = [dict(name="", location=tuple((self.p + self.ax[0] * x + self.ax[1] * y).normalized()), mouse=(self.c.x + x * self.px, self.c.y + y * self.px), mouse_event=(self.c.x + x * self.px, self.c.y + y * self.px),
                   pressure=1.0, size=size, x_tilt=0, y_tilt=0, time=i * .01, is_start=i == 0) for i, (x, y) in enumerate(pts)]
        bpy.ops.sculpt.brush_stroke(stroke=st, mode="INVERT" if dig else "NORMAL")
        self.count += 1


def crater(ch, lat, lon, km, power=1.0, peak=False):
    p, r = ll(lat, lon), km / 2 * KM
    ch.look(p, max(r * 3, .08))
    ch.draw([(0, 0)] * 2, r * .95, .55 * power, True)
    n = max(12, int(30 * r / .03))
    ch.draw([(math.cos(math.tau * i / n) * r, math.sin(math.tau * i / n) * r) for i in range(n + 1)], max(r * .30, .012), .24 * power, False)
    if peak:
        ch.draw([(0, 0)], r * .22, .5, False)


wipe("SKY")
bpy.ops.mesh.primitive_ico_sphere_add(subdivisions=8, radius=1)
MOON = put(bpy.context.object, "SKY", None, smooth=True, name="moon")
bpy.context.view_layer.objects.active = MOON
CH = Chisel(MOON)
with bpy.context.temp_override(**CH.ctx):
    for la, lo, e, n, w in SEAS:                                    # 1) 큰 형태: 낮고 평평한 바다 분지
        CH.look(ll(la, lo), .5)
        CH.draw([(0, 0)], math.radians(max(e, n)) * 1.05, .12 * w, True)
    for nm, la, lo, km in sorted(CRATERS, key=lambda c: -c[3]):      # 2) 이름 있는 크레이터
        crater(CH, la, lo, km, 1.0, km > 80 and nm not in ("Plato", "Grimaldi", "Ptolemaeus", "Schickard", "Archimedes"))
    rnd, made = random.Random(7), 0
    while made < 1100:                                               # 3) 고지대를 덮는 작은 크레이터
        p = Vector((abs(rnd.gauss(0, 1)), rnd.gauss(0, 1), rnd.gauss(0, 1))).normalized()
        if in_sea(p, 1.05) and rnd.random() < .93:
            continue
        crater(CH, math.degrees(math.asin(p.z)), math.degrees(math.atan2(p.y, p.x)), min(150, 36 * rnd.random() ** -.5), .8)
        made += 1
    bpy.ops.object.mode_set(mode="OBJECT")
r = [v.co.length for v in MOON.data.vertices]
print("붓질", CH.count, "반지름", round(min(r), 4), round(max(r), 4))
