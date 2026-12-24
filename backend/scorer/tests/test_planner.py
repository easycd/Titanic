"""대응안 생성(app/planner.py, C-01)이 단계마다 조건을 지키고, 무대응보다 나빠지지 않는 재배치를 내는지 본다."""
import copy
import json
import sys
import time
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "model"))
import simple_model as M  # noqa: E402
from app import planner  # noqa: E402

DEMO = ROOT / "data" / "demo"
LEVELS = ["SMALL", "MEDIUM", "LARGE"]
# 선적 중에 B1 을 12시간 막는다. 이 동안 실을 차례가 오는 차가 많아 옮길 차가 생긴다
BUSY = dict(type="ZONE_CLOSED", target="B1", amount=1, start_s=100000, duration_s=43200)


@pytest.fixture(scope="module")
def yard():
    return M.Yard()


@pytest.fixture(scope="module")
def demo():
    state = json.loads((DEMO / "initial_yard.json").read_text(encoding="utf-8"))
    events = json.loads((DEMO / "events.json").read_text(encoding="utf-8"))["events"]
    return state, {e["type"]: e for e in events}


@pytest.fixture(scope="module")
def plan():
    return M.read_csv(DEMO / "production_plan.csv")


def request(demo, level, event=None, kind="ZONE_CLOSED"):
    state, events = demo
    return dict(level=level, base_s=state["base_s"], yard=state["yard"], events=[event or events[kind]])


def summary_of(req, yard, plan, moves=None, assignments=None):
    """계산 서버(main.run)처럼 planner 의 로봇 배분을 넣어 평가한다."""
    if moves is None:
        moves, assignments = planner.propose(req, yard)
    default_park = planner.baseline(req, yard, plan)[1]["reserve"]
    rb = planner.robots(req, yard, moves, default_park) if req["level"] != "NONE" else None
    return M.evaluate(copy.deepcopy(req), plan, moves, assignments, yard=yard, robots_plan=rb)[0]


def key(summary):
    """(늦는 배, 못 싣는 차, 선적 시간). planner 가 고르는 차례와 같다"""
    return planner.score_key(summary, 0)[:3]


@pytest.fixture(scope="module")
def busy(yard, demo):
    return {lv: planner.propose(request(demo, lv, BUSY), yard) for lv in LEVELS}


def test_none_is_empty(yard, demo):
    assert planner.propose(request(demo, "NONE"), yard) == ([], [])


@pytest.mark.parametrize("kind", ["AMR_FAULT", "DELIVERY_DELAY"])
def test_moves_nothing_without_closure(yard, demo, kind):
    for level in LEVELS:
        assert planner.propose(request(demo, level, kind=kind), yard) == ([], [])


@pytest.mark.parametrize("level", LEVELS)
def test_moves_pass_model_checks(yard, demo, plan, busy, level):
    """간이 모형이 하나도 건너뛰지 않는다(blocked 0). Unreal 이 건너뛰는 조건과 같다."""
    moves, assignments = busy[level]
    summary = summary_of(request(demo, level, BUSY), yard, plan, moves, assignments)
    assert summary["blocked"] == 0
    assert summary["moved"] == len(moves)


@pytest.mark.parametrize("level", LEVELS)
def test_rules(yard, demo, busy, level):
    moves, _ = busy[level]
    closed = planner.closed_slots(request(demo, level, BUSY), yard)
    assert [m["order"] for m in moves] == list(range(1, len(moves) + 1))
    assert len({m["vin"] for m in moves}) == len(moves)            # 한 차를 두 번 옮기지 않는다
    for m in moves:
        assert yard.slot[m["from_slot"]]["lot"] == yard.slot[m["to_slot"]]["lot"]
        assert m["to_slot"] not in closed


def test_busy_closure_has_moves(busy):
    """선적 중에 막히면 MEDIUM 은 갇힐 차를 옮긴다."""
    assert busy["MEDIUM"][0]


