"""C++ 코어(Source/Titanic/Core)가 scene.py 와 같은 장면을 내는지 본다.

    python compare.py [시각 ...]
"""
import collections
import os
import subprocess
import sys

import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.abspath(os.path.join(HERE, "..", "..", ".."))
sys.path.insert(0, os.path.join(HERE, ".."))
import scene as S

CORE = os.path.join(ROOT, "Source", "Titanic", "Core")
OUT = os.path.join(ROOT, "Intermediate", "core_test")
TOL = 2e-5


def build(name, main):
    os.makedirs(OUT, exist_ok=True)
    exe = os.path.join(OUT, name)
    src = [os.path.join(CORE, f) for f in sorted(os.listdir(CORE)) if f.endswith(".cpp")]
    cmd = ["g++", "-std=c++17", "-O2", "-Wall", "-Wextra", "-Wshadow", "-Wconversion", "-Wsign-compare",
           "-Wold-style-cast", "-Werror", "-fno-exceptions", "-fno-rtti", "-I", CORE, "-o", exe,
           os.path.join(HERE, main)] + src
    subprocess.run(cmd, check=True)
    return exe


def python_scene(layout, assets, t):
    insts = S.carrier_instances(layout, assets, t) + S.robot_instances(layout, assets, t)
    insts += S.worker_instances(layout, assets, t) + S.prop_instances(layout, assets)
    out = collections.defaultdict(list)
    for it in insts:
        out[(it.group, it.asset, it.part)].append(np.append(it.world[:3, :].ravel(), it.scale_z))
    return out


def main():
    times = [float(a) for a in sys.argv[1:]] or [0.0, 7.3, 33.0, 59.9, 88.5, 119.99, 1234.5, 7081.25, -40.0]
    exe = build("dump", "dump.cpp")
    text = subprocess.run([exe, ROOT] + [repr(t) for t in times], check=True, capture_output=True, text=True).stdout
    frames, cur = [], None
    for line in text.splitlines():
        if line.startswith("T "):
            cur = collections.defaultdict(list)
            frames.append(cur)
            continue
        key, nums = line.split(" ", 1)
        cur[tuple(key.split("|"))].append(np.array(nums.split(), float))

    layout, assets = S.load()
    bad = 0
    for t, cpp in zip(times, frames):
        py = python_scene(layout, assets, t)
        worst = 0.0
        for key in sorted(set(py) | set(cpp)):
            a, b = py.get(key, []), cpp.get(key, [])
            if len(a) != len(b):
                bad += 1
                print(f"t={t}: {key} 개수 다름 (py {len(a)}, cpp {len(b)})")
                continue
            # 같은 키가 여러 개면 가까운 것끼리 짝짓는다
            rest = list(b)
            for m in a:
                d = [float(np.abs(m - r).max()) for r in rest]
                k = int(np.argmin(d))
                worst = max(worst, d[k])
                if d[k] > TOL:
                    bad += 1
                    print(f"t={t}: {key} 차이 {d[k]:.6f}")
                rest.pop(k)
        n = sum(len(v) for v in py.values())
        print(f"t={t}: 인스턴스 {n}개, 최대 차이 {worst:.2e}")
    print("일치" if bad == 0 else f"불일치 {bad}건")
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
