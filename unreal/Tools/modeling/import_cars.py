"""밖에서 구한 차량 GLB 를 야적장용 모델로 바꾼다.

    python Tools/modeling/import_cars.py <원본 폴더> [차 이름 ...]

원본은 저장소에 두지 않는다(출처와 라이선스는 docs/vehicle-models.md). 결과는 SourceArt/Imported/<이름>.npz 이고
a_imported.py 가 읽어 <이름>_yard 에셋으로 만든다. 하는 일:
  - 앞이 +X, 위가 +Z, 원점이 두 축의 가운데 바닥이 되게 옮긴다 (GV90 과 같은 기준)
  - 재질을 우리 팔레트 이름으로 바꾼다. 도장 면은 car_paint 라서 차마다 색을 바꿀 수 있다
  - 밖에서 보이지 않는 면(실내, 겹친 안쪽 면)을 버리고 삼각형 수를 줄인다
"""
import ctypes
import io
import json
import os
import re
import struct
import sys

import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.abspath(os.path.join(HERE, "..", ".."))
sys.path.insert(0, HERE)

import materials
import mesh as M
import native

OUT = os.path.join(ROOT, "SourceArt", "Imported")

# 차마다: 원본 파일, 앞이 -Z 인지, 도장 재질 이름, 재질 이름을 직접 정해 줄 것, 줄인 뒤의 삼각형 수
CARS = {
    "ioniq5": dict(file="ioniq_5.glb", paint=["M_Gravity_Gold_Matte"], atlas=["M_Ioniq"], target=0),
    "gv80": dict(file="gv80.glb", paint=["body"], target=150000),
    "tucson": dict(file="tucson.glb", paint=["CarPaint_AO_1", "door_paint"], target=150000,
                   mats={"rubber_doord": "car_trim"}),
    "palisade": dict(file="palisade.glb", flip=True, paint=["material-DDP4J"], target=150000),
    # G80 은 재질 이름이 내용과 맞지 않아 자리와 색을 보고 정했다 (차체, 유리와 지붕, 휠, 캘리퍼, 디스크, 전조등)
    "g80": dict(file="g80.glb", paint=["rockit3d_material_glass_painted_ral5"], target=150000,
                mats={"rockit3d_material_glass_painted_ral1": "car_gloss_black", "rouge": "car_satin", "M07_Charcoal_Gleam": "car_satin",
                      "rockit3d_material_metal_rough_high_ral1": "brake_disc", "rockit3d_material_glass_painted_ral2": "lamp_white"}),
}

_CT = {5120: np.int8, 5121: np.uint8, 5122: np.int16, 5123: np.uint16, 5125: np.uint32, 5126: np.float32}
_NC = {"SCALAR": 1, "VEC2": 2, "VEC3": 3, "VEC4": 4, "MAT4": 16}


class Glb:
    def __init__(self, path):
        with open(path, "rb") as f:
            magic, _, _ = struct.unpack("<4sII", f.read(12))
            if magic != b"glTF":
                raise ValueError(f"GLB 가 아닙니다: {path}")
            n, _ = struct.unpack("<II", f.read(8))
            self.js = json.loads(f.read(n))
            n, _ = struct.unpack("<II", f.read(8))
            self.bin = f.read(n)

    def view(self, i):
        bv = self.js["bufferViews"][i]
        off = bv.get("byteOffset", 0)
        return self.bin[off:off + bv["byteLength"]], bv.get("byteStride", 0)

    def accessor(self, i):
        a = self.js["accessors"][i]
        raw, stride = self.view(a["bufferView"])
        dt, n = np.dtype(_CT[a["componentType"]]), _NC[a["type"]]
        off, size = a.get("byteOffset", 0), dt.itemsize * n
        if stride in (0, size):
            arr = np.frombuffer(raw, dt, a["count"] * n, off).reshape(a["count"], n)
        else:
            rows = np.frombuffer(raw, np.uint8, offset=off)
            rows = np.lib.stride_tricks.as_strided(rows, (a["count"], size), (stride, 1))
            arr = np.ascontiguousarray(rows).view(dt).reshape(a["count"], n)
        if a.get("normalized") and dt.kind in "ui":
            return arr.astype(np.float64) / np.iinfo(dt).max
        return arr

    def image(self, tex):
        from PIL import Image
        src = self.js["images"][self.js["textures"][tex]["source"]]
        return Image.open(io.BytesIO(self.view(src["bufferView"])[0])).convert("RGBA")


