"""공장 외장 부품을 블렌더에서 만들어 SourceArt/Env/plant_kit.blend 와 plant_kit.npz 로 내보낸다.

블렌더 안에서 실행한다 (MCP 의 execute_blender_code 나 블렌더의 텍스트 창):
    exec(compile(open(r"<저장소>/unreal/Tools/modeling/blender/plant_kit.py", encoding="utf-8").read(), "plant_kit", "exec"))

벽에 붙는 부품은 벽이 y = 0 면이고 바깥이 -Y, 원점은 아랫변 가운데다. 지붕과 바닥에 놓는 부품은 원점이 바닥 가운데다.
단위는 m. 재질 이름은 Tools/modeling/materials.py 의 이름이고, 정점 색 paint 의 값이 음수면 놓을 때 주는 색으로 칠한다.
a_site.py 가 plantkit.py 를 거쳐 npz 를 읽어 놓는다. 모양은 공개된 사진에서 흔한 형식을 보고 직접 만든 것이다.
"""
import math
import os

import bmesh
import bpy
import numpy as np
from mathutils import Matrix, Vector

OUT = globals().get("KIT_OUT") or r"C:\Project\Titanic_env_models\unreal\SourceArt\Env"


def lin(h):
    c = [int(h[i:i + 2], 16) / 255 for i in (0, 2, 4)]
    return tuple(x / 12.92 if x <= 0.04045 else ((x + 0.055) / 1.055) ** 2.4 for x in c)


STEEL, DARK, WHITE, GREY, GALV = "aab0b4", "2c3034", "e4e6e4", "8b9094", "bfc4c6"
RUBBER, YELLOW, GLASS, RED = "161718", "e2b100", "26343c", "b3261e"


class Part:
    def __init__(self, name):
        self.name, self.bm, self.mats = name, bmesh.new(), []
        self.col = self.bm.loops.layers.float_color.new("paint")

    def _tag(self, faces, mat, col, smooth):
        if mat not in self.mats:
            self.mats.append(mat)
        c = (-1.0, -1.0, -1.0) if col is None else (-col,) * 3 if isinstance(col, float) else lin(col)
        for f in faces:
            f.material_index = self.mats.index(mat)
            f.smooth = smooth
            for lp in f.loops:
                lp[self.col] = (*c, 1.0)

    def box(self, x0, y0, z0, x1, y1, z1, mat="t_metal", col=GREY, bevel=0.0, skip=""):
        """skip: 보이지 않는 면을 뺀다 (n = -Y 앞, b = +Y 뒤, d = 바닥, u = 위, l = -X, r = +X)."""
        before = set(self.bm.faces)
        m = Matrix.Translation(((x0 + x1) / 2, (y0 + y1) / 2, (z0 + z1) / 2)) @ Matrix.Diagonal((x1 - x0, y1 - y0, z1 - z0, 1))
        r = bmesh.ops.create_cube(self.bm, size=1.0, matrix=m)
        if bevel > 0:
            e = list({e for v in r["verts"] for e in v.link_edges})
            bmesh.ops.bevel(self.bm, geom=e, offset=bevel, segments=1, affect="EDGES", profile=0.5)
        faces = [f for f in self.bm.faces if f not in before]
        ax = {"n": (0, -1, 0), "b": (0, 1, 0), "d": (0, 0, -1), "u": (0, 0, 1), "l": (-1, 0, 0), "r": (1, 0, 0)}
        for f in faces:
            f.normal_update()
        drop = [f for f in faces if any(f.normal.dot(Vector(ax[s])) > 0.99 for s in skip)]
        faces = [f for f in faces if f not in drop]
        self._tag(faces, mat, col, False)
        bmesh.ops.delete(self.bm, geom=drop, context="FACES")
        return self

    def cyl(self, p0, p1, r0, r1=None, seg=12, mat="t_metal", col=GREY, caps=True):
        p0, p1 = Vector(p0), Vector(p1)
        before = set(self.bm.faces)
        d = p1 - p0
        m = Matrix.Translation((p0 + p1) / 2) @ d.to_track_quat("Z", "Y").to_matrix().to_4x4()
        bmesh.ops.create_cone(self.bm, cap_ends=caps, cap_tris=False, segments=seg, radius1=r0, radius2=r0 if r1 is None else r1, depth=d.length, matrix=m)
        faces = [f for f in self.bm.faces if f not in before]
        self._tag(faces, mat, col, True)
        for f in faces:
            if len(f.verts) > 4:
                f.smooth = False
        return self

    def face(self, pts, mat, col):
        f = self.bm.faces.new([self.bm.verts.new(p) for p in pts])
        self._tag([f], mat, col, False)
        return self

    def path(self, pts, r, seg=8, mat="t_metal", col=GREY):
        for a, b in zip(pts[:-1], pts[1:]):
            self.cyl(a, b, r, seg=seg, mat=mat, col=col, caps=False)
        return self

    def sweep(self, prof, x0, x1, mat, col):
        """(y, z) 옆모습을 x 로 민다. 옆모습은 바깥이 왼쪽에 오는 차례로 준다."""
        for (y0, z0), (y1, z1) in zip(prof[:-1], prof[1:]):
            self.face([(x0, y0, z0), (x1, y0, z0), (x1, y1, z1), (x0, y1, z1)], mat, col)
        return self

    def done(self):
        old = bpy.data.objects.get(self.name)
        if old:
            bpy.data.objects.remove(old, do_unlink=True)
        me = bpy.data.meshes.new(self.name)
        self.bm.to_mesh(me)
        self.bm.free()
        for m in self.mats:
            mat = bpy.data.materials.get(m) or bpy.data.materials.new(m)
            mat.use_nodes = True
            me.materials.append(mat)
        ob = bpy.data.objects.new(self.name, me)
        KIT.objects.link(ob)
        return ob