@pytest.mark.parametrize("level", ["MEDIUM", "LARGE"])
def test_demo_closure_frees_trapped_cars(yard, demo, plan, level):
    """시연 이벤트(16:00 부터 B1 끝까지 막힘)에서 MEDIUM, LARGE 는 갇힐 차를 옮겨 못 싣는 차를 무대응보다 줄인다."""
    req = request(demo, level)
    moves, _ = planner.propose(req, yard)
    assert moves
    none = summary_of(request(demo, "NONE"), yard, plan, [], [])
    assert summary_of(req, yard, plan)["not_loaded"] < none["not_loaded"]


@pytest.mark.parametrize("event", [None, BUSY, dict(BUSY, start_s=10800, duration_s=21600),
                                   dict(BUSY, amount=0.5, start_s=0)], ids=["demo", "busy", "B1-early", "B1-half-now"])
def test_not_worse_than_no_moves(yard, demo, plan, event):
    """어느 단계도 같은 단계에서 옮기지 않는 안보다 나쁘지 않다 (v3 의 줄이기).
    무대응이 아니라 이것과 견준다: 무대응이 아닌 단계는 옮기지 않아도 막힐 칸에 새 차를 세우지 않아 결과가 다르다."""
    for level in LEVELS:
        req = request(demo, level, event)
        assert key(summary_of(req, yard, plan)) <= key(summary_of(req, yard, plan, [], [])), level


def test_only_cars_loaded_during_closure(yard, demo, plan, busy):
    """막힌 구역에서 옮기는 차는 실을 차례가 막히는 동안(앞뒤 여유)에 오는 차, 또는 그 차의 통로 쪽을 막아 같이 옮긴 차뿐이다."""
    req = request(demo, "MEDIUM", BUSY)
    _, detail = planner.baseline(req, yard, plan)
    est = planner.load_estimates(req, plan, detail, planner.first_ship(req))
    closed = planner.closed_slots(req, yard)
    lo = BUSY["start_s"] - planner.TRAP_MARGIN_S
    hi = BUSY["start_s"] + BUSY["duration_s"] + planner.TRAP_MARGIN_S
    moved = [m for m in busy["MEDIUM"][0] if m["from_slot"] in closed]
    due = {m["from_slot"] for m in moved if lo <= est.get(m["vin"], -1) < hi}
    assert due
    for m in moved:
        assert m["from_slot"] in due or any(m["from_slot"] in yard.nearer(d) for d in due)


def test_no_move_when_closure_ends_before_loading(yard, demo):
    """막힘이 선적 시작 전에 끝나면 선적 때 그대로 꺼낼 수 있으므로 옮기지도 배정하지도 않는다."""
    state, _ = demo
    y = copy.deepcopy(state["yard"])
    for s in y["ships"]:
        s["load_start_s"] = max(s["load_start_s"], 100000)
    ev = dict(type="ZONE_CLOSED", target="B1", amount=1, start_s=36000, duration_s=3600)
    for level in LEVELS:
        assert planner.propose(dict(level=level, base_s=state["base_s"], yard=y, events=[ev]), yard) == ([], [])


@pytest.mark.parametrize("level", LEVELS)
def test_short_time_lines_not_rejected(yard, plan, level):
    """폐쇄가 곧 시작해 다 못 옮기는 안도 버리지 않고, 시간 안에 옮길 수 있는 만큼 옮긴다.
    yard_1000 에서 1시간 뒤 B1 을 끝까지 막으면 예전에는 모든 안이 blocked 라 0대였다 (연창 12-23)."""
    state = json.loads((DEMO / "yard_1000.json").read_text(encoding="utf-8"))
    ev = dict(type="ZONE_CLOSED", target="B1", amount=1, start_s=state["base_s"] + 3600, duration_s=None)
    req = dict(level=level, base_s=state["base_s"], yard=state["yard"], events=[ev])
    moves, assignments = planner.propose(req, yard)
    assert moves
    s = summary_of(req, yard, plan, moves, assignments)
    assert s["blocked"] == s["late_moves"]
    assert key(s) < key(summary_of(req, yard, plan, [], []))


