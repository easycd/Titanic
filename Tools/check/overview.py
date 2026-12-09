"""공장 전경과 구역별 미리보기.  python Tools/check/overview.py out_dir"""
import os
import sys

import numpy as np

import scene as S

sys.path.insert(0, S.os.path.join(S.HERE, "..", "modeling"))
import render

HIDE = ("site:bldg_roof", "site:bldg_services")
VIEWS = {                       # 이름: (cx, cy, 반경, 방위각, 고도, 벽을 뺄지)
    "all": (90.0, 54.0, 150.0, -110.0, 0.75, True),
    "trim": (80.0, 43.5, 38.0, -60.0, 0.50, True),
    "chassis": (118.0, 63.0, 26.0, 120.0, 0.45, True),
    "foh_doors": (92.0, 79.5, 20.0, -70.0, 0.45, True),
    "ok": (90.0, 97.5, 40.0, 100.0, 0.45, True),
    "asrs": (75.0, 10.0, 40.0, 70.0, 0.40, True),
    "inside": (60.0, 61.5, 30.0, 180.0, 0.12, False),
}


def shot(layout, assets, t, name, path, size=(1800, 1000)):
    cx, cy, radius, az, el, open_walls = VIEWS[name]
    insts = S.carrier_instances(layout, assets, t) + S.robot_instances(layout, assets, t) + \
        S.prop_instances(layout, assets) + S.worker_instances(layout, assets, t)
    hide = HIDE + (("site:bldg_shell",) if open_walls else ())
    insts = [it for it in insts if it.group not in hide] if open_walls else insts
    r = radius * 1.5
    items = S.render_items(insts, assets, box=(cx - r, cy - r, cx + r, cy + r))
    a = np.radians(az)
    c = np.array([cx, cy, 1.5])
    eye = c + np.array([np.cos(a), np.sin(a), el]) * radius
    render.render(items, eye, c, size=size, fov=42.0).save(path)


if __name__ == "__main__":
    layout, assets = S.load()
    out = sys.argv[1]
    os.makedirs(out, exist_ok=True)
    t = S.steady_time(layout) + 40.0
    for name in (sys.argv[2:] or VIEWS):
        shot(layout, assets, t, name, os.path.join(out, name + ".png"))
        print(name)
