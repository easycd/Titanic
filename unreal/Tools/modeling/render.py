"""미리보기 렌더러. 모델을 눈으로 확인하는 용도이며 언리얼 화면과는 다르다."""
import ctypes
import os

import numpy as np
from PIL import Image

import materials
import native

_HERE = os.path.dirname(os.path.abspath(__file__))
_LIB = None


def _lib():
    global _LIB
    if _LIB is None:
        cache = os.environ.get("TITANIC_CACHE", os.path.join(_HERE, "..", "..", "Intermediate", "modeling"))
        os.makedirs(cache, exist_ok=True)
        so = os.path.join(cache, "raster.so")
        src = os.path.join(_HERE, "raster.c")
        _LIB = ctypes.CDLL(native.shared_lib(src, so, ["raster"]))
        _LIB.raster.argtypes = [ctypes.c_void_p, ctypes.c_void_p, ctypes.c_int, ctypes.c_void_p, ctypes.c_void_p,
                                ctypes.c_int, ctypes.c_int, ctypes.c_int]
    return _LIB


def look_at(eye, target, up=(0, 0, 1)):
    eye, target, up = (np.asarray(a, float) for a in (eye, target, up))
    f = target - eye
    f /= np.linalg.norm(f)
    s = np.cross(f, up)
    s /= np.linalg.norm(s)
    u = np.cross(s, f)
    return np.stack([s, u, -f]), eye


