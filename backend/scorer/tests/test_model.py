"""간이 모형(model/simple_model.py)의 규칙을 하나씩 본다."""
import json
import math
import sys
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "model"))
import simple_model as M  # noqa: E402


@pytest.fixture(scope="module")
def yard():
    return M.Yard()


def test_fault_only_during_window(monkeypatch):
    """AMR 고장은 기간 동안만 조를 줄인다. 같은 일이라도 고장이 겹치면 늦게 끝난다.
    주차 조는 식(reserve)으로: 28조면 8조를 남기고 20조가 싣는다."""
    monkeypatch.setitem(M.PARAMS, "park_default", {})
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


def test_delayed_cars_come_out_at_off_s(yard):
    """yard.delayed: 앞서 늦춰져 아직 공장에 있는 차는 next_seq 앞이어도 나오고, plan_off_s 대신 off_s 에 나온다.
    이미 늦춰진 차라 이번 출고 지연은 걸리지도, 대수로 세지도 않는다 (api.md, 2026-12-23 재원)."""
    plan = [dict(seq=str(i), factory="F2", vin=f"V{i}", region="미국", ship="S1", plan_off_s=str(i * 100)) for i in range(1, 11)]
    ev = [dict(type="DELIVERY_DELAY", target="F2", count=2, delay_s=3600, start_s=0)]
    late = {3: 5000.0, 7: 6000.0}                   # 3 은 next_seq(5) 앞, 7 은 뒤
    got = {seq: off for seq, _, off in M.planned_off(plan, ev, 5, None, late)}
    assert sorted(got) == [3, 5, 6, 7, 8, 9, 10]    # 1, 2, 4 는 이미 나왔다
    assert got[3] == 5000.0 and got[7] == 6000.0
    assert got[5] == 500 + 3600 and got[6] == 600 + 3600 and got[8] == 800   # 이번 지연 두 대는 5, 6 (7 은 세지 않는다)
    assert M.planned_off(plan, ev, 5) == M.planned_off(plan, ev, 5, None, {})   # 목록이 없으면 전과 같다
    assert M.delayed_off(dict(delayed=[dict(seq=3, off_s=5000)])) == {3: 5000.0}
    assert M.delayed_off(dict()) == {}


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
    # AMR 이동 거리 (C-04): 옮긴 만큼 늘어난다. 여기서는 B1 앞줄 차를 B6 끝 칸으로 보내 한 대에 약 1,550 m 이고,
    # 옮긴 칸에서 다시 싣는 길이 바뀐 만큼이 더해진다 (Unreal 의 가짜 응답 어림은 한 대 180 m, DashOrder OrderMoveM)
    assert none["amr_distance_m"] > 0
    per = (many["amr_distance_m"] - none["amr_distance_m"]) / 100
    assert 1000 < per < 3000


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


def test_reserved_not_arrival_again(yard):
    """오는 중(reserved)인 차가 next_seq 뒤에 있어도 생산계획의 도착 차로 한 번 더 세우지 않는다.
    공장마다 따로 나와서 생긴다 (yard_1000: seq 3666~3671 가운데 4대). 전에는 한 차가 칸 두 개를 차지했다"""
    plan = [dict(seq=str(i), factory="F4", vin=f"V{i}", region="미국", ship="S1", plan_off_s=str(i * 600)) for i in range(1, 4)]
    ships = [dict(ship="S1", departure_s=20000, load_start_s=0, capacity=100, loaded=0)]
    first = yard.order[0]
    y = dict(next_seq=1, slots=[dict(slot=first, vin="V3", state="reserved")], robots={"B": 28, "C": 16}, ships=ships,
             vehicles=[dict(vin="V3", seq=3, region="미국", ship="S1", state="TO_SLOT")])
    s, d = M.evaluate(dict(base_s=0, level="NONE", yard=y, events=[]), plan, yard=yard)
    assert d["targets"] == 3                        # V1, V2 와 오는 중인 V3. V3 를 두 번 세지 않는다
    assert d["incoming"] == 2


# ---------------------------------------------------------------- 로봇 배분과 끝까지 막힘 (2026-12-21)

DEMO = ROOT / "data" / "demo"


@pytest.fixture(scope="module")
def demo():
    state = json.loads((DEMO / "initial_yard.json").read_text(encoding="utf-8"))
    return state, M.read_csv(DEMO / "production_plan.csv")


