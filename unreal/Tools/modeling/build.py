"""모델을 만들어 GLB 와 assets.json, 미리보기를 내보낸다.

    python Tools/modeling/build.py [에셋 이름 일부 ...] [--module a_site]

--module 을 주면 그 모듈만 불러 만든다. 이름 일부와 같이 쓴다 (쉼표로 여러 개).
"""
import importlib
import json
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.abspath(os.path.join(HERE, "..", ".."))
sys.path.insert(0, HERE)
sys.path.insert(0, os.path.join(HERE, "..", "layout"))

import gltf
import render

MODULES = ["a_robots", "a_tools", "a_vehicle", "a_carriers", "a_fixtures", "a_props", "a_building", "a_site", "a_people", "a_logistics", "a_imported"]
OUT_GLB = os.path.join(ROOT, "SourceArt", "Models")
OUT_PREVIEW = os.path.join(ROOT, "..", "docs", "previews")
OUT_JSON = os.path.join(ROOT, "Content", "Data", "assets.json")


def collect(filters=(), modules=None):
    assets = []
    for name in modules or MODULES:
        for a in importlib.import_module(name).assets():
            if not filters or any(f in a.name for f in filters):
                assets.append(a)
    return assets


def main():
    argv, modules = sys.argv[1:], None
    if "--module" in argv:
        i = argv.index("--module")
        modules = argv[i + 1].split(",")
        del argv[i:i + 2]
    filters = [a for a in argv if not a.startswith("-")]
    if modules and not filters:
        sys.exit("--module 은 에셋 이름과 같이 써야 한다 (전체를 다시 쓰면 나머지 모델이 지워진다)")
    preview = "--no-preview" not in sys.argv
    os.makedirs(OUT_GLB, exist_ok=True)
    os.makedirs(OUT_PREVIEW, exist_ok=True)
    assets = collect(filters, modules)
    table = {}
    if filters and os.path.exists(OUT_JSON):
        table = json.load(open(OUT_JSON, encoding="utf-8"))
    for a in assets:
        d = a.describe()
        for p, pd in zip(a.parts, d["parts"]):
            if len(p.mesh.tri):
                gltf.write_glb(os.path.join(OUT_GLB, pd["mesh"] + ".glb"), p.mesh, pd["mesh"])
        table[a.name] = d
        if preview:
            render.turntable(a, os.path.join(OUT_PREVIEW, a.name + ".png"))
        tris = sum(len(p.mesh.tri) for p in a.parts)
        size = [round(float(h - l), 2) for l, h in zip(*a.bounds())]
        print(f"{a.name:28s} 파트 {len(a.parts):2d}  삼각형 {tris:6d}  크기 {size}")
    with open(OUT_JSON, "w", encoding="utf-8") as f:
        json.dump(table, f, ensure_ascii=False, separators=(",", ":"))
    if not filters:                                        # 이름이 바뀌어 남은 파일은 지운다
        keep = {pd["mesh"] + ".glb" for d in table.values() for pd in d["parts"]}
        for fn in os.listdir(OUT_GLB):
            if fn.endswith(".glb") and fn not in keep:
                os.remove(os.path.join(OUT_GLB, fn))
        for fn in os.listdir(OUT_PREVIEW):
            if fn.endswith(".png") and fn[:-4] not in table:
                os.remove(os.path.join(OUT_PREVIEW, fn))
    import pickle                                          # 검사와 미리보기에서 다시 쓰는 캐시
    cache = os.path.join(ROOT, "Intermediate", "modeling")
    os.makedirs(cache, exist_ok=True)
    path = os.path.join(cache, "assets.pkl")
    cached = {}
    if filters and os.path.exists(path):                   # 일부만 다시 만들 때도 캐시가 낡지 않게 갈아 끼운다
        with open(path, "rb") as f:
            cached = pickle.load(f)
    cached.update({a.name: a for a in assets})
    with open(path, "wb") as f:
        pickle.dump(cached, f)


if __name__ == "__main__":
    main()
