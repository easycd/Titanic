"""조건별 실험 (C-07, Jira TTN-21). 이벤트의 종류·세기·기간, 통보 시점, 야적장이 찬 정도를 바꿔 가며
네 단계(NONE, SMALL, MEDIUM, LARGE)를 간이 모형으로 돌리고, 어느 단계가 유리한지 표로 남긴다. 추천(C-09)의 근거로 쓴다.

    python experiments/run_grid.py [--initial 1000,2000,3000] [--notice 0,1,3,6] [--duration 1,3,6,12]
                                   [--types ZONE_CLOSED,AMR_FAULT,DELIVERY_DELAY] [--out data/experiments/grid.csv]
                                   [--reloc-pairs B=6,C=4]

(backend/scorer 에서, .venv 의 파이썬으로)

- 야적장 상태: demo/make_demo.py 와 같은 규칙으로 처음 서 있는 차(--initial)를 바꿔 만든다. 기준 시각은 0
- 운항 계획: unreal/Content/Data/sim/sailing_plan.csv (배별 선적)
- 대응안: experiments/standin.py (Unreal 가짜 응답 규칙). 연창의 대응안 생성(C-01)이 들어오면 --planner app 으로 바꾼다
- 통보 시점(--notice): 이벤트가 기준 시각보다 몇 시간 뒤에 시작하는가. api.md 의 입력 창은 0, 1, 2, 3, 6시간
- 기간(--duration): 구역 폐쇄와 AMR 고장은 이벤트 기간, 출고 지연은 늦어지는 시간
- 재배치 전용 조(--reloc-pairs): 간이 모형의 reloc_pairs. 주면 그 조가 재배치만 하고 선적·주차 조에서 빠진다(시험용)
"""
import argparse
import csv
import random
import sys
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT))
sys.path.insert(0, str(ROOT / "model"))
sys.path.insert(0, str(ROOT / "demo"))
sys.path.insert(0, str(Path(__file__).resolve().parent))
import make_demo as D  # noqa: E402
import simple_model as M  # noqa: E402
import standin  # noqa: E402
from app.models import LevelResult  # noqa: E402
from app.recommend import recommend  # noqa: E402

LEVELS = ["NONE", "SMALL", "MEDIUM", "LARGE"]


def build_state(initial, hours=16.0, seed=90):
    """make_demo.py 와 같은 규칙의 시작 상태(base_s 0)와 생산계획서를 메모리에서 만든다."""
    cars = D.make_cars(initial, round(hours * 3600), random.Random(seed), D.read_colors())
    parked = [c for c in cars if c["plan_off_s"] < 0]
    plan = [dict(seq=str(c["seq"]), factory=c["factory"], vin=c["vin"], region=c["region"], ship=c["ship"],
                 plan_off_s=str(c["plan_off_s"])) for c in cars if c["plan_off_s"] >= 0]
    order = D.read_default_order()
    sailing = D.read_sailing()
    yard = dict(
        next_seq=int(plan[0]["seq"]) if plan else len(cars) + 1,
        slots=[dict(slot=order[i], state="occupied", vin=c["vin"]) for i, c in enumerate(parked)],
        vehicles=[dict(vin=c["vin"], seq=c["seq"], region=c["region"], ship=c["ship"], state="PARKED") for c in parked],
        robots=dict(D.ROBOTS), closed_slots=[],
        ships=[dict(ship=s["ship"], departure_s=s["departure_s"], load_start_s=s["load_start_s"], capacity=s["capacity"], loaded=0)
               for s in sailing])
    return yard, plan


def busiest_zone(yard, y):
    """처음 서 있는 차가 가장 많은 구역. 구역 폐쇄를 여기에 건다(효과가 가장 크게 보이도록)."""
    n = {}
    for s in y["slots"]:
        z = yard.slot[s["slot"]]["zone"]
        n[z] = n.get(z, 0) + 1
    return max(n, key=n.get)