def _node_matrix(n):
    if "matrix" in n:
        return np.array(n["matrix"], float).reshape(4, 4).T
    x, y, z, w = n.get("rotation", [0, 0, 0, 1])
    r = np.array([[1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w)],
                  [2 * (x * y + z * w), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w)],
                  [2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y)]])
    m = np.eye(4)
    m[:3, :3] = r * np.array(n.get("scale", [1, 1, 1]), float)
    m[:3, 3] = n.get("translation", [0, 0, 0])
    return m


def load_parts(glb, flip):
    """노드마다 놓인 메시를 우리 좌표로 옮겨 모은다. 돌려주는 것: [(v, uv, tri, 재질 번호, 노드 경로)]"""
    js = glb.js
    # glTF (오른쪽 X?, 위 Y, 앞 Z) -> 우리 (앞 X, 왼쪽 Y, 위 Z). 앞이 -Z 인 모델은 반 바퀴 돌린다
    s = -1.0 if flip else 1.0
    to_ours = np.array([[0, 0, s], [s, 0, 0], [0, 1, 0]], float)
    parts = []

    def walk(i, m, path):
        node = js["nodes"][i]
        m = m @ _node_matrix(node)
        path = path + "/" + str(node.get("name", ""))
        if "mesh" in node:
            for p in js["meshes"][node["mesh"]]["primitives"]:
                if p.get("mode", 4) != 4:
                    continue
                v = glb.accessor(p["attributes"]["POSITION"]).astype(float)
                v = (v @ m[:3, :3].T + m[:3, 3]) @ to_ours.T
                uv = glb.accessor(p["attributes"]["TEXCOORD_0"]).astype(float) if "TEXCOORD_0" in p["attributes"] \
                    else np.zeros((len(v), 2))
                tri = glb.accessor(p["indices"]).astype(np.int64).reshape(-1, 3) if "indices" in p \
                    else np.arange(len(v)).reshape(-1, 3)
                if np.linalg.det(m[:3, :3]) < 0:
                    tri = tri[:, ::-1]
                parts.append([v, uv, tri, p.get("material", -1), path])
        for c in node.get("children", []):
            walk(c, m, path)

    for r in js["scenes"][js.get("scene", 0)]["nodes"]:
        walk(r, np.eye(4), "")
    return parts


def material_info(glb):
    """재질마다 이름, 색(선형), 금속성, 거칠기, 반투명 여부, 발광 여부. 색이 텍스처뿐이면 텍스처의 평균색."""
    out = []
    for m in glb.js.get("materials", []):
        pbr = m.get("pbrMetallicRoughness", {})
        rgba = list(pbr.get("baseColorFactor", [1, 1, 1, 1]))
        tex = pbr.get("baseColorTexture", {}).get("index")
        if tex is not None:
            px = np.asarray(glb.image(tex), float) / 255.0
            lin = np.where(px[..., :3] <= 0.04045, px[..., :3] / 12.92, ((px[..., :3] + 0.055) / 1.055) ** 2.4)
            mean = lin.reshape(-1, 3).mean(axis=0)
            rgba = [rgba[0] * mean[0], rgba[1] * mean[1], rgba[2] * mean[2], rgba[3]]
        out.append(dict(name=m.get("name", ""), rgba=rgba, metal=pbr.get("metallicFactor", 1.0),
                        rough=pbr.get("roughnessFactor", 1.0), blend=m.get("alphaMode", "OPAQUE") == "BLEND",
                        emissive=any(c > 0 for c in m.get("emissiveFactor", [0, 0, 0])), tex=tex))
    return out


def classify(info, paint):
    """원본 재질 하나를 팔레트 이름으로. 반투명은 'glass' 로 돌려주고 유리창인지 등 덮개인지는 자리로 가린다."""
    name = info["name"]
    low = name.lower()
    r, g, b, _ = info["rgba"]
    lum = 0.2126 * r + 0.7152 * g + 0.0722 * b
    if name in paint:
        return "car_paint"
    if info["blend"]:
        return "glass"
    if re.search(r"tire|tyre|rubber", low):
        return "tire"
    if re.search(r"emiss|^lights$|r_lights", low) or info["emissive"]:
        return "lamp_white"
    if re.search(r"amber", low):
        return "lamp_amber"
    if r > 0.08 and r > 2.5 * max(g, b):
        return "lamp_red"
    if re.search(r"mirror|chrome", low):
        return "car_chrome"
    if re.search(r"rotor|brake|break|caliper|disc", low):
        return "brake_disc"
    if lum < 0.02:
        return "car_gloss_black" if info["rough"] < 0.3 else "car_trim"
    if lum < 0.12:
        return "car_clad"
    if lum < 0.45:
        return "car_satin"
    return "car_chrome" if info["metal"] > 0.5 else "plastic_white"