def b1_moves(yard, state):
    """B1 의 S1 차와 앞을 막은 차를 B 의 다른 구역으로 옮기는 목록 (시험용. 대응안 생성 C-01 이 아니다)"""
    y = state["yard"]
    occ = {s["slot"]: s["vin"] for s in y["slots"] if s.get("state") != "empty"}
    ship = {v["vin"]: v.get("ship") for v in y["vehicles"]}
    seq = {v["vin"]: v["seq"] for v in y["vehicles"]}
    moves = []

    def move(a):
        b = next(k for k in yard.order if yard.slot[k]["lot"] == "B" and yard.slot[k]["zone"] != "B1"
                 and k not in occ and all(d in occ for d in yard.deeper(k)))
        occ[b] = occ.pop(a)
        moves.append(dict(vin=occ[b], from_slot=a, to_slot=b, order=len(moves) + 1))

    cars = sorted((k for k, s in yard.slot.items() if s["zone"] == "B1" and k in occ and ship[occ[k]] == "S1"), key=lambda k: seq[occ[k]])
    for k in cars:
        if k in occ:
            for n in sorted(yard.nearer(k), key=lambda x: yard.slot[x]["rows"]):
                if n in occ:
                    move(n)
            move(k)
    return moves


B1_FOREVER = [dict(type="ZONE_CLOSED", target="B1", amount=1, start_s=21600, duration_s=None)]   # 6시간 뒤부터 끝까지


def test_robot_split_range():
    """받는 범위(api.md): park + relocate 는 조 수 − 1 이하. 넘으면 relocate 를 조 수 − 2 까지, 이어서 park 를 줄인다"""
    park, relocate, unknown = M.robot_split({"B": 40, "C": 16}, {"B": {"park": 30, "relocate": 20}, "C": {"relocate": 20}, "X": {"park": 3}})
    assert relocate == {"B": 20, "C": 14} and park == {"B": 19, "C": None} and unknown == 1


def test_trapped_cars_counted(yard, demo):
    """끝까지 막힌 칸의 차는 싣지 못한 차로 따로 세고, 선적 시간이 끝없이 늘지 않는다. 그 배는 정시가 아니다"""
    state, plan = demo
    s, d = M.evaluate(dict(base_s=0, level="NONE", yard=state["yard"], events=B1_FOREVER), plan, yard=yard)
    assert s["not_loaded"] > 0 and d["not_loaded_by_ship"]["S1"] > 0
    assert s["load_time_s"] < 400000
    assert not s["ships"][0]["on_time"] and s["departures"] == 0


def test_no_new_cars_into_closing_zone(yard, demo):
    """무대응이 아닌 단계는 미리 알린 사용 불가 칸에 새 차를 세우지 않는다. 그래서 갇히는 차가 줄어든다"""
    state, plan = demo
    none, _ = M.evaluate(dict(base_s=0, level="NONE", yard=state["yard"], events=B1_FOREVER), plan, yard=yard)
    small, _ = M.evaluate(dict(base_s=0, level="SMALL", yard=state["yard"], events=B1_FOREVER), plan, yard=yard)
    assert small["not_loaded"] < none["not_loaded"]


def test_dedicated_pairs(yard, demo):
    """전용 조는 한 대 8분씩 나눠 옮긴다. 사용 불가 전에 못 옮긴 차는 blocked. 다 옮기면 선적 조로 돌아간다"""
    state, plan = demo
    moves = b1_moves(yard, state)
    req = dict(base_s=0, level="SMALL", yard=state["yard"], events=B1_FOREVER)
    few, d_few = M.evaluate(req, plan, moves, yard=yard, robots_plan={"B": {"relocate": 2}})
    many, d_many = M.evaluate(req, plan, moves, yard=yard, robots_plan={"B": {"relocate": 30}})
    assert few["moved"] <= 2 * 21600 / 480 and d_few["late_moves"] > 0 and few["blocked"] > 0
    assert many["moved"] == len(moves) and many["blocked"] == 0
    assert d_many["reloc_done_s"]["B"] == math.ceil(len(moves) / 30) * 480
    assert many["not_loaded"] < few["not_loaded"]