def make_event(kind, start, hours, zone):
    if kind == "ZONE_CLOSED":
        return dict(type=kind, target=zone, amount=1, start_s=start, duration_s=hours * 3600)
    if kind == "AMR_FAULT":
        return dict(type=kind, targets=["AMR-B01", "AMR-B02", "AMR-B03"], start_s=start, duration_s=hours * 3600)
    return dict(type=kind, target="F2", count=38, delay_s=hours * 3600, start_s=start)


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--initial", default="1000,2000,3000")
    ap.add_argument("--notice", default="0,1,3,6")
    ap.add_argument("--duration", default="1,3,6,12")
    ap.add_argument("--types", default="ZONE_CLOSED,AMR_FAULT,DELIVERY_DELAY")
    ap.add_argument("--planner", choices=["standin", "app"], default="standin")
    ap.add_argument("--out", default=str(ROOT / "data" / "experiments" / "grid.csv"))
    ap.add_argument("--reloc-pairs", default="", help="재배치 전용 조, 예: B=6,C=4 (기본: 없음)")
    args = ap.parse_args()
    ints = lambda s: [int(x) for x in s.split(",") if x]
    reloc = {k: int(v) for k, v in (x.split("=") for x in args.reloc_pairs.split(",") if x)}
    params = dict(reloc_pairs=reloc) if reloc else None
    if args.planner == "app":
        from app import planner as P
        propose = P.propose
    else:
        propose = standin.propose

    yard = M.Yard()
    rows = []
    started = time.perf_counter()
    for initial in ints(args.initial):
        y, plan = build_state(initial)
        zone = busiest_zone(yard, y)
        for kind in args.types.split(","):
            for notice in ints(args.notice):
                for hours in ints(args.duration):
                    ev = make_event(kind, notice * 3600, hours, zone)
                    results, base_load = [], None
                    for level in LEVELS:
                        req = dict(base_s=0, level=level, yard=y, events=[ev])
                        moves, assigns = propose(req, yard)
                        s, d = M.evaluate(req, plan, moves, assigns, yard=yard, params=params)
                        if level == "NONE":
                            base_load = s["load_time_s"]
                        late = sum(1 for x in s["ships"] if not x["on_time"])
                        rows.append(dict(type=kind, initial=initial, zone=zone if kind == "ZONE_CLOSED" else "", notice_h=notice,
                                         duration_h=hours, level=level, moved=s["moved"], blocked=s["blocked"],
                                         relocations=s["relocations"], load_time_s=s["load_time_s"],
                                         saved_s=base_load - s["load_time_s"], amr_work_s=s["amr_work_s"], late_ships=late,
                                         **{f"{k}_loaded_by_dep": v for k, v in d["loaded_by_departure"].items()},
                                         recommended=0))
                        results.append(LevelResult(level=level, summary=s))
                    best = recommend(results).level.value
                    for r in rows[-4:]:
                        r["recommended"] = int(r["level"] == best)
        print(f"야적장 {initial}대 끝 ({time.perf_counter() - started:.0f}초)", flush=True)

    out = Path(args.out)
    out.parent.mkdir(parents=True, exist_ok=True)
    with open(out, "w", encoding="utf-8-sig", newline="") as f:
        w = csv.DictWriter(f, fieldnames=list(rows[0].keys()), lineterminator="\n")
        w.writeheader()
        w.writerows(rows)
    print(f"{len(rows)}줄 -> {out}")

    # 요약: 이벤트 종류마다 단계별 평균 단축 시간, 옮긴 차, 막힌 재배치, 추천된 횟수
    for kind in args.types.split(","):
        print(f"\n[{kind}] 단계 | 평균 단축(분) | 평균 옮긴 차 | 평균 blocked | 추천된 횟수")
        for level in LEVELS:
            rs = [r for r in rows if r["type"] == kind and r["level"] == level]
            if rs:
                print(f"  {level:6} | {sum(r['saved_s'] for r in rs) / len(rs) / 60:9.1f} | {sum(r['moved'] for r in rs) / len(rs):8.1f} |"
                      f" {sum(r['blocked'] for r in rs) / len(rs):8.1f} | {sum(r['recommended'] for r in rs):4} / {len(rs)}")


if __name__ == "__main__":
    main()