def _vis_lib():
    cache = os.environ.get("TITANIC_CACHE", os.path.join(ROOT, "Intermediate", "modeling"))
    lib = ctypes.CDLL(native.shared_lib(os.path.join(HERE, "vis.c"), os.path.join(cache, "vis.so"), ["visible"]))
    lib.visible.argtypes = [ctypes.c_void_p, ctypes.c_void_p, ctypes.c_int, ctypes.c_int, ctypes.c_void_p, ctypes.c_void_p]
    return lib


def seen(v, tri, views=240, size=2048):
    """삼각형마다 밖에서 앞면으로 보인 화소 수와 뒷면으로 보인 화소 수 (여러 방향에서 본 것을 더한 값)."""
    lib = _vis_lib()
    lo, hi = v.min(axis=0), v.max(axis=0)
    c, r = (lo + hi) / 2, np.linalg.norm(hi - lo) / 2 * 1.02
    tri32 = np.ascontiguousarray(tri, np.int32)
    front, back = np.zeros(len(tri), np.int32), np.zeros(len(tri), np.int32)
    for i in range(views):
        z = 1 - 2 * (i + 0.5) / views
        a = i * np.pi * (3 - np.sqrt(5))
        d = np.array([np.sqrt(1 - z * z) * np.cos(a), np.sqrt(1 - z * z) * np.sin(a), z])     # 눈이 있는 쪽
        up = np.array([0, 0, 1.0]) if abs(d[2]) < 0.95 else np.array([1.0, 0, 0])
        sx = np.cross(up, d)
        sx /= np.linalg.norm(sx)
        sy = np.cross(d, sx)
        p = v - c
        xyz = np.stack([(p @ sx / r + 1) * size / 2, (p @ sy / r + 1) * size / 2, -(p @ d)], axis=1)
        xyz = np.ascontiguousarray(xyz, np.float32)
        lib.visible(xyz.ctypes.data, tri32.ctypes.data, len(tri32), size, front.ctypes.data, back.ctypes.data)
    return front, back


def weld(v, tri, tol=1e-4):
    key = np.round(v / tol).astype(np.int64)
    _, first, inv = np.unique(key, axis=0, return_index=True, return_inverse=True)
    tri = inv.reshape(-1)[tri]
    ok = (tri[:, 0] != tri[:, 1]) & (tri[:, 1] != tri[:, 2]) & (tri[:, 0] != tri[:, 2])
    return v[first], tri[ok]


def simplify(v, tri, ratio):
    if ratio >= 0.98 or len(tri) < 200:
        return v, tri
    import fast_simplification
    pv, pt = fast_simplification.simplify(v.astype(np.float32), tri.astype(np.int32), target_reduction=1.0 - ratio, agg=5)
    return pv.astype(float), pt.astype(np.int64)


def smooth_normals(v, tri, crease=38.0):
    """꺾인 각이 crease 도보다 작은 이웃 면끼리만 법선을 섞는다. 돌려주는 것: 새 정점, 법선, 삼각형, 새 정점의 원래 번호."""
    e1, e2 = v[tri[:, 1]] - v[tri[:, 0]], v[tri[:, 2]] - v[tri[:, 0]]
    fn = np.cross(e1, e2)                                   # 길이가 넓이의 두 배라서 넓이 가중이 된다
    area = np.linalg.norm(fn, axis=1)
    keep = area > 1e-12
    tri, fn, area = tri[keep], fn[keep], area[keep]
    unit = fn / area[:, None]
    corner_v = tri.reshape(-1)
    corner_f = np.repeat(np.arange(len(tri)), 3)
    order = np.argsort(corner_v, kind="stable")
    sv, sf = corner_v[order], corner_f[order]
    start = np.searchsorted(sv, np.arange(len(v)))
    deg = np.diff(np.append(start, len(sv)))
    acc = np.zeros((len(corner_v), 3))
    cos = np.cos(np.radians(crease))
    d_of = deg[sv]                                          # 정렬된 모서리마다 그 정점의 면 수
    base = start[sv]
    for k in range(int(deg.max()) if len(deg) else 0):
        sel = np.nonzero(d_of > k)[0]
        other = sf[base[sel] + k]
        mine = sf[sel]
        ok = np.einsum("ij,ij->i", unit[mine], unit[other]) > cos
        np.add.at(acc, order[sel[ok]], fn[other[ok]])
    ln = np.linalg.norm(acc, axis=1, keepdims=True)
    n = np.where(ln > 1e-12, acc / np.where(ln > 1e-12, ln, 1.0), unit[corner_f])
    key = np.concatenate([corner_v[:, None], np.round(n * 50).astype(np.int64)], axis=1)
    _, first, inv = np.unique(key, axis=0, return_index=True, return_inverse=True)
    return v[corner_v[first]], n[first], inv.reshape(-1, 3), corner_v[first]


