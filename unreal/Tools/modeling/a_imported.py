"""밖에서 구해 온 차량 모델. import_cars.py 가 바꿔 둔 SourceArt/Imported/<이름>.npz 를 읽어 야적장용 에셋으로 만든다.

에셋 이름은 <이름>_yard 이고, 어느 공장 차가 어느 에셋을 쓰는지는 Tools/layout/yard.py 의 FACTORIES 가 정한다.
출처와 라이선스는 docs/vehicle-models.md 에 있다.
"""
import json
import os

import numpy as np

import mesh as M
from asset import Asset

HERE = os.path.dirname(os.path.abspath(__file__))
SRC = os.path.abspath(os.path.join(HERE, "..", "..", "SourceArt", "Imported"))
NAMES = ["ioniq5", "gv80", "tucson", "palisade", "g80"]


def load(name):
    d = np.load(os.path.join(SRC, name + ".npz"))
    m = M.Mesh()
    m.v, m.n, m.tri = d["v"].astype(float), d["n"].astype(float), d["tri"].astype(int)
    m.uv = M._box_uv(m.v, m.n)
    mats = [str(x) for x in d["mats"]]
    m.mat = [mats[i] for i in d["mat"]]
    if len(d["col"]):
        m.col = d["col"].astype(float)
    return m, json.loads(str(d["meta"]))


def yard_car(name):
    m, meta = load(name)
    a = Asset(name + "_yard", kind="vehicle",
              dims={k: round(meta[k], 4) for k in ("length", "width", "height", "wheelbase", "nose", "tail")})
    p = a.part()
    p.add(m, hull=False)
    # 충돌체는 GV90 과 같이 상자 둘: 허리 아래 몸통과 그 위 실내. 사이드미러는 밖으로 조금 나온다
    mid = (meta["nose"] + meta["tail"]) / 2
    belt = 0.62 * meta["height"]
    p.hull_box(meta["length"], meta["width"], belt - 0.28, at=(mid, 0, (belt + 0.28) / 2))
    x0, x1, w = meta["cabin"]
    p.hull_box(x1 - x0, min(w, meta["width"]) - 0.2, meta["height"] - belt, at=((x0 + x1) / 2, 0, (meta["height"] + belt) / 2))
    return a


_CACHE = []


def assets():
    if not _CACHE:
        _CACHE.extend(yard_car(n) for n in NAMES if os.path.exists(os.path.join(SRC, n + ".npz")))
    return _CACHE
