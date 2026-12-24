"""계산 서버의 단계 결과를 yardsim(Unreal 과 같은 계산 코어를 엔진 없이 돌리는 채점 도구) 입력으로 바꾼다 (C-11, TTN-25).

요청(M3 모양: base_s, yard, events)과 단계마다 계산 서버가 낸 대응안(moves, assignments, robots)을 받아
단계마다 폴더 하나를 만든다. yardsim 은 이 폴더만 읽으면 그 단계를 Core 로 돌릴 수 있다.

  <out>/<LEVEL>/plan.csv        생산계획서. 출고 지연(DELIVERY_DELAY)을 반영한 plan_off_s (간이 모형 planned_off 와 같다)
  <out>/<LEVEL>/assignment.csv  아직 서지 않은 차가 설 칸. Core 의 배치 결과 읽기(FSlotAssignment::Parse) 모양: vin,seq,slot
  <out>/<LEVEL>/moves.csv       재배치 목록. api.md 의 moves 모양에 seq 를 더함: order,vin,seq,from_slot,to_slot
                                Core 는 FYardRelocation{Sequence, From, To} 로 받는다 (QueueRelocations)
  <out>/<LEVEL>/scenario.json   base_s, level, 로봇 배분(SetPairSplit), 사용 불가 칸(SetClosed, SetNoPark), 고장 조(SetPairDown)
  <out>/<LEVEL>/expected.json   간이 모형의 요약 숫자. yardsim 결과와 견줄 때 쓴다

칸 이름은 data/yard_slots.csv 와 같다(Core 에서 export_yard 로 뽑은 이름). 사용 불가 칸은 간이 모형의 closures 로 풀어
칸 이름 목록으로 적어서, yardsim 과 모형이 같은 칸을 막는다. 대응안을 적용한 단계(NONE 이 아닌 단계)는 base_s 부터
곧 닫힐 칸에 새 차를 세우지 않는다(Unreal ec44c1a, 모형 park_closes 와 같은 규칙) → no_park_from_s.

  python -m tools.to_yardsim <요청.json> <내보낼 폴더> [--levels NONE,SMALL,MEDIUM,LARGE] [--events <이벤트.json>]

요청 파일에 events 가 없으면 --events 로 준다({"events": [...]} 또는 목록). 계산은 서버의 main.run 그대로다.
"""
from __future__ import annotations

import argparse
import csv
import json
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT))
sys.path.insert(0, str(ROOT / "model"))

import simple_model as M                                   # noqa: E402
from app import main                                       # noqa: E402
from app.models import EvaluateRequest                     # noqa: E402

LEVELS = ("NONE", "SMALL", "MEDIUM", "LARGE")


def seq_of(req: dict, plan) -> dict[str, int]:
    """vin → seq. 이미 나온 차는 yard.vehicles, 앞으로 나올 차는 생산계획서에서"""
    out = {r["vin"]: int(r["seq"]) for r in plan or []}
    out.update({v["vin"]: int(v["seq"]) for v in req["yard"].get("vehicles", []) if v.get("vin") and v.get("seq") is not None})
    return out


def plan_rows(req: dict, plan) -> list[dict]:
    """출고 지연을 반영한 계획서. 이미 나온 차(next_seq 앞)는 원래 값 그대로 둔다"""
    off = {seq: o for seq, _, o in M.planned_off(plan, req.get("events", []), req["yard"].get("next_seq", 0))}
    rows = []
    for r in plan or []:
        row = dict(r)
        o = off.get(int(r["seq"]))
        if o is not None:
            row["plan_off_s"] = str(int(o))
        rows.append(row)
    return rows


def closed_list(req: dict, yard: M.Yard) -> list[dict]:
    """사용 불가 칸을 칸 이름 목록으로. end_s 가 null 이면 끝까지. no_park_from_s 부터 새 차를 세우지 않는다"""
    out = []
    for slots, a, b in M.closures(yard, req.get("events", []), req["yard"].get("closed_slots")):
        start = None if a <= -M.FOREVER else a
        end = None if b >= M.FOREVER else b
        no_park = None
        if start is not None and start > req["base_s"] and req.get("level") != "NONE":
            no_park = req["base_s"]
        out.append(dict(slots=sorted(slots), start_s=start, end_s=end, no_park_from_s=no_park))
    return out


def pair_down(req: dict) -> list[dict]:
    """AMR 고장 → 고장 조. AMR-B17 → 조 B17 (Core PairName: 인계 구역과 두 자리 번호)"""
    out = []
    for e in req.get("events", []):
        if e.get("type") == "AMR_FAULT":
            a, b = M.window(e)
            for t in e.get("targets") or []:
                code = t.split("-", 1)[1]
                out.append(dict(pair=f"{code[0]}{int(code[1:]):02d}", hub=code[0], from_s=a, until_s=None if b >= M.FOREVER else b))
    return out


def check(rows: list[dict], key: str, yard: M.Yard, where: str) -> None:
    """Core 가 거절하는 것을 먼저 막는다: 없는 칸, 같은 칸 두 번 (FSlotAssignment::Parse, QueueRelocations)"""
    seen = set()
    for i, r in enumerate(rows):
        slot = r[key]
        if slot not in yard.slot:
            raise ValueError(f"{where} {i + 2}번째 줄: 없는 칸 {slot!r}")
        if slot in seen:
            raise ValueError(f"{where} {i + 2}번째 줄: 같은 칸을 두 번 씀 {slot!r}")
        seen.add(slot)