KIT = bpy.data.collections.get("PlantKit") or bpy.data.collections.new("PlantKit")
if KIT.name not in bpy.context.scene.collection.children:
    bpy.context.scene.collection.children.link(KIT)


def window():                                               # 띠창 한 칸 3.0 x 1.8 m. 벽에서 0.16 m 들어간 자리에 끼운다
    p = Part("window")
    p.face([(-1.5, 0.12, 0), (1.5, 0.12, 0), (1.5, 0.12, 1.8), (-1.5, 0.12, 1.8)], "t_gloss", GLASS)
    for x in (-1.5, -0.5, 0.5):
        p.box(x - 0.03, 0.04, 0.0, x + 0.03, 0.12, 1.8, col=GALV, skip="bdu")
    for z, h in ((0.0, 0.07), (1.15, 0.05), (1.73, 0.07)):
        p.box(-1.5, 0.05, z, 1.5, 0.12, z + h, col=GALV, skip="blr")
    p.box(-1.5, -0.06, -0.05, 1.5, 0.12, 0.0, col=GALV, skip="blr")      # 창대
    p.done()


def shutter():                                              # 롤업 셔터 5.0 x 5.0 m
    p = Part("shutter")
    n = 20
    for i in range(n):                                      # 살 하나마다 위가 밖으로 나온다
        z = 5.0 * i / n
        p.face([(-2.5, -0.05, z), (2.5, -0.05, z), (2.5, -0.10, z + 0.21), (-2.5, -0.10, z + 0.21)], "t_metal", None)
        p.face([(-2.5, -0.10, z + 0.21), (2.5, -0.10, z + 0.21), (2.5, -0.05, z + 0.25), (-2.5, -0.05, z + 0.25)], "t_metal", None)
    for s in (-1, 1):
        a, b = sorted((s * 2.5, s * 2.78))
        p.box(a, -0.26, 0.0, b, 0.0, 5.0, col=0.62, bevel=0.012, skip="b")
        p.cyl((s * 2.95, -0.62, 0.0), (s * 2.95, -0.62, 1.1), 0.09, seg=10, mat="t_matte", col=YELLOW)
        for z in (0.35, 0.75):
            p.cyl((s * 2.95, -0.62, z), (s * 2.95, -0.62, z + 0.16), 0.094, seg=10, mat="t_matte", col=DARK, caps=False)
    p.box(-2.85, -0.62, 5.0, 2.85, 0.0, 5.62, col=0.72, bevel=0.03, skip="b")      # 셔터 상자
    p.box(-2.5, -0.13, 0.0, 2.5, -0.04, 0.14, col=DARK, skip="b")
    p.box(2.95, -0.09, 1.2, 3.2, 0.0, 1.6, mat="t_matte", col=GREY, skip="b")       # 조작반
    p.box(-0.35, -0.75, 5.7, 0.35, -0.45, 5.82, mat="t_metal", col=DARK)
    p.done()


def dock():                                                 # 트럭 도크: 쿠션 씰, 레벨러, 범퍼. 바닥에서 문턱까지 1.2 m
    p = Part("dock")
    p.box(-1.7, -0.02, 1.2, 1.7, 0.0, 4.6, mat="t_metal", col=WHITE, skip="b")
    for z in (1.9, 2.6, 3.3, 4.0):
        p.box(-1.7, -0.035, z - 0.02, 1.7, -0.02, z + 0.02, col=GREY, skip="b")
    p.box(-0.45, -0.03, 2.85, 0.45, -0.018, 3.15, mat="t_gloss", col=GLASS, skip="b")
    for s in (-1, 1):
        a, b = sorted((s * 1.35, s * 1.95))
        p.box(a, -0.65, 1.15, b, 0.0, 4.9, mat="t_matte", col=RUBBER, bevel=0.07, skip="b")
        c, d = sorted((s * 1.62, s * 1.68))
        p.box(c, -0.665, 1.3, d, -0.64, 4.3, mat="t_matte", col=YELLOW, skip="b")
        e, f = sorted((s * 0.75, s * 1.1))
        p.box(e, -0.24, 0.62, f, 0.0, 1.12, mat="t_matte", col=RUBBER, bevel=0.02, skip="b")
        p.cyl((s * 2.35, -1.2, 0.0), (s * 2.35, -1.2, 0.95), 0.085, seg=10, mat="t_matte", col=YELLOW)
    p.box(-1.95, -0.75, 4.35, 1.95, 0.0, 4.95, mat="t_matte", col=RUBBER, bevel=0.07, skip="b")
    p.box(-1.05, -0.18, 1.05, 1.05, 0.0, 1.2, mat="t_metal", col=DARK, skip="b")
    p.box(-2.2, -0.06, 0.0, 2.2, 0.0, 1.15, mat="g_hard", col="83837f", skip="b")
    p.done()