def render(items, eye, target, size=(1280, 800), fov=40.0, ortho=None, bg=(0.93, 0.94, 0.95), ss=2,
           light=(-0.45, -0.6, 0.75), env=False):
    """items: (v, n, tri, mat) 또는 (v, n, tri, mat, 정점 색) 목록. v 는 월드 좌표. ortho 를 주면 그 폭(m)의 직교 투영.
    env 를 켜면 매끈한 재질(거칠기 0.2 이하)에 스튜디오 천장과 바닥이 비친다. 유광 도장을 볼 때 쓴다."""
    w, h = size[0] * ss, size[1] * ss
    rot, pos = look_at(eye, target)
    opaque_t, opaque_c, blend_t, blend_c = [], [], [], []
    ldir = np.asarray(light, float)
    ldir /= np.linalg.norm(ldir)
    for item in items:
        v, n, tri, mat = item[:4]
        vcol = item[4] if len(item) > 4 else None           # 정점별 색 배율 (선형)
        if len(tri) == 0:
            continue
        cam = (v - pos) @ rot.T
        depth = -cam[:, 2]
        if ortho:
            scale = w / ortho
            sx = cam[:, 0] * scale + w / 2
            sy = h / 2 - cam[:, 1] * scale
        else:
            f = (h / 2) / np.tan(np.radians(fov) / 2)
            z = np.maximum(depth, 1e-3)
            sx = cam[:, 0] / z * f + w / 2
            sy = h / 2 - cam[:, 1] / z * f
        scr = np.stack([sx, sy, depth], axis=1)
        t = scr[tri]
        ok = (depth[tri] > 0.05).all(axis=1)
        # 꼭짓점 법선으로 음영을 내고 삼각형 안에서 보간한다
        ln = np.linalg.norm(n, axis=1, keepdims=True)
        nrm = n / np.where(ln > 1e-9, ln, 1)
        view = pos - v
        view /= np.linalg.norm(view, axis=1, keepdims=True)
        facing = (nrm * view).sum(axis=1)
        nrm = np.where(facing[:, None] < 0, -nrm, nrm)
        diff = np.clip(nrm @ ldir, 0, 1)
        fill = np.clip(nrm @ np.array([0.5, 0.4, 0.3]), 0, 1)
        sky = 0.5 + 0.5 * nrm[:, 2]
        half = ldir + view
        half /= np.linalg.norm(half, axis=1, keepdims=True)
        ndh = np.clip((nrm * half).sum(axis=1), 0, 1)
        shade_v = 0.30 + 0.50 * diff + 0.12 * fill + 0.10 * sky
        if env:                                            # 비친 방향의 밝기: 바닥은 어둡고 지평선과 천장 조명판은 밝다
            ndv = np.clip((nrm * view).sum(axis=1), 0, 1)
            ref = 2.0 * ndv[:, None] * nrm - view
            rz = ref[:, 2]
            step = lambda e0, e1, x: np.clip((x - e0) / (e1 - e0), 0, 1) ** 2 * (3 - 2 * np.clip((x - e0) / (e1 - e0), 0, 1))
            side = np.abs(ref[:, 1]) / np.maximum(rz, 0.2)   # 천장에는 차 길이 방향으로 긴 조명판이 두 줄 있다
            bars = step(0.15, 0.50, side) - step(0.85, 1.30, side)
            room = 0.04 + 0.50 * step(-0.30, 0.04, rz) - 0.42 * step(0.06, 0.30, rz) + (0.10 + 1.30 * bars) * step(0.30, 0.55, rz)
            fres = (1.0 - ndv) ** 5
        names = np.asarray(mat)
        cols = np.zeros((len(tri), 3, 4), np.float32)
        for name in set(mat):
            sel = names == name
            base = np.asarray(materials.srgb(name))
            spec = materials.PALETTE[name]
            alpha = spec[3] if len(spec) > 3 else 1.0
            emis = spec[4] if len(spec) > 4 else 0.0
            gloss = (1.0 - spec[2]) ** 2
            idx = tri[sel]
            if emis:
                cols[sel, :, :3] = base
            else:
                hl = gloss * (0.25 + 0.5 * spec[1]) * ndh[idx] ** (8.0 + 120.0 * gloss)
                tint = 1.0 if vcol is None else np.clip(vcol[idx], 0, 1) ** (1 / 2.2)
                lit = base * tint * shade_v[idx][..., None] + hl[..., None]
                if env and spec[2] <= 0.2:
                    f0 = 0.05 if alpha < 1.0 or name.startswith("glass") else 0.16 + 0.6 * spec[1] ** 3
                    f = (f0 + (1.0 - f0) * fres[idx])[..., None]
                    lit = lit * (1.0 - 0.3 * f) + room[idx][..., None] * f
                cols[sel, :, :3] = np.clip(lit, 0, 1)
            cols[sel, :, 3] = alpha
        t, cols = t[ok], cols[ok]
        op = cols[:, 0, 3] >= 0.999
        opaque_t.append(t[op]); opaque_c.append(cols[op])
        blend_t.append(t[~op]); blend_c.append(cols[~op])
    color = np.empty((h, w, 3), np.float32)
    color[:] = bg
    depth = np.full((h, w), 1e9, np.float32)
    lib = _lib()
    for tl, cl, blend in ((opaque_t, opaque_c, 0), (blend_t, blend_c, 1)):
        if not tl:
            continue
        t = np.ascontiguousarray(np.concatenate(tl).reshape(-1, 9), np.float32)
        c = np.ascontiguousarray(np.concatenate(cl).reshape(-1, 12), np.float32)
        if len(t):
            lib.raster(t.ctypes.data, c.ctypes.data, len(t), color.ctypes.data, depth.ctypes.data, w, h, blend)
    img = Image.fromarray((np.clip(color, 0, 1) * 255).astype(np.uint8))
    if ss > 1:
        img = img.resize(size, Image.LANCZOS)
    return img


def asset_items(asset, joints=None, at=None):
    """에셋의 파트들을 월드 좌표 항목으로 바꾼다."""
    items = []
    for p in asset.parts:
        if len(p.mesh.tri) == 0:
            continue
        m = asset.world(p.name, joints)
        if at is not None:
            m = at @ m
        v = p.mesh.v @ m[:3, :3].T + m[:3, 3]
        n = p.mesh.n @ m[:3, :3].T
        items.append((v, n, p.mesh.tri, p.mesh.mat) if p.mesh.col is None else (v, n, p.mesh.tri, p.mesh.mat, p.mesh.col))
    return items


def turntable(asset, path, joints=None, size=(1400, 700)):
    """에셋을 두 방향에서 본 미리보기 한 장."""
    lo, hi = asset.bounds()
    c = (lo + hi) / 2
    r = float(np.linalg.norm(hi - lo)) / 2 + 1e-3
    items = asset_items(asset, joints)
    half = (size[0] // 2, size[1])
    views = []
    for az in (35.0, 215.0):
        a = np.radians(az)
        eye = c + np.array([np.cos(a), np.sin(a), 0.55]) * r * 2.6
        views.append(render(items, eye, c, size=half, fov=38.0))
    img = Image.new("RGB", size)
    img.paste(views[0], (0, 0))
    img.paste(views[1], (half[0], 0))
    img.save(path)
