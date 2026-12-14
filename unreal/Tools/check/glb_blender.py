"""Blender 임포터로 GLB 를 모두 열어 본다. 삼각형 수와 크기가 만든 값과 같은지 확인한다.

    python Tools/check/glb_blender.py expect          # 기대값을 Intermediate/glb_expect.json 에 쓴다
    blender -b -P Tools/check/glb_blender.py           # Blender 안에서 검사
"""
import json
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.abspath(os.path.join(HERE, "..", ".."))
EXPECT = os.path.join(ROOT, "Intermediate", "glb_expect.json")
GLB = os.path.join(ROOT, "SourceArt", "Models")


def write_expect():
    sys.path.insert(0, HERE)
    import scene as S
    _, assets = S.load()
    out = {}
    for a in assets.values():
        d = a.describe()
        for p, pd in zip(a.parts, d["parts"]):
            if len(p.mesh.tri):
                v = p.mesh.v
                out[pd["mesh"]] = dict(tris=int(len(p.mesh.tri)), lo=[float(x) for x in v.min(axis=0)],
                                       hi=[float(x) for x in v.max(axis=0)], mats=sorted(set(p.mesh.mat)))
    with open(EXPECT, "w", encoding="utf-8") as f:
        json.dump(out, f)
    print(len(out), "개")


def check():
    import bpy
    expect = json.load(open(EXPECT, encoding="utf-8"))
    bad = []
    files = sorted(f for f in os.listdir(GLB) if f.endswith(".glb"))
    for fn in files:
        name = fn[:-4]
        bpy.ops.wm.read_factory_settings(use_empty=True)
        try:
            bpy.ops.import_scene.gltf(filepath=os.path.join(GLB, fn))
        except Exception as e:                             # 임포터가 거부한 파일
            bad.append(f"{name}: 임포트 실패 {e}")
            continue
        tris, lo, hi, mats = 0, [1e9] * 3, [-1e9] * 3, set()
        for ob in bpy.data.objects:
            if ob.type != "MESH":
                continue
            me = ob.data
            me.calc_loop_triangles()
            tris += len(me.loop_triangles)
            mats |= {m.name.split(".")[0] for m in me.materials if m}
            for v in me.vertices:
                w = ob.matrix_world @ v.co
                for k in range(3):
                    lo[k], hi[k] = min(lo[k], w[k]), max(hi[k], w[k])
        e = expect.get(name)
        if e is None:
            bad.append(f"{name}: 기대값 없음")
        elif tris != e["tris"]:
            bad.append(f"{name}: 삼각형 {tris} != {e['tris']}")
        elif max(abs(a - b) for a, b in zip(lo + hi, e["lo"] + e["hi"])) > 2e-3:
            bad.append(f"{name}: 크기 {lo} {hi} != {e['lo']} {e['hi']}")
        elif mats != set(e["mats"]):
            bad.append(f"{name}: 재질 {sorted(mats)} != {e['mats']}")
    missing = sorted(set(expect) - {f[:-4] for f in files})
    bad += [f"{m}: 파일 없음" for m in missing]
    print(f"GLB {len(files)}개 검사, 문제 {len(bad)}건")
    for b in bad[:60]:
        print("  ", b)


if __name__ == "__main__":
    if "expect" in sys.argv:
        write_expect()
    else:
        check()
