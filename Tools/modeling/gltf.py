"""GLB 쓰기. 좌표는 Z-up(m) 에서 glTF 의 Y-up 으로 바꿔 저장한다: (x, y, z) -> (x, z, -y)."""
import json
import struct

import numpy as np

import materials

EMISSIVE = "KHR_materials_emissive_strength"


def _to_gltf(v):
    return np.stack([v[:, 0], v[:, 2], -v[:, 1]], axis=1).astype(np.float32)


def write_glb(path, mesh, name="mesh"):
    bin_chunks, views, accessors, prims, mats = [], [], [], [], []
    mat_index = {}
    offset = 0

    def push(arr, target=None):
        nonlocal offset
        raw = arr.tobytes()
        pad = (4 - len(raw) % 4) % 4
        bin_chunks.append(raw + b"\x00" * pad)
        view = dict(buffer=0, byteOffset=offset, byteLength=len(raw))
        if target:
            view["target"] = target
        views.append(view)
        offset += len(raw) + pad
        return len(views) - 1

    tri_mat = np.asarray(mesh.mat)
    for mname in sorted(set(mesh.mat)):
        tris = mesh.tri[tri_mat == mname]
        used, inv = np.unique(tris.reshape(-1), return_inverse=True)
        pos = _to_gltf(mesh.v[used])
        nrm = _to_gltf(mesh.n[used])
        uv = mesh.uv[used].astype(np.float32)
        idx = inv.astype(np.uint32)
        a0 = len(accessors)
        attrs = dict(POSITION=a0, NORMAL=a0 + 1, TEXCOORD_0=a0 + 2)
        accessors.append(dict(bufferView=push(pos, 34962), componentType=5126, count=len(pos), type="VEC3",
                              min=pos.min(axis=0).tolist(), max=pos.max(axis=0).tolist()))
        accessors.append(dict(bufferView=push(nrm, 34962), componentType=5126, count=len(nrm), type="VEC3"))
        accessors.append(dict(bufferView=push(uv, 34962), componentType=5126, count=len(uv), type="VEC2"))
        accessors.append(dict(bufferView=push(idx, 34963), componentType=5125, count=len(idx), type="SCALAR"))
        if mesh.col is not None:                           # 정점별 색 배율
            attrs["COLOR_0"] = len(accessors)
            accessors.append(dict(bufferView=push(mesh.col[used].astype(np.float32), 34962), componentType=5126,
                                  count=len(pos), type="VEC3"))
        if mname not in mat_index:
            rgba, metal, rough, emis = materials.get(mname)
            m = dict(name=mname, pbrMetallicRoughness=dict(baseColorFactor=rgba, metallicFactor=metal,
                                                           roughnessFactor=rough))
            if materials.DETAIL.get(mname):                # 셰이더가 그리는 표면 무늬 번호
                m["extras"] = dict(detail=materials.DETAIL[mname])
            if rgba[3] < 1.0:
                m["alphaMode"] = "BLEND"
            if any(emis):                                  # 색은 그대로 두고 세기는 확장 항목에 적는다
                m["emissiveFactor"] = rgba[:3]
                m["extensions"] = {EMISSIVE: dict(emissiveStrength=max(emis) / max(max(rgba[:3]), 1e-6))}
            mat_index[mname] = len(mats)
            mats.append(m)
        prims.append(dict(attributes=attrs, indices=a0 + 3, material=mat_index[mname]))

    doc = dict(
        asset=dict(version="2.0", generator="Titanic modeling"),
        scene=0, scenes=[dict(nodes=[0])], nodes=[dict(name=name, mesh=0)],
        meshes=[dict(name=name, primitives=prims)], materials=mats,
        accessors=accessors, bufferViews=views, buffers=[dict(byteLength=offset)],
    )
    if any("extensions" in m for m in mats):
        doc["extensionsUsed"] = [EMISSIVE]
    js = json.dumps(doc, separators=(",", ":")).encode()
    js += b" " * ((4 - len(js) % 4) % 4)
    body = b"".join(bin_chunks)
    with open(path, "wb") as f:
        f.write(struct.pack("<III", 0x46546C67, 2, 12 + 8 + len(js) + 8 + len(body)))
        f.write(struct.pack("<II", len(js), 0x4E4F534A))
        f.write(js)
        f.write(struct.pack("<II", len(body), 0x004E4942))
        f.write(body)