def test_late_moves_counts_knock_on_lines(yard, demo):
    """시간이 모자라 못 옮긴 줄 때문에 앞이 막히거나 받을 칸의 안쪽이 빈 줄도 시간 탓(late_moves)으로 센다.
    그래서 전용 조가 모자랄 때 blocked 는 모두 late_moves 이고, summary 에도 같은 수가 나온다 (연창 12-23)."""
    state, plan = demo
    moves = b1_moves(yard, state)
    req = dict(base_s=0, level="SMALL", yard=state["yard"], events=B1_FOREVER)
    few, d_few = M.evaluate(req, plan, moves, yard=yard, robots_plan={"B": {"relocate": 2}})
    assert few["blocked"] > 0 and few["late_moves"] == d_few["late_moves"] == few["blocked"]
    assert few["moved"] + few["late_moves"] == len(moves)
    many, _ = M.evaluate(req, plan, moves, yard=yard, robots_plan={"B": {"relocate": 30}})
    assert many["late_moves"] == 0


def test_park_default_from_unreal():
    """주차에 남기는 기본 조 수는 Unreal 시연 데이터 값(B 15, C 8)을 쓴다. 조가 모자라면 선적에 한 조를 남긴다 (#19 리뷰)."""
    assert M.reserve(40, 30.0, "B") == 15 and M.reserve(16, 30.0, "C") == 8
    assert M.reserve(10, 30.0, "B") == 9            # 고장으로 10조뿐이면 9조까지
    assert M.reserve(28, 0, "A") == 8               # 표에 없는 구역은 식


def test_calibration_switch(yard):
    """C-08 맞추기 스위치. 기본값은 지금 모양과 같고(숫자가 바뀌지 않는다), A(CALIBRATION_A)는 상한을 풀어
    AMR 고장에 대응안(주차 조를 선적으로)이 효과를 낸다 (MODEL.md "C-08 맞추기 스위치")."""
    from app.main import get_plan
    body = json.loads((ROOT / "data" / "demo" / "yard_1000.json").read_text(encoding="utf-8"))
    plan = get_plan(body["yard"].get("plan_ref", ""))
    amr = [dict(type="AMR_FAULT", targets=["AMR-B05", "AMR-B17", "AMR-C03"], start_s=body["base_s"], duration_s=21600)]
    req = dict(body, level="SMALL", events=amr)
    small = {"B": {"park": 13}, "C": {"park": 7}}   # 계산 서버가 SMALL 로 내는 배분 (주차 조를 선적으로)
    default, _ = M.evaluate(req, plan, yard=yard, robots_plan=small)
    same, _ = M.evaluate(req, plan, yard=yard, robots_plan=small, params=dict(use_loaders_cap=True, job_scale=1.0))
    assert default == same
    _, b_none = M.evaluate(req, plan, yard=yard)
    _, b_small = M.evaluate(req, plan, yard=yard, robots_plan=small)
    _, a_none = M.evaluate(req, plan, yard=yard, params=M.CALIBRATION_A)
    _, a_small = M.evaluate(req, plan, yard=yard, robots_plan=small, params=M.CALIBRATION_A)
    # S1 을 다 싣는 시각 (재원 실측: NONE +46분, SMALL −22분). 지금 모양은 거의 그대로, A 는 한 시간 넘게 당긴다
    assert b_none["done_s"]["S1"] - b_small["done_s"]["S1"] < 15 * 60
    assert a_none["done_s"]["S1"] - a_small["done_s"]["S1"] > 60 * 60