def test_delayed_cars_counted(demo, plan):
    """yard.delayed 의 차는 next_seq 앞이어도 도착 차와 실을 차례 어림에 든다 (간이 모형과 같은 출고 시각)."""
    state = json.loads((DEMO / "yard_1000.json").read_text(encoding="utf-8"))
    y = copy.deepcopy(state["yard"])
    parked = {s["vin"] for s in y["slots"] if s.get("state") != "empty"}
    row = next(r for r in reversed(plan) if int(r["seq"]) < y["next_seq"] and r["vin"] not in parked
               and r["vin"] not in {v["vin"] for v in y["vehicles"]})
    req = dict(level="MEDIUM", base_s=state["base_s"], yard=y, events=[])
    assert row["vin"] not in {r["vin"] for _, _, r in planner.arrivals(req, plan)}
    y["delayed"] = [dict(seq=int(row["seq"]), off_s=state["base_s"] + 1800)]
    got = {r["vin"]: t for t, _, r in planner.arrivals(req, plan)}
    assert got[row["vin"]] == state["base_s"] + 1800 + M.PARAMS["t_transit"].get(row["factory"], 400)
    _, detail = planner.baseline(req, M.Yard(), plan)
    assert row["vin"] in planner.load_estimates(req, plan, detail, planner.first_ship(req))


def test_first_ship_skips_departed(demo):
    """다음에 떠날 배는 선적 마감이 기준 시각 뒤인 배 (우린 리뷰 1)."""
    state, _ = demo
    s1 = next(s for s in state["yard"]["ships"] if s["ship"] == "S1")
    req = dict(level="SMALL", base_s=s1["departure_s"] + 1000, yard=state["yard"], events=[])
    assert planner.first_ship(req) == "S2"
    assert planner.first_ship(dict(req, base_s=0)) == "S1"


def test_first_ship_without_yard_ships(demo):
    """yard.ships 가 없으면 운항 계획으로 고른다 (우린 리뷰 1)."""
    state, _ = demo
    y = dict(state["yard"])
    y.pop("ships")
    assert planner.first_ship(dict(level="SMALL", base_s=0, yard=y, events=[])) == "S1"


def test_unassigned_ship_counts_as_next_ship(yard, demo):
    """배가 정해지지 않은 차(ship 빈 글자)는 다음에 떠날 배의 차로 본다 (우린 리뷰 2)."""
    state, _ = demo
    y = copy.deepcopy(state["yard"])
    req = dict(level="MEDIUM", base_s=state["base_s"], yard=y, events=[BUSY])
    nxt = planner.first_ship(req)
    v = next(v for v in y["vehicles"] if v["ship"] == nxt and v["region"] in planner.RANK)
    assert planner.ship_of(v, nxt) == nxt
    v["ship"] = ""
    assert planner.ship_of(v, nxt) == nxt
    est = planner.load_estimates(req, None, {}, nxt)
    assert v["vin"] in est                       # 배가 빈 차도 실을 차례를 어림한다 (전에는 빠졌다)


def test_closed_slots_range_shape(yard, demo):
    """api.md 확정 모양 yard.closed_slots {zone, columns: [처음, 끝], until_s} 를 받는다. 지금 막힌 칸의 차는 꺼내지 않는다."""
    state, _ = demo
    y = copy.deepcopy(state["yard"])
    y["closed_slots"] = [{"zone": "B1", "columns": [1, 3], "until_s": 120000}]
    req = dict(level="MEDIUM", base_s=state["base_s"], yard=y, events=[])
    locked = planner.closed_now(req, yard)
    assert locked and all(yard.slot[s]["zone"] == "B1" and yard.slot[s]["column"] <= 3 for s in locked)
    moves, assignments = planner.propose(req, yard)
    assert all(m["from_slot"] not in locked and m["to_slot"] not in locked for m in moves)
    summary, _ = M.evaluate(copy.deepcopy(req), None, moves, assignments, yard=yard)
    assert summary["blocked"] == 0