def door():                                                 # 출입문과 유리 차양, 벽등
    p = Part("door")
    p.box(-0.62, -0.08, 0.0, 0.62, 0.0, 2.25, col=DARK, skip="b")
    p.box(-0.52, -0.095, 0.02, 0.52, -0.08, 2.15, mat="t_matte", col=None, skip="b")
    p.box(0.12, -0.105, 1.25, 0.36, -0.095, 1.95, mat="t_gloss", col=GLASS, skip="b")
    p.box(-0.45, -0.16, 1.0, -0.3, -0.095, 1.04, col=GALV)
    p.box(-1.2, -1.25, 2.62, 1.2, 0.0, 2.72, col=0.7, bevel=0.015, skip="b")
    for x in (-1.0, 1.0):
        p.cyl((x, -1.1, 2.72), (x, -0.02, 3.35), 0.02, seg=5, col=GALV, caps=False)
    p.box(-0.9, -1.0, 0.0, 0.9, 0.0, 0.04, mat="g_hard", col="8b8a85", skip="bd")
    p.box(0.85, -0.2, 2.3, 1.05, 0.0, 2.5, mat="t_lit", col=WHITE, skip="b")
    p.done()


def louver():                                               # 급기 루버 2.4 x 1.6 m
    p = Part("louver")
    for i in range(9):
        z = 0.08 + i * 0.165
        p.face([(-1.12, -0.14, z), (1.12, -0.14, z), (1.12, -0.02, z + 0.12), (-1.12, -0.02, z + 0.12)], "t_metal", 0.8)
    p.face([(-1.15, -0.012, 0.03), (1.15, -0.012, 0.03), (1.15, -0.012, 1.57), (-1.15, -0.012, 1.57)], "t_matte", "0c0d0e")
    for a in ((-1.2, 0.0, 1.2, 0.08), (-1.2, 1.52, 1.2, 1.6), (-1.2, 0.08, -1.12, 1.52), (1.12, 0.08, 1.2, 1.52)):
        p.box(a[0], -0.17, a[1], a[2], 0.0, a[3], col=0.9, skip="b")
    p.done()


def downpipe():                                             # 홈통 1 m (z 로 늘려 쓴다)
    p = Part("downpipe")
    p.cyl((0, -0.13, 0), (0, -0.13, 1.0), 0.085, seg=8, col=None, caps=False)
    p.done()
    p = Part("hopper")                                      # 처마 아래 물받이통과 엘보
    p.box(-0.2, -0.36, 0.0, 0.2, 0.0, 0.42, col=None, bevel=0.02, skip="b")
    p.cyl((0, -0.18, -0.16), (0, -0.18, 0.0), 0.085, 0.17, seg=8, col=None, caps=False)
    p.done()


def rtu():                                                  # 옥상 공조기 7.2 x 2.6 x 2.4 m
    p = Part("rtu")
    for y in (-1.1, 1.1):
        p.box(-3.5, y - 0.1, 0.0, 3.5, y + 0.1, 0.35, col=DARK, skip="d")
    p.box(-3.6, -1.3, 0.35, 1.4, 1.3, 2.45, mat="t_metal", col=None, bevel=0.035)
    p.box(1.4, -1.3, 0.35, 3.6, 1.3, 2.15, mat="t_metal", col=0.92, bevel=0.035)
    for i in range(1, 5):                                   # 판 이음과 점검문
        for s in (-1, 1):
            a, b = sorted((s * 1.3, s * 1.318))
            p.box(-3.6 + i * 1.0 - 0.02, a, 0.45, -3.6 + i * 1.0 + 0.02, b, 2.35, col=0.55)
    for s in (-1, 1):
        for i in range(7):                                  # 응축기 코일 그릴
            z = 0.6 + i * 0.19
            a, b = s * 1.305, s * 1.36
            q = [(1.55, a, z), (3.45, a, z), (3.45, b, z + 0.11), (1.55, b, z + 0.11)]
            p.face(q if s < 0 else q[::-1], "t_metal", 0.42)
        for x in (-3.0, -1.0):
            a, b = sorted((s * 1.318, s * 1.35))
            p.box(x + 0.3, a, 1.2, x + 0.36, b, 1.4, col=DARK)
    for x in (2.0, 3.0):                                    # 응축기 팬
        p.cyl((x, 0, 2.15), (x, 0, 2.38), 0.46, 0.44, seg=16, col=GREY)
        p.cyl((x, 0, 2.381), (x, 0, 2.386), 0.38, seg=16, mat="t_matte", col="0d0e0f")
        for k in range(4):
            a = k * math.pi / 4
            c, s = math.cos(a) * 0.4, math.sin(a) * 0.4
            p.cyl((x - c, -s, 2.40), (x + c, s, 2.40), 0.012, seg=3, col=GALV, caps=False)
    p.box(-4.3, -0.75, 0.75, -3.6, 0.75, 1.9, col=0.85, bevel=0.03, skip="r")      # 외기 흡입 후드
    p.box(-5.6, -0.55, 0.35, -4.3, 0.55, 1.2, col=GALV, bevel=0.02, skip="r")
    p.box(-6.1, -0.55, 0.0, -5.6, 0.55, 1.2, col=GALV, bevel=0.02, skip="d")
    p.done()


