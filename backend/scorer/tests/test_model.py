"""간이 모형(model/simple_model.py)의 규칙을 하나씩 본다."""
import json
import sys
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "model"))
import simple_model as M  # noqa: E402


@pytest.fixture(scope="module")
def yard():
    return M.Yard()


def test_fault_only_during_window():
    """AMR 고장은 기간 동안만 조를 줄인다. 같은 일이라도 고장이 겹치면 늦게 끝난다."""
    robots = {"B": 28}
    work = 20 * 3600.0                              # 선적 조 20개가 1시간 할 일
    free = M.finish(0, work, "B", robots, [], 0)
    faulty = M.finish(0, work, "B", robots, [("B", 0, 1800)] * 3, 0)
    later = M.finish(0, work, "B", robots, [("B", 7200, 9000)] * 3, 0)
    assert free == pytest.approx(3600)
    assert faulty > free                            # 처음 30분 동안 17조
    assert later == pytest.approx(free)             # 일이 끝난 뒤의 고장은 상관없다


def test_closure_window(yard):
    closes = M.closures(yard, [dict(type="ZONE_CLOSED", target="A4", amount=0.5, start_s=100, duration_s=50)], None)
    assert closes and len(closes[0][0]) > 0
    assert M.closed_at(closes, 120) == closes[0][0]
    assert M.closed_at(closes, 99) == set() and M.closed_at(closes, 150) == set()


def test_two_sided_column(yard):
    """통로가 양쪽인 열에서는 덜 막힌 쪽으로 꺼낸다. 남쪽 끝 두 대가 늦은 차여도, 북쪽이 비어 있으면 옮기지 않는다."""
    col = next(c for c in yard.columns.values() if c["exits"] == {"S", "N"} and len(c["slots"]) == 8)
    line = col["slots"]
    occ = {line[0]: "late1", line[1]: "late2", line[2]: "early"}
    rank = {"late1": 2, "late2": 2, "late3": 2, "early": 0}.get
    assert M.relocations_in(yard, occ, rank) == []          # 북쪽으로 꺼내면 막는 차가 없다
    occ[line[7]] = "late3"                                   # 북쪽 끝에도 늦은 차 하나
    assert len(M.relocations_in(yard, occ, rank)) == 1       # 덜 막힌 북쪽으로 꺼내며 한 대만 옮긴다


def test_delay_pushes_followers(yard):
    """출고 지연: 뒤따르는 차가 밀리는지를 매개변수로 고른다 (MODEL.md Q3)."""
    plan = [dict(seq=str(i), factory="F2", vin=f"V{i}", region="미국", ship="S1", plan_off_s=str(i * 170)) for i in range(1, 11)]
    req = dict(base_s=0, level="NONE", yard=dict(next_seq=0, slots=[], vehicles=[], robots={"B": 28, "C": 16},
                                                 ships=[dict(ship="S1", departure_s=10 ** 9, load_start_s=2000, capacity=1452, loaded=0)]),
               events=[dict(type="DELIVERY_DELAY", target="F2", count=2, delay_s=3600, start_s=0)])
    once = dict(rolling_loading=False)              # 선적 시작(2,000초)에 한 번만 싣는다고 보고, 그때까지 선 차를 센다
    _, only = M.evaluate(req, plan, yard=yard, params=once)
    _, pushed = M.evaluate(req, plan, yard=yard, params=dict(once, delay_pushes_followers=True))
    assert only["incoming"] == 7                    # 첫 두 대는 늦어서, 열 번째 차는 원래 2,071초에 서서 2,000초 안에 못 선다
    assert pushed["incoming"] == 0                  # 뒤따르는 차도 한 시간씩 밀린다


def test_request_not_changed(yard):
    """같은 요청으로 네 단계를 부르므로 모형이 요청을 고치면 안 된다."""
    state = json.loads((ROOT / "data" / "demo" / "initial_yard.json").read_text(encoding="utf-8"))
    events = json.loads((ROOT / "data" / "demo" / "events.json").read_text(encoding="utf-8"))["events"]
    req = dict(base_s=0, level="NONE", yard=state["yard"], events=events)
    before = json.dumps(req, sort_keys=True)
    M.evaluate(req, None, yard=yard)
    assert json.dumps(req, sort_keys=True) == before