def test_request_and_yard_not_changed(yard, demo):
    req = request(demo, "LARGE", BUSY)
    before = json.dumps(req, sort_keys=True)
    slots_before = len(yard.slot)
    planner.propose(req, yard)
    assert json.dumps(req, sort_keys=True) == before
    assert len(yard.slot) == slots_before


@pytest.mark.parametrize("event", [BUSY, dict(BUSY, start_s=10800, duration_s=21600)], ids=["busy", "B1-early"])
def test_fast_enough(yard, demo, event):
    """큰 구역(B1)에서도 한 단계 3초 안 (명세 8절 상한 7.5초)."""
    for level in LEVELS:
        started = time.perf_counter()
        planner.propose(request(demo, level, event), yard)
        assert time.perf_counter() - started < 3.0, level


def test_arrivals_match_model(demo, plan):
    """배정 흉내가 세우는 차는 간이 모형이 세우는 차와 같다: 출고 지연을 planned_off 로 셈하고,
    이미 칸에 있거나 오는 중(reserved)인 차는 빼고 (yard_1000: next_seq 뒤인데 reserved 인 차 4대, #28)."""
    state = json.loads((DEMO / "yard_1000.json").read_text(encoding="utf-8"))
    _, events = demo
    req = dict(level="MEDIUM", base_s=state["base_s"], yard=state["yard"], events=[events["DELIVERY_DELAY"]])
    got = planner.arrivals(req, plan)
    y = req["yard"]
    parked = {s["vin"] for s in y["slots"] if s.get("state") != "empty"}
    want = sorted((off + M.PARAMS["t_transit"].get(r["factory"], 400), seq, r["vin"])
                  for seq, r, off in M.planned_off(plan, req["events"], y["next_seq"]) if r["vin"] not in parked)
    assert sorted((t, seq, r["vin"]) for t, seq, r in got) == want
    late = [r["vin"] for r in plan if int(r["seq"]) >= y["next_seq"] and r["vin"] in parked]
    assert len(late) == 4 and not {r["vin"] for _, _, r in got} & set(late)


B1_END = dict(type="ZONE_CLOSED", target="B1", amount=1, start_s=57600, duration_s=None)


def b1_ships(state):
    """B1 에 서 있는 차의 배: {칸: 배}"""
    ship = {v["vin"]: v.get("ship") for v in state["yard"]["vehicles"]}
    return {s["slot"]: ship.get(s["vin"]) for s in state["yard"]["slots"]
            if s["slot"].startswith("B1") and s.get("state") == "occupied"}


def test_ship_trap_takes_whole_next_ship(yard, plan, monkeypatch):
    """배 단위 갇힘(SHIP_TRAP): B1 끝까지 폐쇄에서 차마다의 어림이 폐쇄 전에 실린다고 본 S1 도 목록에 넣는다
    (B1_PLANNER.md: 끄면 SMALL 이 B1 의 S1 가운데 일부만 옮긴다)."""
    state = json.loads((DEMO / "yard_1000.json").read_text(encoding="utf-8"))
    req = dict(level="SMALL", base_s=state["base_s"], yard=state["yard"], events=[B1_END])
    at = b1_ships(state)
    s1 = {s for s, k in at.items() if k == "S1"}
    vin_at = {s["slot"]: s["vin"] for s in state["yard"]["slots"]}
    s1_vins = {vin_at[s] for s in s1}

    off = {m["vin"] for m in planner.propose(req, yard)[0]} & s1_vins
    monkeypatch.setattr(planner, "SHIP_TRAP", True)
    moves, _ = planner.propose(req, yard)
    on = {m["vin"] for m in moves} & s1_vins
    assert len(off) < len(s1) * 0.5 < len(on), (len(off), len(on), len(s1))
    ships = {v["vin"]: v.get("ship") for v in state["yard"]["vehicles"]}
    order = [ships.get(m["vin"]) for m in moves]
    last_s1 = max(i for i, k in enumerate(order) if k == "S1")
    assert order[last_s1 + 1:].count("S1") == 0 and len(moves) - last_s1 - 1 < len(moves) * 0.1


