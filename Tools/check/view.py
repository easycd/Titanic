"""장면 미리보기.  python Tools/check/view.py <t> <cx> <cy> <반경> <방위각> out.png [고도]"""
import sys

import numpy as np

import scene as S

sys.path.insert(0, S.os.path.join(S.HERE, "..", "modeling"))
import render


def shot(layout, assets, t, cx, cy, radius, az, path, el=0.55, size=(1500, 900), target_z=1.2, extra=None):
    insts = S.carrier_instances(layout, assets, t) + S.robot_instances(layout, assets, t) + S.prop_instances(layout, assets)
    if extra:
        insts += extra
    r = radius * 1.6
    items = S.render_items(insts, assets, box=(cx - r, cy - r, cx + r, cy + r))
    a = np.radians(az)
    c = np.array([cx, cy, target_z])
    eye = c + np.array([np.cos(a), np.sin(a), el]) * radius
    floor = (np.array([[cx - r, cy - r, 0], [cx + r, cy - r, 0], [cx + r, cy + r, 0], [cx - r, cy + r, 0.0]]),
             np.tile([0, 0, 1.0], (4, 1)), np.array([[0, 1, 2], [0, 2, 3]]), ["floor_epoxy"] * 2)
    render.render([floor] + items, eye, c, size=size, fov=42.0).save(path)


if __name__ == "__main__":
    layout, assets = S.load()
    t, cx, cy, radius, az = (float(v) for v in sys.argv[1:6])
    shot(layout, assets, t, cx, cy, radius, az, sys.argv[6], el=float(sys.argv[7]) if len(sys.argv) > 7 else 0.55)