def fan():                                                  # 지붕 환풍기 (버섯형)
    p = Part("fan")
    p.box(-0.65, -0.65, 0.0, 0.65, 0.65, 0.4, col=GALV, skip="d")
    p.cyl((0, 0, 0.4), (0, 0, 0.95), 0.52, seg=14, col=None, caps=False)
    p.cyl((0, 0, 0.82), (0, 0, 1.0), 0.95, 0.92, seg=14, col=None)
    p.cyl((0, 0, 1.0), (0, 0, 1.3), 0.92, 0.28, seg=14, col=None)
    p.done()
    p = Part("turbine")                                     # 무동력 환기 터빈
    p.cyl((0, 0, 0), (0, 0, 0.45), 0.42, 0.34, seg=12, col=GALV, caps=False)
    n = 16
    for i in range(n):
        a, b = 2 * math.pi * i / n, 2 * math.pi * (i + 0.75) / n
        prof = [(0.33, 0.45), (0.50, 0.68), (0.50, 0.90), (0.25, 1.12)]
        for (r0, z0), (r1, z1) in zip(prof[:-1], prof[1:]):
            p.face([(r0 * math.cos(a), r0 * math.sin(a), z0), (0.88 * r0 * math.cos(b), 0.88 * r0 * math.sin(b), z0),
                    (0.88 * r1 * math.cos(b), 0.88 * r1 * math.sin(b), z1), (r1 * math.cos(a), r1 * math.sin(a), z1)], "t_metal", GALV)
    p.cyl((0, 0, 0.45), (0, 0, 1.1), 0.24, 0.18, seg=8, col=DARK, caps=False)
    p.cyl((0, 0, 1.1), (0, 0, 1.17), 0.27, 0.08, seg=12, col=GALV)
    p.done()


def monitor():                                              # 용마루 환기창 한 칸 (길이 6 m, 폭 3.6 m, 용마루가 x 방향)
    p = Part("monitor")
    for s in (-1, 1):
        def q(x0, y0, z0, x1, y1, z1, mat, col, s=s):
            r = [(x0, s * y0, z0), (x1, s * y0, z0), (x1, s * y1, z1), (x0, s * y1, z1)]
            p.face(r if s < 0 else r[::-1], mat, col)
        q(-3, 1.5, -0.6, 3, 1.5, 0.35, "t_metal", None)
        for i in range(5):                                  # 갤러리 살
            z = 0.42 + i * 0.22
            q(-2.95, 1.62, z, 2.95, 1.47, z + 0.17, "t_metal", 0.85)
        q(-3, 1.44, 0.35, 3, 1.44, 1.55, "t_matte", "0e0f10")
        for x in (-3.0, 0.0):
            a, b = sorted((s * 1.42, s * 1.66))
            p.box(x - 0.05, a, 0.3, x + 0.05, b, 1.6, col=0.75)
        q(-3, 1.95, 1.50, 3, 1.95, 1.66, "t_metal", None)   # 처마 끝
        q(-3, 1.95, 1.66, 3, 0.0, 2.12, "t_metal", None)
        q(3, 1.95, 1.50, -3, 1.40, 1.55, "t_metal", 0.6)
    p.done()
    p = Part("monitor_end")                                 # 끝막이 (+X 쪽)
    p.face([(3, -1.5, -0.6), (3, 1.5, -0.6), (3, 1.5, 1.55), (3, -1.5, 1.55)], "t_metal", None)
    p.face([(3, -1.95, 1.50), (3, 1.95, 1.50), (3, 1.95, 1.66), (3, 0, 2.12), (3, -1.95, 1.66)], "t_metal", None)
    p.done()