def test_dig_order_cheap_stacks_first(yard):
    """dig_order: 먼저 떠나는 배부터, 같은 배에서는 한 대 꺼내는 데 덜 옮기는 줄부터."""
    by_stack: dict = {}
    for sl in yard.order:
        if yard.slot[sl]["lot"].startswith("B"):
            by_stack.setdefault(yard.slot[sl]["stack"], []).append(sl)
    deep = [sorted(v, key=lambda s: len(yard.nearer(s))) for v in by_stack.values() if len(v) >= 3][:2]
    a, b = deep
    occ = {sl: f"v{sl}" for sl in a[:3] + b[:1]}
    ship = {a[2]: "S1", b[0]: "S1", a[0]: "S2"}
    targets = [a[2], a[0], b[0]]
    got = planner.dig_order(targets, yard, occ, ship, {"S1": 100.0, "S2": 200.0}, {})
    assert got == [b[0], a[2], a[0]]          # b 줄은 1대, a 줄은 바깥 2대 + 1대. S2 는 뒤


def test_ship_trapped_overlap(yard):
    """선적 기간이 막힘과 겹치면 갇힌다. 막힘이 선적 전에 끝나거나 다 실은 뒤에 시작하면 아니다."""
    sl = next(iter(yard.order))
    spans = {"S1": (36000.0, 112000.0), "S2": (127600.0, 215000.0)}
    tr = [({sl}, 57600.0, float("inf"))]
    assert planner.ship_trapped(sl, "S1", spans, tr) and planner.ship_trapped(sl, "S2", spans, tr)
    early = [({sl}, 0.0, 30000.0)]
    assert not planner.ship_trapped(sl, "S1", spans, early)
    late = [({sl}, 120000.0, 125000.0)]
    assert not planner.ship_trapped(sl, "S1", spans, late) and not planner.ship_trapped(sl, "S2", spans, late)
    assert not planner.ship_trapped(sl, "S3", spans, tr)


def test_destination_index_matches_fillable(yard, demo):
    """받을 칸 찾기가 들고 있는 줄마다 다음 칸 목록이 차를 옮겨도 fillable 로 처음부터 훑은 것과 같다."""
    req = request(demo, "LARGE")
    closed = planner.closed_slots(req, yard)
    state = planner._Plan(req, yard, closed)
    lots = sorted(state.by_lot)

    def check():
        for lot in lots:
            reach = planner._by_reach(yard, lot, None)
            got = [sl for _, sl in state._candidates(lot, reach) if state.fillable(sl)]
            assert got == [sl for sl in reach if state.fillable(sl)]

    check()
    parked = [sl for sl in yard.order if state.parked(sl)]
    for sl in parked[::97][:40]:                # 여러 주차장에서 차를 빼고 다른 칸에 세운다
        state.move(sl)
        check()
    assert state.moves


@pytest.mark.parametrize("level", LEVELS)
def test_propose_scored_matches_fresh_evaluate(yard, demo, plan, level):
    """main.run 은 propose_scored 가 고른 안을 평가한 summary 를 그대로 낸다. 다시 평가한 것과 같아야 한다."""
    req = request(demo, level, BUSY)
    moves, assignments, scored = planner.propose_scored(req, yard)
    assert (moves, assignments) == planner.propose(req, yard)
    assert scored is not None
    summary, robots = scored
    assert summary == summary_of(req, yard, plan, moves, assignments)
    default_park = planner.baseline(req, yard, plan)[1]["reserve"]
    assert robots == planner.robots(req, yard, moves, default_park)


def test_propose_scored_none_when_not_scored(yard, demo):
    """옮길 차를 찾지 않는 경우(무대응, 막히는 칸 없음)는 평가하지 않아 None. main.run 이 직접 평가한다."""
    assert planner.propose_scored(request(demo, "NONE", BUSY), yard) == ([], [], None)
    assert planner.propose_scored(request(demo, "LARGE", kind="AMR_FAULT"), yard) == ([], [], None)