def check_seq(rows: list[dict], where: str) -> None:
    """Core 는 seq 로 차를 찾는다. vin 으로 seq 를 못 찾은 줄은 빈칸으로 쓰지 않고 막는다"""
    for i, r in enumerate(rows):
        if r.get("seq") is None:
            raise ValueError(f"{where} {i + 2}번째 줄: vin {r.get('vin')!r} 의 seq 를 찾지 못함 (yard.vehicles 와 생산계획서에서)")


def write_csv(path: Path, header: list[str], rows: list[dict]) -> None:
    with open(path, "w", encoding="utf-8", newline="") as f:
        w = csv.DictWriter(f, fieldnames=header, lineterminator="\n")
        w.writeheader()
        for r in rows:
            w.writerow({k: ("" if r.get(k) is None else r[k]) for k in header})


def export_level(req: dict, result: dict, out: Path, yard: M.Yard, plan) -> dict:
    """한 단계를 폴더 하나로. 돌려주는 것은 scenario.json 내용"""
    out.mkdir(parents=True, exist_ok=True)
    seqs = seq_of(req, plan)
    rows = plan_rows(req, plan)
    if rows:
        write_csv(out / "plan.csv", list(rows[0].keys()), rows)
    assign = [dict(vin=a.get("vin") or "", seq=a.get("seq") if a.get("seq") is not None else seqs.get(a.get("vin")), slot=a["slot"])
              for a in result.get("assignments", [])]
    check(assign, "slot", yard, "assignment.csv")
    check_seq(assign, "assignment.csv")
    write_csv(out / "assignment.csv", ["vin", "seq", "slot"], assign)
    moves = [dict(order=m.get("order", i + 1), vin=m["vin"], seq=seqs.get(m["vin"]), from_slot=m["from_slot"], to_slot=m["to_slot"])
             for i, m in enumerate(sorted(result.get("moves", []), key=lambda m: m.get("order", 0)))]
    check(moves, "to_slot", yard, "moves.csv")
    check_seq(moves, "moves.csv")
    for i, m in enumerate(moves):
        if m["from_slot"] not in yard.slot:
            raise ValueError(f"moves.csv {i + 2}번째 줄: 없는 칸 {m['from_slot']!r}")
    write_csv(out / "moves.csv", ["order", "vin", "seq", "from_slot", "to_slot"], moves)
    scenario = dict(base_s=req["base_s"], level=req.get("level"), plan_ref=req["yard"].get("plan_ref"),
                    next_seq=req["yard"].get("next_seq"), robots_total=req["yard"].get("robots"),
                    robots=result.get("robots"), closed=closed_list(req, yard), pair_down=pair_down(req),
                    events=req.get("events", []))
    (out / "scenario.json").write_text(json.dumps(scenario, ensure_ascii=False, indent=1), encoding="utf-8")
    (out / "expected.json").write_text(json.dumps(result.get("summary"), ensure_ascii=False, indent=1), encoding="utf-8")
    (out / "expected_next.json").write_text(json.dumps(measured_summary(req, result, yard, plan), ensure_ascii=False, indent=1),
                                            encoding="utf-8")
    return scenario


def measured_summary(req: dict, result: dict, yard: M.Yard, plan) -> dict:
    """같은 대응안을 잰 배(다음에 떠나는 배)만으로 다시 센 요약. yardsim·Unreal 실제값은 그 배가 다 실릴 때까지만 잰다.
    서버 응답(expected.json)도 2026-12-23 부터 같은 구간으로 센다. 이쪽은 다른 배의 차를 아예 싣지 않는다고 본 값이라
    S1 이 출항보다 늦게 끝날 때 그 사이에 실린 다른 배의 차 거리만큼 amr_distance_m 이 작다"""
    summary, _ = M.evaluate(req, plan, result.get("moves", []), result.get("assignments", []), yard=yard,
                            robots_plan=result.get("robots"), params=dict(measure_next_ship=True))
    return summary


def export(req: dict, out: Path, levels=LEVELS) -> dict[str, dict]:
    """단계마다 서버와 같은 계산(main.run)을 돌리고 폴더로 내보낸다"""
    yard = main.get_yard()
    plan = main.get_plan(req["yard"].get("plan_ref", ""))
    done = {}
    for lv in levels:
        body = dict(req, level=lv)
        result = main.run(EvaluateRequest(**body))
        body = EvaluateRequest(**body).model_dump(mode="json", exclude_none=True)
        done[lv] = export_level(body, result, out / lv, yard, plan)
    return done


def _main(argv=None) -> int:
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("request")
    ap.add_argument("out")
    ap.add_argument("--levels", default=",".join(LEVELS))
    ap.add_argument("--events")
    a = ap.parse_args(argv)
    req = json.loads(Path(a.request).read_text(encoding="utf-8"))
    if a.events:
        ev = json.loads(Path(a.events).read_text(encoding="utf-8"))
        req["events"] = ev["events"] if isinstance(ev, dict) else ev
    done = export(req, Path(a.out), [s.strip() for s in a.levels.split(",") if s.strip()])
    for lv, sc in done.items():
        print(lv, "closed", sum(len(c["slots"]) for c in sc["closed"]), "pair_down", len(sc["pair_down"]), "robots", sc["robots"])
    return 0


if __name__ == "__main__":
    sys.exit(_main())