def cage_ladder(p, x, y, z0, z1, col=YELLOW):
    for s in (-0.22, 0.22):
        p.box(x + s - 0.02, y - 0.02, z0, x + s + 0.02, y + 0.02, z1 + 0.9, mat="t_matte", col=col, skip="d")
    z = z0 + 0.3
    while z < z1:
        p.box(x - 0.22, y - 0.012, z - 0.012, x + 0.22, y + 0.012, z + 0.012, mat="t_matte", col=col, skip="lr")
        z += 0.4
    z = z0 + 2.4
    while z < z1 + 0.8:                                     # 등받이 고리
        ring = [(x + 0.36 * math.cos(a), y - 0.30 + 0.36 * math.sin(a) * 1.0, z) for a in np.linspace(math.radians(40), math.radians(-220), 7)]
        p.path(ring, 0.018, seg=3, mat="t_matte", col=col)
        z += 1.2


def dust():                                                 # 백필터 집진기 (8.0 x 3.4 x 9.5 m) 와 배기통
    p = Part("dust")
    for x in (-3.0, 0.0, 3.0):
        for y in (-1.35, 1.35):
            p.box(x - 0.13, y - 0.13, 0.0, x + 0.13, y + 0.13, 4.2, col=GREY, skip="du")
    for y in (-1.35, 1.35):
        for x in (-3.0, 0.0):
            p.cyl((x, y, 0.3), (x + 3.0, y, 2.6), 0.05, seg=4, col=GREY, caps=False)
            p.cyl((x + 3.0, y, 0.3), (x, y, 2.6), 0.05, seg=4, col=GREY, caps=False)
    for x in (-1.6, 1.6):                                   # 호퍼
        t = [(x - 1.6, -1.6, 4.2), (x + 1.6, -1.6, 4.2), (x + 1.6, 1.6, 4.2), (x - 1.6, 1.6, 4.2)]
        b = [(x - 0.22, -0.22, 1.7), (x + 0.22, -0.22, 1.7), (x + 0.22, 0.22, 1.7), (x - 0.22, 0.22, 1.7)]
        for i in range(4):
            j = (i + 1) % 4
            p.face([b[i], b[j], t[j], t[i]], "t_metal", 0.9)
        p.cyl((x, 0, 1.2), (x, 0, 1.7), 0.24, seg=8, col=DARK)
    p.box(-3.3, -1.65, 4.2, 3.3, 1.65, 8.4, col=None, bevel=0.04)
    for i in range(1, 6):                                   # 보강재
        x = -3.3 + i * 1.1
        for s in (-1, 1):
            a, b = sorted((s * 1.65, s * 1.75))
            p.box(x - 0.05, a, 4.25, x + 0.05, b, 8.35, col=0.8)
    p.box(-3.3, -0.9, 8.4, 3.3, 0.9, 9.0, col=0.92, bevel=0.03, skip="d")
    p.box(-3.4, -2.55, 6.1, 3.4, -1.75, 6.18, col=GREY)     # 점검 발판과 난간
    for x in np.linspace(-3.35, 3.35, 5):
        p.box(x - 0.025, -2.55, 6.18, x + 0.025, -2.50, 7.25, mat="t_matte", col=YELLOW)
    for z in (6.7, 7.22):
        p.box(-3.4, -2.55, z, 3.4, -2.51, z + 0.04, mat="t_matte", col=YELLOW)
    cage_ladder(p, 2.7, -2.62, 0.0, 6.2)
    p.path([(3.3, 0, 5.2), (4.6, 0, 5.2), (4.6, 0, 1.6)], 0.55, seg=12, col=GALV)      # 송풍기로 내려오는 덕트
    p.box(4.0, -0.7, 0.0, 5.4, 0.7, 1.6, col=0.7, bevel=0.05, skip="d")
    p.cyl((6.1, 0, 0.0), (6.1, 0, 13.0), 0.55, seg=14, col=GALV)
    for z in (4.0, 8.0, 12.4):
        p.cyl((6.1, 0, z), (6.1, 0, z + 0.12), 0.62, seg=14, col=GREY)
    p.path([(5.4, 0, 0.9), (6.1, 0, 0.9)], 0.4, seg=10, col=GALV)
    p.done()


def stack():                                                # 배기 굴뚝 24 m
    p = Part("stack")
    p.box(-1.6, -1.6, 0.0, 1.6, 1.6, 0.6, mat="g_hard", col="8b8a85", skip="d")
    p.cyl((0, 0, 0.6), (0, 0, 24.0), 1.05, 0.85, seg=20, col=None, caps=False)
    p.cyl((0, 0, 23.0), (0, 0, 23.01), 0.85, seg=20, mat="t_matte", col="101112")
    for z in (20.4, 22.2):
        p.cyl((0, 0, z), (0, 0, z + 0.9), 0.90, 0.885, seg=20, mat="t_matte", col=RED, caps=False)
    for z in (6.0, 12.0, 18.0, 23.9):
        p.cyl((0, 0, z), (0, 0, z + 0.14), 1.07 - z * 0.006, seg=20, col=GREY)
    p.cyl((0, 0, 16.0), (0, 0, 16.08), 1.9, seg=16, col=GREY)
    ring = [(1.88 * math.cos(a), 1.88 * math.sin(a)) for a in np.linspace(0, 2 * math.pi, 17)]
    for z in (16.55, 17.1):
        p.path([(x, y, z) for x, y in ring], 0.022, seg=3, mat="t_matte", col=YELLOW)
    for x, y in ring[::2]:
        p.box(x - 0.02, y - 0.02, 16.08, x + 0.02, y + 0.02, 17.1, mat="t_matte", col=YELLOW)
    cage_ladder(p, 0.0, -1.22, 0.6, 15.6)
    p.done()


