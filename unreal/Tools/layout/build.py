"""layout.json 과 평면도를 만든다.  python Tools/layout/build.py"""
import json
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import equip as E
import plant as P
import facility as S
import tasks as TK
import yard as Y

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))


def build():
    tracks = P.tracks()
    robots = E.robots()
    fixtures, errors = TK.build(robots, tracks["vehicle"]["keys"])
    E.FIXTURES[:] = fixtures
    for e in errors:
        print("로봇 프로그램 오류:", e)
    return dict(
        meta=dict(takt=P.TAKT, rate=P.RATE, pitch=P.PITCH, line_speed=P.V_LINE, unit="m", up="z"),
        building=S.building(),
        exits=S.exits(),
        zones=S.zones(),
        stations=P.stations(),
        tracks=tracks,
        robots=robots,
        fixtures=fixtures,
        h_track=E.H_TRACK,
        robot_spec=E.ROBOT_SPEC,
        fences=[list(f) for f in E.fences()[0]],
        workers=E.workers(),
        props=S.props(),
        baked=S.BAKED,
        catalog={k: list(v) for k, v in S.CATALOG.items()},
        yard=Y.build(),
    )


if __name__ == "__main__":
    layout = build()
    os.makedirs(os.path.join(ROOT, "Content", "Data"), exist_ok=True)
    with open(os.path.join(ROOT, "Content", "Data", "layout.json"), "w", encoding="utf-8") as f:
        json.dump(layout, f, ensure_ascii=False, separators=(",", ":"))
    for tid, tr in layout["tracks"].items():
        print(f"{tid:16s} {tr['count']:3d}대  주기 {tr['period']:6.0f}s  키 {len(tr['keys'])}")
    print(f"야적장 칸 {sum(1 for _ in Y.slots(layout['yard']))}  구내 도로 {layout['yard']['route_length']:.0f} m")
    print(f"로봇 {len(layout['robots'])}  작업자 {len(layout['workers'])}  설비 {len(layout['props'])}  펜스 {len(layout['fences'])}")
    try:
        import plan
        plan.draw(layout, os.path.join(ROOT, "..", "docs", "layout-plan.png"))
    except ImportError:
        print("Pillow 가 없어 평면도는 건너뜀")
