"""C-11 yardsim 입력 변환 (tools/to_yardsim.py). 10:00 시연 상태(data/demo/yard_1000.json)로 본다."""
import csv
import json
from pathlib import Path

import pytest

from tools import to_yardsim as Y

DEMO = Path(__file__).resolve().parents[1] / "data" / "demo"
STATE = json.loads((DEMO / "yard_1000.json").read_text(encoding="utf-8"))
BASE = STATE["base_s"]
B1_END = dict(type="ZONE_CLOSED", target="B1", amount=1, start_s=BASE + 21600, duration_s=None)
AMR = dict(type="AMR_FAULT", targets=["AMR-B05", "AMR-B17", "AMR-C03"], start_s=BASE, duration_s=21600)
F2 = dict(type="DELIVERY_DELAY", target="F2", count=38, delay_s=7200, start_s=BASE)


def rows(path):
    with open(path, encoding="utf-8-sig", newline="") as f:
        return list(csv.DictReader(f))


@pytest.fixture(scope="module")
def b1(tmp_path_factory):
    out = tmp_path_factory.mktemp("b1")
    return out, Y.export(dict(STATE, events=[B1_END]), out, ("NONE", "MEDIUM"))


def test_moves_match_server(b1):
    """moves.csv 는 서버가 낸 재배치 목록 그대로, 차례대로, seq 가 붙는다 (B1 끝까지 MEDIUM).
    대수는 모형이 바뀌면 달라지므로 숫자로 묶지 않고 같은 요청의 서버 결과(main.run)와 맞춘다"""
    out, _ = b1
    server = Y.main.run(Y.EvaluateRequest(**dict(STATE, level="MEDIUM", events=[B1_END])))
    want = sorted(server["moves"], key=lambda m: m.get("order", 0))
    moves = rows(out / "MEDIUM" / "moves.csv")
    assert moves                                                      # 구역 폐쇄라 옮기는 차가 있다
    assert [(m["vin"], m["from_slot"], m["to_slot"]) for m in moves] == [(m["vin"], m["from_slot"], m["to_slot"]) for m in want]
    assert [int(m["order"]) for m in moves] == sorted(int(m["order"]) for m in moves)
    assert all(m["seq"] for m in moves)
    assert len({m["to_slot"] for m in moves}) == len(moves)          # 같은 칸에 두 번 옮기지 않는다
    assert rows(out / "NONE" / "moves.csv") == []
    assert json.loads((out / "MEDIUM" / "expected.json").read_text(encoding="utf-8")) == json.loads(json.dumps(server["summary"]))


def test_closed_slots_and_no_park(b1):
    """B1 끝까지: 칸 이름으로 풀어 적고 끝은 null. 대응 단계만 base_s 부터 새 차를 세우지 않는다 (Unreal ec44c1a)"""
    _, done = b1
    zone = [c for c in done["MEDIUM"]["closed"] if c["start_s"] == BASE + 21600]
    assert len(zone) == 1 and zone[0]["end_s"] is None and zone[0]["slots"]
    assert all(s.startswith("B1-") for s in zone[0]["slots"])
    assert zone[0]["no_park_from_s"] == BASE
    assert [c["no_park_from_s"] for c in done["NONE"]["closed"] if c["start_s"] == BASE + 21600] == [None]
    assert done["MEDIUM"]["robots"] and done["NONE"]["robots"] is None


def test_amr_fault_pairs(tmp_path):
    """AMR-B05 → 조 B05 (Core PairName 모양), 기간은 이벤트 그대로"""
    done = Y.export(dict(STATE, events=[AMR]), tmp_path, ("SMALL",))
    assert done["SMALL"]["pair_down"] == [dict(pair=p, hub=p[0], from_s=BASE, until_s=BASE + 21600) for p in ("B05", "B17", "C03")]


def test_delay_in_plan(tmp_path):
    """plan.csv 는 출고 지연을 반영한다: F2 에서 10:00 뒤에 나올 앞 38대만 7200초 늦다"""
    Y.export(dict(STATE, events=[F2]), tmp_path, ("NONE",))
    new = {r["seq"]: int(r["plan_off_s"]) for r in rows(tmp_path / "NONE" / "plan.csv")}
    old = {r["seq"]: int(r["plan_off_s"]) for r in rows(DEMO / "production_plan.csv")}
    changed = [s for s in old if new[s] != old[s]]
    assert len(changed) == 38 and all(new[s] - old[s] == 7200 for s in changed)


def test_rejects_what_core_rejects(tmp_path):
    """Core(FSlotAssignment::Parse)가 거절하는 배정표는 미리 막는다: 없는 칸, 같은 칸 두 번, seq 를 모르는 차"""
    yard = Y.main.get_yard()
    req = Y.EvaluateRequest(**dict(STATE, level="SMALL", events=[F2])).model_dump(mode="json", exclude_none=True)
    slot = next(iter(yard.slot))
    bad = [dict(summary={}, moves=[], assignments=[dict(vin="A", slot="Z9-999-9")]),
           dict(summary={}, moves=[], assignments=[dict(vin="A", seq=1, slot=slot), dict(vin="B", seq=2, slot=slot)]),
           dict(summary={}, moves=[], assignments=[dict(vin="없는차", slot=slot)]),               # vin 으로 seq 를 못 찾음
           dict(summary={}, moves=[dict(order=1, vin="없는차", from_slot=slot, to_slot=slot)], assignments=[])]
    for result in bad:
        with pytest.raises(ValueError):
            Y.export_level(req, result, tmp_path / "x", yard, None)


def test_expected_next_counts_measured_ship_only(b1):
    """expected_next.json 은 같은 대응안을 잰 배(S1)만으로 다시 센 요약이다. 서버 응답(expected.json)도 2026-12-23 부터
    요약 숫자를 잰 배의 구간으로 세므로 load_time_s, relocations, departures 가 같다. 서버 응답은 배를 둘 다 남기고,
    두 배가 모두 끝나는 때를 load_time_all_s 로 따로 준다"""
    out, _ = b1
    for lv in ("NONE", "MEDIUM"):
        full = json.loads((out / lv / "expected.json").read_text(encoding="utf-8"))
        nxt = json.loads((out / lv / "expected_next.json").read_text(encoding="utf-8"))
        assert [s["ship"] for s in nxt["ships"]] == ["S1"] and len(full["ships"]) == 2
        for k in ("load_time_s", "relocations", "departures"):
            assert nxt[k] == full[k], k
        assert full["load_time_all_s"] > full["load_time_s"]
        assert sum(s["not_loaded"] for s in full["ships"]) == full["not_loaded"]
        assert nxt["moved"] == full["moved"]                             # 대응안은 같다
        s1 = next(s for s in full["ships"] if s["ship"] == "S1")
        assert next(s for s in nxt["ships"] if s["ship"] == "S1")["planned_s"] == s1["planned_s"]