def stack_s():                                              # 지붕 배기통 6 m
    p = Part("stack_s")
    p.box(-0.9, -0.9, 0.0, 0.9, 0.9, 0.35, col=GALV, skip="d")
    p.cyl((0, 0, 0.35), (0, 0, 1.1), 0.75, 0.5, seg=12, col=None, caps=False)
    p.cyl((0, 0, 1.1), (0, 0, 5.4), 0.5, seg=12, col=None, caps=False)
    p.cyl((0, 0, 5.4), (0, 0, 6.0), 0.5, seg=12, mat="t_matte", col="55514b", caps=False)
    p.cyl((0, 0, 5.9), (0, 0, 5.91), 0.49, seg=12, mat="t_matte", col="0c0c0d")
    for z in (2.4, 4.2):
        p.cyl((0, 0, z), (0, 0, z + 0.1), 0.57, seg=12, col=GREY)
    for k in range(3):                                      # 당김줄
        a = 2 * math.pi * k / 3
        p.cyl((0.5 * math.cos(a), 0.5 * math.sin(a), 4.2), (1.9 * math.cos(a), 1.9 * math.sin(a), 0.05), 0.02, seg=3, col=GREY, caps=False)
    p.done()


def trailer():                                              # 세워 둔 윙바디 세미트레일러 10.2 x 2.5 x 3.9 m. 길이가 X
    p = Part("trailer")
    p.box(-5.1, -1.25, 1.25, 5.1, 1.25, 3.85, mat="t_gloss", col=None, bevel=0.05)          # 짐칸 (놓을 때 색을 준다)
    for s in (-1, 1):                                       # 날개 문의 이음매와 아래 문짝
        for z in (2.35, 3.62):
            y = s * 1.252
            p.box(-5.0, min(y, y + s * 0.02), z, 5.0, max(y, y + s * 0.02), z + 0.05, col=GALV)
        for i in range(5):
            x = -5.0 + i * 2.5
            y = s * 1.252
            p.box(x - 0.03, min(y, y + s * 0.02), 1.28, x + 0.03, max(y, y + s * 0.02), 2.35, col=GALV)
        p.box(-1.2, s * 1.18 - 0.02, 0.45, 2.6, s * 1.18 + 0.02, 1.0, col=GALV)             # 옆 보호대
        p.box(-5.0, s * 0.55 - 0.06, 0.85, 5.0, s * 0.55 + 0.06, 1.25, col=DARK)            # 차대
        p.box(3.0, s * 0.75 - 0.06, 0.0, 3.14, s * 0.75 + 0.06, 1.1, col=GREY)              # 받침 다리
        p.box(2.9, s * 0.75 - 0.15, 0.0, 3.24, s * 0.75 + 0.15, 0.05, col=GREY)
        for x in (-4.1, -2.8):
            p.cyl((x, s * 0.75, 0.5), (x, s * 1.22, 0.5), 0.5, seg=16, mat="t_matte", col=RUBBER)
            p.cyl((x, s * 1.0, 0.5), (x, s * 1.23, 0.5), 0.27, seg=12, col=GALV)
        p.box(-5.14, s * 1.0 - 0.14, 0.95, -5.08, s * 1.0 + 0.14, 1.1, mat="t_gloss", col=RED)
    p.box(-5.12, -1.2, 0.5, -5.02, 1.2, 0.62, col=YELLOW)                                   # 뒤 범퍼
    p.box(-5.13, -0.02, 1.35, -5.09, 0.02, 3.75, col=GREY)
    p.done()


def silo():                                                 # 원료 사일로 (지름 3.6, 높이 11 m)
    p = Part("silo")
    for k in range(4):
        a = math.pi / 4 + k * math.pi / 2
        p.cyl((1.5 * math.cos(a), 1.5 * math.sin(a), 0), (1.5 * math.cos(a), 1.5 * math.sin(a), 3.6), 0.13, seg=6, col=GREY, caps=False)
    p.cyl((0, 0, 1.3), (0, 0, 3.4), 0.25, 1.8, seg=20, col=None, caps=False)
    p.cyl((0, 0, 3.4), (0, 0, 10.4), 1.8, seg=20, col=None, caps=False)
    p.cyl((0, 0, 10.4), (0, 0, 11.0), 1.8, 0.5, seg=20, col=None)
    for z in (3.4, 5.7, 8.0, 10.3):
        p.cyl((0, 0, z), (0, 0, z + 0.09), 1.84, seg=20, col=0.75)
    ring = [(1.75 * math.cos(a), 1.75 * math.sin(a), 11.35) for a in np.linspace(0, 2 * math.pi, 13)]
    p.path(ring, 0.022, seg=3, mat="t_matte", col=YELLOW)
    for x, y, z in ring[::2]:
        p.box(x - 0.02, y - 0.02, 10.4, x + 0.02, y + 0.02, z, mat="t_matte", col=YELLOW)
    cage_ladder(p, 0.0, -1.98, 0.0, 10.4)
    p.path([(0.9, -1.6, 0.6), (0.9, -1.95, 0.9), (0.9, -1.95, 10.6), (0.4, -0.4, 11.3)], 0.07, seg=6, col=GALV)
    p.done()