def test_reloc_queue_overtaking_cuts_off_inner_slot(yard):
    """reloc_queue: 꺼내는 열이 바쁜 줄은 뒤로 미루고 열이 빈 뒷줄을 먼저 맡긴다(코어 PumpRelocations).
    그 전 코어(reloc_inner_first=False)는 뒷줄이 같은 열의 바깥 칸을 먼저 채워 안쪽 칸으로 가는 줄이 길이 막혀 포기했다.
    고친 코어(f4c851a)는 잡아 둔 안쪽 칸의 길을 막는 줄을 미뤄 안쪽부터 채운다."""
    base = 36000
    spare = next(sl for (z, c), col in sorted(yard.columns.items()) if z == "B4" for sl in col["slots"][:1])
    occ = {"B1-036-8": "X0", "B1-036-7": "X1", "B3-001-4": "X2",
           "B2-042-1": "F1", "B2-042-2": "F2", "B2-042-3": "F3"}     # B2-042 남쪽 끝은 막혀 있다
    lines = [("X0", "B1-036-8", spare),            # B1-036 열을 쓴다
             ("X1", "B1-036-7", "B2-042-4"),       # 같은 열에서 꺼내야 해서 기다린다
             ("X2", "B3-001-4", "B2-042-5")]       # 열이 비어 있지만 B2-042-4 의 북쪽 길을 막는다
    before = dict(M.PARAMS, reloc_queue=True, reloc_inner_first=False)
    done, stuck, closed, _ = M.reloc_queue(yard, dict(occ), lines, 2, [], base, before)
    assert [d[0] for d in done] == ["X0", "X2"] and stuck == 1 and closed == 0
    done, stuck, _, _ = M.reloc_queue(yard, dict(occ), lines[:2], 2, [], base, before)
    assert [d[0] for d in done] == ["X0", "X1"] and stuck == 0           # 앞지르는 줄이 없으면 기다렸다 옮긴다
    done, stuck, closed, _ = M.reloc_queue(yard, dict(occ), lines, 2, [], base, dict(M.PARAMS, reloc_queue=True))
    assert [d[0] for d in done] == ["X0", "X1", "X2"] and stuck == 0 and closed == 0   # 안쪽 B2-042-4 부터


def test_reloc_queue_matches_yardsim_b1(yard):
    """B1 끝까지 폐쇄 MEDIUM 의 재배치 757줄(tests/data, develop d09db2a 계산 서버가 낸 목록).
    목록 차례대로 옮긴다고 보면 757대 모두 옮긴다. yardsim 으로 잰 값과 reloc_queue 를 견준다 (측정과 계산, 2026-12-23).
    - 고친 코어(results/b1_core_fix): 671대 옮김, 시간 안에 못 한 줄 81. 간이 모형 681대, 76줄
      (나머지 7줄은 선적이 먼저 가져간 차 5, 받지 않은 줄 2 로 간이 모형이 보지 않는다)
    - 그 전 코어(results/b1, reloc_inner_first=False): 558대 옮김, 201줄 못 옮김. 간이 모형 553대, 204줄"""
    import csv
    from app.main import get_plan
    res = ROOT.parent / "yardsim" / "results"
    req = json.loads((res / "request.json").read_text(encoding="utf-8"))
    req["events"] = json.loads((res / "b1" / "events.json").read_text(encoding="utf-8"))["events"]
    req["level"] = "MEDIUM"
    with open(ROOT / "tests" / "data" / "b1_medium_moves.csv", encoding="utf-8") as f:
        moves = [dict(r, order=int(r["order"])) for r in csv.DictReader(f)]
    plan = get_plan(req["yard"]["plan_ref"])
    robots = {"B": {"relocate": 18, "park": 13}}
    old, _ = M.evaluate(req, plan, moves, yard=yard, robots_plan=robots)
    assert old["moved"] == len(moves) and old["blocked"] == 0

    fixed = json.loads((res / "b1_core_fix" / "MEDIUM" / "detail.json").read_text(encoding="utf-8"))
    new, detail = M.evaluate(req, plan, moves, yard=yard, robots_plan=robots, params=dict(reloc_queue=True))
    assert abs(new["moved"] - fixed["relocated"]) <= 0.05 * fixed["relocated"]
    assert abs(detail["reloc_skipped"]["B"]["closed"] - fixed["skipped"]["closed"]) <= 0.1 * fixed["skipped"]["closed"]
    assert detail["reloc_skipped"]["B"]["stuck"] == fixed["skipped"]["stuck"] == 0

    actual = json.loads((res / "b1" / "MEDIUM" / "actual.json").read_text(encoding="utf-8"))["summary"]
    was, detail = M.evaluate(req, plan, moves, yard=yard, robots_plan=robots,
                             params=dict(reloc_queue=True, reloc_inner_first=False))
    assert abs(was["moved"] - actual["moved"]) <= 0.05 * actual["moved"]
    assert abs(was["blocked"] - actual["blocked"]) <= 0.05 * actual["blocked"]
    assert detail["reloc_skipped"]["B"]["stuck"] > 0