def test_rolling_loading(yard):
    """배별 선적: 선적 시작 뒤에 선 차도 30분마다 줄에 들어가 실린다. 한 번만 싣는 방식에서는 실리지 않는다."""
    plan = [dict(seq=str(i), factory="F4", vin=f"V{i}", region="미국", ship="S1", plan_off_s=str(i * 600)) for i in range(1, 7)]
    ships = [dict(ship="S1", departure_s=20000, load_start_s=0, capacity=100, loaded=0)]
    req = dict(base_s=0, level="NONE", yard=dict(next_seq=0, slots=[], vehicles=[], robots={"B": 28, "C": 16}, ships=ships),
               events=[dict(type="AMR_FAULT", targets=["AMR-B01"], start_s=0, duration_s=3600)])
    _, rolling = M.evaluate(req, plan, yard=yard)
    _, once = M.evaluate(req, plan, yard=yard, params=dict(rolling_loading=False))
    assert rolling["targets"] == 6 and rolling["loaded_by_departure"]["S1"] == 6   # 마감(18,000초) 전에 선 차는 모두
    assert once["targets"] == 0                     # 0초에는 선 차가 없다


def test_moves_cost_load_time(yard):
    """재배치 작업 시간이 선적 시간에 들어간다 (연창의 PR #6 리뷰). 많이 옮길수록 load_time_s 가 늘어야 한다."""
    st = json.loads((ROOT / "data" / "demo" / "initial_yard.json").read_text(encoding="utf-8"))
    occ = {s["slot"]: s["vin"] for s in st["yard"]["slots"]}
    moves, taken = [], set(occ)
    for sl in sorted(occ, key=lambda k: yard.slot[k]["rows"]):
        if len(moves) >= 100:
            break
        if any(n in taken for n in yard.nearer(sl)):
            continue
        lot = yard.slot[sl]["lot"]
        to = next((k for k in reversed(yard.order) if yard.slot[k]["lot"] == lot and k not in taken
                   and all(d in taken for d in yard.deeper(k))), None)
        if to is None:
            continue
        taken.discard(sl)
        taken.add(to)
        moves.append(dict(order=len(moves) + 1, vin=occ[sl], from_slot=sl, to_slot=to))
    req = dict(base_s=0, level="LARGE", yard=st["yard"], events=[])
    none, _ = M.evaluate(req, None, [], yard=yard)
    many, _ = M.evaluate(req, None, moves, yard=yard)
    assert many["moved"] == 100 and many["blocked"] == 0
    assert many["amr_work_s"] > 0 and many["load_time_s"] > none["load_time_s"]


def test_reserved_assignment(yard):
    """오는 중(reserved)인 차에 준 assignments 를 셈한다 (연창의 PR #12 리뷰). 빈 칸이면 그 칸으로, 받을 수 없는 칸이면 blocked."""
    st = json.loads((ROOT / "data" / "demo" / "initial_yard.json").read_text(encoding="utf-8"))
    y = json.loads(json.dumps(st["yard"]))
    car = y["slots"][-1]                            # 마지막에 선 차를 오는 중으로 바꾼다
    car["state"] = "reserved"
    for v in y["vehicles"]:
        if v["vin"] == car["vin"]:
            v["state"] = "TO_SLOT"
    taken = {s["slot"] for s in y["slots"]}
    free = next(k for k in yard.order if k not in taken and all(d in taken for d in yard.deeper(k)))
    req = dict(base_s=0, level="MEDIUM", yard=y, events=[])
    _, keep = M.evaluate(req, None, yard=yard)
    s, moved = M.evaluate(req, None, assignments=[dict(vin=car["vin"], slot=free)], yard=yard)
    s2, refused = M.evaluate(req, None, assignments=[dict(vin=car["vin"], slot=y["slots"][0]["slot"])], yard=yard)
    assert keep["reassigned"] == 0
    assert moved["reassigned"] == 1 and s["blocked"] == 0
    assert refused["reassigned"] == 0 and s2["blocked"] == 1      # 이미 차가 선 칸은 받을 수 없다