def rack():                                                 # 배관 랙 한 칸 (x 로 6 m, 폭 3 m, 높이 6.4 m). 배관은 다음 칸으로 이어진다
    p = Part("rack")
    for y in (-1.4, 1.4):                                   # H 형강 기둥
        for s in (-1, 1):
            a, b = sorted((y + s * 0.13, y + s * 0.15))
            p.box(-0.15, a, 0.0, 0.15, b, 6.4, col=None, skip="d")
        p.box(-0.01, y - 0.13, 0.0, 0.01, y + 0.13, 6.4, col=None, skip="du")
        p.box(-0.32, y - 0.32, 0.0, 0.32, y + 0.32, 0.25, mat="g_hard", col="8b8a85", skip="d")
        p.box(-0.1, y - 0.1, 6.15, 6.1, y + 0.1, 6.35, col=None, skip="lr")
    for z in (4.5, 5.6):
        p.box(-0.1, -1.6, z, 0.1, 1.6, z + 0.2, col=None)
    p.cyl((0, -1.4, 0.3), (0, 1.4, 4.4), 0.05, seg=4, col=None, caps=False)
    for y, r, c, m in ((-1.05, 0.21, GALV, "t_metal"), (-0.5, 0.14, "3f7d4e", "t_gloss"), (-0.12, 0.10, "2f62a0", "t_gloss"), (0.3, 0.16, "c8ccce", "t_metal"),
                       (0.8, 0.24, "d9dcdc", "t_metal"), (1.2, 0.07, "d19a1c", "t_gloss")):
        p.cyl((0, y, 4.7 + r), (6.0, y, 4.7 + r), r, seg=10, mat=m, col=c, caps=False)
        if r > 0.15:                                        # 플랜지
            p.cyl((3.0, y, 4.7 + r), (3.12, y, 4.7 + r), r * 1.35, seg=10, col=GREY)
    for y0, y1 in ((-1.15, -0.45), (0.25, 1.05)):           # 케이블 트레이
        p.box(0, y0, 5.8, 6.0, y1, 5.84, col=GALV, skip="lr")
        for y in (y0, y1):
            p.box(0, y - 0.015, 5.8, 6.0, y + 0.015, 5.95, col=GALV, skip="lrd")
        p.box(0, y0 + 0.08, 5.84, 6.0, y1 - 0.15, 5.90, mat="t_matte", col="1c1d1f", skip="lrd")
    p.done()