def subdivide(v, uv, tri, levels):
    """삼각형을 넷으로 쪼개기를 되풀이한다 (정점 색으로 텍스처를 옮길 때 촘촘하게 하려고)."""
    for _ in range(levels):
        a, b, c = tri[:, 0], tri[:, 1], tri[:, 2]
        n = len(v)
        k = len(tri)
        mid = lambda i, j: ((v[i] + v[j]) / 2, (uv[i] + uv[j]) / 2)
        ab, bc, ca = mid(a, b), mid(b, c), mid(c, a)
        v = np.vstack([v, ab[0], bc[0], ca[0]])
        uv = np.vstack([uv, ab[1], bc[1], ca[1]])
        iab, ibc, ica = n + np.arange(k), n + k + np.arange(k), n + 2 * k + np.arange(k)
        tri = np.vstack([np.stack([a, iab, ica], 1), np.stack([iab, b, ibc], 1), np.stack([ica, ibc, c], 1),
                         np.stack([iab, ibc, ica], 1)])
    return v, uv, tri


def convert(name, src_dir, log=print):
    spec = CARS[name]
    glb = Glb(os.path.join(src_dir, spec["file"]))
    infos = material_info(glb)
    parts = load_parts(glb, spec.get("flip", False))
    override = spec.get("mats", {})
    classes = [override.get(i["name"]) or classify(i, spec["paint"]) for i in infos]

    # 바퀴 자리로 원점을 잡는다: 타이어 재질이 놓인 곳의 앞뒤, 좌우 가운데와 바닥
    tire = np.vstack([p[0] for p in parts if p[3] >= 0 and classes[p[3]] == "tire"])
    front_x = tire[tire[:, 0] > tire[:, 0].mean(), 0]
    rear_x = tire[tire[:, 0] <= tire[:, 0].mean(), 0]
    axle_f, axle_r = (front_x.min() + front_x.max()) / 2, (rear_x.min() + rear_x.max()) / 2
    origin = np.array([(axle_f + axle_r) / 2, (tire[:, 1].min() + tire[:, 1].max()) / 2, tire[:, 2].min()])
    wheelbase = float(axle_f - axle_r)
    top = max(p[0][:, 2].max() for p in parts) - origin[2]

    # 반투명 재질은 자리와 크기로 가린다: 허리선 위의 큰 판은 유리창, 나머지는 등 덮개라서 버린다 (안의 등이 보이게)
    kept = []
    for v, uv, tri, mat, path in parts:
        v = v - origin
        cls = classes[mat] if mat >= 0 else "car_trim"
        atlas = mat >= 0 and infos[mat]["name"] in spec.get("atlas", [])
        if cls == "glass" and not atlas:
            lo, hi = v.min(axis=0), v.max(axis=0)
            window = (lo[2] + hi[2]) / 2 > 0.52 * top and np.linalg.norm(hi - lo) > 0.35
            if not window:
                continue
            cls = "car_glass"
        col = None
        if atlas:
            # 색을 텍스처 한 장에 모아 둔 재질: 잘게 쪼갠 뒤 정점마다 텍스처 색을 읽어 정점 색으로 옮긴다
            v, uv, tri = subdivide(v, uv, tri, 2)
            img = np.asarray(glb.image(infos[mat]["tex"]), float) / 255.0
            h, w = img.shape[:2]
            px = img[np.clip((uv[:, 1] % 1.0 * h).astype(int), 0, h - 1), np.clip((uv[:, 0] % 1.0 * w).astype(int), 0, w - 1)]
            col = np.where(px[:, :3] <= 0.04045, px[:, :3] / 12.92, ((px[:, :3] + 0.055) / 1.055) ** 2.4)
            cls = "t_gloss"
        kept.append([v, tri, cls, col])

    # 한 덩어리로 모아 밖에서 보이는 면만 남긴다
    off, vs, ts, cls_of, cols = 0, [], [], [], []
    for v, tri, cls, col in kept:
        vs.append(v)
        ts.append(tri + off)
        cls_of += [cls] * len(tri)
        cols.append(np.ones((len(v), 3)) if col is None else col)
        off += len(v)
    v, tri, col = np.vstack(vs), np.vstack(ts), np.vstack(cols)
    cls_of = np.asarray(cls_of)
    front, back = seen(v, tri)
    vis = (front + back) > 0
    flip = vis & (back > 2 * front)                         # 거의 뒷면으로만 보이는 면은 뒤집는다
    both = vis & ~flip & (back > 0.25 * front) & (back > 8)  # 양쪽에서 다 보이는 얇은 판은 뒷면을 하나 더 둔다
    tri[flip] = tri[flip][:, ::-1]
    extra = tri[both][:, ::-1]
    tri = np.vstack([tri[vis], extra])
    cls_of = np.concatenate([cls_of[vis], cls_of[both]])
    log(f"  원본 삼각형 {len(vis)}  보이는 것 {int(vis.sum())}  뒤집음 {int(flip.sum())}  양면 {int(both.sum())}")

    # 재질별로 붙이고 줄인 뒤 법선을 다시 만든다
    target = spec.get("target", 0)
    ratio = min(1.0, target / len(tri)) if target else 1.0
    out = M.Mesh()
    has_col = False
    for cls in sorted(set(cls_of)):
        t = tri[cls_of == cls]
        used, inv = np.unique(t.reshape(-1), return_inverse=True)
        pv, pt, pc = v[used], inv.reshape(-1, 3), col[used]
        tinted = cls == "t_gloss"
        if tinted:                                          # 정점 색이 있는 면은 줄이지 않고, 자리와 색이 같은 정점만 붙인다
            key = np.concatenate([np.round(pv / 1e-4), np.round(pc * 64)], axis=1).astype(np.int64)
            _, first, inv = np.unique(key, axis=0, return_index=True, return_inverse=True)
            m = M.Mesh()
            m.v, m.n, m.tri, src = smooth_normals(pv[first], inv.reshape(-1)[pt])
            m.col = pc[first][src]
            has_col = True
        else:
            wv, wt = weld(pv, pt)
            # 바퀴와 작은 부품은 덜 줄인다. 많이 줄이면 둥근 면이 각진다
            part_ratio = ratio if cls in ("car_paint", "car_trim", "car_clad", "car_gloss_black", "car_glass") else min(1.0, ratio * 1.6)
            wv, wt = simplify(wv, wt, part_ratio)
            m = M.Mesh()
            m.v, m.n, m.tri, _ = smooth_normals(wv, wt)
        m.uv = M._box_uv(m.v, m.n)
        m.mat = [cls] * len(m.tri)
        out.add(m)
    if has_col and out.col is None:
        out.col = np.ones((len(out.v), 3))
    lo, hi = out.bounds()
    low = out.v[(out.v[:, 2] > 0.3) & (out.v[:, 2] < 0.9)]
    cab = out.v[out.v[:, 2] > 0.5 * (hi[2] + 1.0)]
    meta = dict(length=float(hi[0] - lo[0]), width=float(low[:, 1].max() - low[:, 1].min()), height=float(hi[2]),
                wheelbase=wheelbase, nose=float(hi[0]), tail=float(lo[0]),
                tire_radius=float(tire[:, 2].max() - tire[:, 2].min()) / 2,
                cabin=[float(cab[:, 0].min()), float(cab[:, 0].max()), float(cab[:, 1].max() - cab[:, 1].min())])
    os.makedirs(OUT, exist_ok=True)
    mats = sorted(set(out.mat))
    np.savez_compressed(os.path.join(OUT, name + ".npz"), v=out.v.astype(np.float32), n=out.n.astype(np.float32),
                        tri=out.tri.astype(np.int32), mat=np.asarray([mats.index(x) for x in out.mat], np.uint8),
                        mats=np.asarray(mats), col=np.zeros((0, 3), np.float32) if out.col is None else out.col.astype(np.float32),
                        meta=json.dumps(meta))
    log(f"  {name}: 삼각형 {len(out.tri)}  길이 {meta['length']:.3f}  폭 {meta['width']:.3f}  높이 {meta['height']:.3f}  축거 {wheelbase:.3f}")
    return out, meta, infos, classes


def main():
    src = sys.argv[1]
    names = sys.argv[2:] or list(CARS)
    for name in names:
        print(name)
        _, _, infos, classes = convert(name, src)
        for i, c in zip(infos, classes):
            print(f"    {i['name'][:44]:44s} -> {c}")


if __name__ == "__main__":
    main()
