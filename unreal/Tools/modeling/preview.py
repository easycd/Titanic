"""조립 상태 미리보기.  python Tools/modeling/preview.py car out.png"""
import os
import sys

import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
sys.path.insert(0, os.path.join(HERE, "..", "layout"))

import mesh as M
import render
from PIL import Image


def car_items(assets, skip=(), at=None):
    by = {a.name: a for a in assets}
    items = []
    for c in by["gv90"].meta["components"]:
        if c["name"] in skip:
            continue
        m = M.xform(c["pos"], M.rpy(*c["rpy"]))
        if at is not None:
            m = at @ m
        items += render.asset_items(by[c["asset"]], at=m)
    return items


def views(items, center, radius, path, size=(1500, 1000), angles=((35, 0.45), (145, 0.45), (215, 0.6), (325, 0.3))):
    half = (size[0] // 2, size[1] // 2)
    img = Image.new("RGB", size)
    for k, (az, el) in enumerate(angles):
        a = np.radians(az)
        eye = np.asarray(center) + np.array([np.cos(a), np.sin(a), el]) * radius
        img.paste(render.render(items, eye, center, size=half, fov=36.0), ((k % 2) * half[0], (k // 2) * half[1]))
    img.save(path)


if __name__ == "__main__":
    import a_vehicle
    assets = a_vehicle.assets()
    what = sys.argv[1]
    skip = {"car": (), "biw": ("door_fl", "door_fr", "door_rl", "door_rr", "windshield", "glass_rear", "glass_qtr",
                               "bumper_f", "bumper_r", "fem", "chassis", "wheel_fl", "wheel_fr", "wheel_rl",
                               "wheel_rr", "headliner")}[what]
    views(car_items(assets, skip), (0, 0, 0.85), 6.2, sys.argv[2], size=(2000, 1200))


def sheet(assets, path, cols=4, cell=(480, 360)):
    """에셋 여러 개를 한 장에 모아 본다."""
    rows = (len(assets) + cols - 1) // cols
    img = Image.new("RGB", (cols * cell[0], rows * cell[1]), (255, 255, 255))
    for k, a in enumerate(assets):
        lo, hi = a.bounds()
        c = (lo + hi) / 2
        r = float(np.linalg.norm(hi - lo)) / 2 + 1e-3
        ang = np.radians(40.0)
        eye = c + np.array([np.cos(ang), -np.sin(ang), 0.5]) * r * 2.7
        tile = render.render(render.asset_items(a), eye, c, size=cell, fov=36.0)
        img.paste(tile, ((k % cols) * cell[0], (k // cols) * cell[1]))
    img.save(path)