def small():
    p = Part("bollard")
    p.cyl((0, 0, 0), (0, 0, 1.0), 0.09, seg=10, mat="t_matte", col=YELLOW)
    for z in (0.3, 0.65):
        p.cyl((0, 0, z), (0, 0, z + 0.16), 0.094, seg=10, mat="t_matte", col=DARK, caps=False)
    p.done()
    p = Part("hydrant")
    p.cyl((0, 0, 0), (0, 0, 0.62), 0.11, seg=10, mat="t_gloss", col=RED)
    p.cyl((0, 0, 0.62), (0, 0, 0.78), 0.14, 0.05, seg=10, mat="t_gloss", col=RED)
    p.cyl((-0.22, 0, 0.45), (0.22, 0, 0.45), 0.055, seg=8, mat="t_gloss", col=RED)
    p.box(0.45, -0.18, 0.0, 1.05, 0.18, 1.0, mat="t_gloss", col=RED, bevel=0.02, skip="d")
    p.done()
    p = Part("manhole")
    p.cyl((0, 0, 0.0), (0, 0, 0.012), 0.42, seg=18, mat="t_matte", col="3a3b3c")
    p.cyl((0, 0, 0.012), (0, 0, 0.018), 0.33, seg=18, mat="t_metal", col="55585a")
    p.done()
    p = Part("drain")                                       # 빗물받이 0.5 x 1.0
    p.box(-0.5, -0.25, 0.0, 0.5, 0.25, 0.012, mat="t_matte", col="17181a", skip="d")
    for i in range(12):
        x = -0.46 + i * 0.0836
        p.box(x - 0.012, -0.22, 0.012, x + 0.012, 0.22, 0.026, mat="t_metal", col="6a6d70", skip="d")
    p.done()
    p = Part("grate")                                       # 트렌치 덮개 1 m
    p.box(0, -0.2, 0.0, 1.0, 0.2, 0.012, mat="t_matte", col="17181a", skip="dlr")
    for i in range(10):
        p.box(i * 0.1 + 0.03, -0.18, 0.012, i * 0.1 + 0.06, 0.18, 0.024, mat="t_metal", col="6a6d70", skip="dlr")
    p.done()
    p = Part("floodlight")                                  # 구내 투광등 12 m
    p.box(-0.35, -0.35, 0.0, 0.35, 0.35, 0.5, mat="g_hard", col="8b8a85", skip="d")
    p.cyl((0, 0, 0.5), (0, 0, 12.0), 0.13, 0.07, seg=8, col=GALV, caps=False)
    p.box(-0.9, -0.05, 11.85, 0.9, 0.05, 11.95, col=GALV)
    for x in (-0.75, 0.0, 0.75):
        p.box(x - 0.24, -0.22, 11.95, x + 0.24, 0.16, 12.2, col=DARK, bevel=0.02)
        p.box(x - 0.2, -0.235, 11.98, x + 0.2, -0.22, 12.17, mat="t_lit", col=WHITE, skip="b")
    p.done()
    p = Part("booth")                                       # 경비실 4.2 x 2.6
    p.box(-2.1, -1.3, 0.0, 2.1, 1.3, 0.15, mat="g_hard", col="8b8a85", skip="d")
    p.box(-2.0, -1.2, 0.15, 2.0, 1.2, 1.0, mat="b_iso", col=WHITE, skip="d")
    p.box(-1.95, -1.15, 1.0, 1.95, 1.15, 2.35, mat="t_gloss", col=GLASS, skip="ud")
    for x in (-1.97, -0.66, 0.66, 1.97):
        for y in (-1.17, 1.17):
            p.box(x - 0.04, y - 0.04, 1.0, x + 0.04, y + 0.04, 2.35, col=DARK, skip="ud")
    p.box(-2.5, -1.7, 2.35, 2.5, 1.7, 2.65, mat="t_metal", col=None, bevel=0.03)
    p.done()
    p = Part("container")                                   # 20 ft 컨테이너
    n = 20
    for s in (-1, 1):
        prev = None
        for i in range(n * 2 + 1):                          # 골이 진 옆판
            x, y = -3.03 + 6.06 * i / (2 * n), s * (1.219 - (0.035 if (i // 2) % 2 else 0.0))
            if prev:
                q = [(prev[0], prev[1], 0.15), (x, y, 0.15), (x, y, 2.5), (prev[0], prev[1], 2.5)]
                p.face(q if s < 0 else q[::-1], "t_matte", None)
            prev = (x, y)
        for z0, z1 in ((0.0, 0.16), (2.48, 2.59)):
            a, b = sorted((s * 1.12, s * 1.219))
            p.box(-3.03, a, z0, 3.03, b, z1, mat="t_matte", col=0.8)
    p.box(-3.03, -1.2, 2.5, 3.03, 1.2, 2.56, mat="t_matte", col=0.95, skip="d")
    for x in (-3.03, 3.0):
        p.box(x, -1.2, 0.14, x + 0.03, 1.2, 2.5, mat="t_matte", col=0.9)
    for y in (-0.8, -0.35, 0.35, 0.8):
        p.cyl((3.07, y, 0.2), (3.07, y, 2.45), 0.022, seg=5, col=GALV, caps=False)
    p.done()


for f in (window, shutter, dock, door, louver, downpipe, rtu, fan, monitor, dust, stack, stack_s, trailer, silo, rack, small):
    f()

out, report = {}, []
for ob in sorted(KIT.objects, key=lambda o: o.name):
    me = ob.data
    me.calc_loop_triangles()
    n = np.zeros(len(me.loops) * 3, np.float32)
    me.corner_normals.foreach_get("vector", n)
    vi = np.zeros(len(me.loops), np.int32)
    me.loops.foreach_get("vertex_index", vi)
    co = np.zeros(len(me.vertices) * 3, np.float32)
    me.vertices.foreach_get("co", co)
    c = np.zeros(len(me.loops) * 4, np.float32)
    me.color_attributes["paint"].data.foreach_get("color", c)
    v = np.c_[co.reshape(-1, 3)[vi], n.reshape(-1, 3), c.reshape(-1, 4)[:, :3]].round(5)
    u, inv = np.unique(v, axis=0, return_inverse=True)
    tri = inv.reshape(-1)[np.array([t.loops[:] for t in me.loop_triangles])]
    mat = np.array([[m.name for m in me.materials][t.material_index] for t in me.loop_triangles])
    for k, a in (("v", u[:, :3]), ("n", u[:, 3:6]), ("col", u[:, 6:]), ("tri", tri.astype(np.int32)), ("mat", mat)):
        out[f"{ob.name}.{k}"] = a
    report.append((ob.name, len(tri)))
os.makedirs(OUT, exist_ok=True)
np.savez_compressed(os.path.join(OUT, "plant_kit.npz"), **out)
print(report)
