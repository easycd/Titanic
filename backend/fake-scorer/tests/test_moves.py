"""moves 와 assignments 가 backend.md 의 "재배치의 조건"을 지키는지, 단계 규칙이 Unreal 가짜 응답과 같은지 본다.

check() 는 계산 코드와 따로, 받은 차례대로 한 건씩 옮겨 보며 조건을 검사한다.
"""

from __future__ import annotations

import copy
import math
import time

import pytest

from app.yard import canonical, parse_slot
from conftest import load_dashboard_example
from yardgen import make_m3

LEVELS = ["NONE", "SMALL", "MEDIUM", "LARGE"]


def closed_slots(yard, m3: dict) -> set[str]:
    """사용 불가 칸. closed_slots 의 범위 모양 {zone, columns, until_s}(base_s 전에 풀린 것은 뺀다)과 칸 이름 글자, ZONE_CLOSED."""
    out = set()
    for c in m3["yard"].get("closed_slots", []):
        if isinstance(c, str):
            out.add(canonical(c))
        elif c.get("until_s") is None or c["until_s"] > m3["base_s"]:
            lo, hi = sorted(c["columns"])
            out.update(sid for col in yard.zone_columns(c["zone"]) if lo <= col.number <= hi for sid in col.slots)
    for e in m3["events"]:
        if e["type"] == "ZONE_CLOSED":
            cols = yard.zone_columns(e["target"])
            ratio = 1.0 if e.get("amount") is None else e["amount"]
            for c in cols[: math.ceil(len(cols) * ratio - 1e-9)]:
                out.update(c.slots)
    return out


def check(yard, m3: dict, got: dict) -> None:
    occupied = {canonical(s["slot"]): s["vin"] for s in m3["yard"]["slots"] if s["state"] == "occupied"}
    reserved = {canonical(s["slot"]): s["vin"] for s in m3["yard"]["slots"] if s["state"] == "reserved"}
    closed = closed_slots(yard, m3)
    closed_zones = {e["target"] for e in m3["events"] if e["type"] == "ZONE_CLOSED"}
    used_to: set[str] = set()
    moved: set[str] = set()

    def filled(sid: str) -> bool:
        return sid in occupied or sid in reserved

    assert [m["order"] for m in got["moves"]] == list(range(1, len(got["moves"]) + 1)), "order 는 1부터 차례대로"
    for m in got["moves"]:
        frm, to, vin = canonical(m["from_slot"]), canonical(m["to_slot"]), m["vin"]
        where = f"order {m['order']} {vin} {frm}→{to}"
        assert vin not in moved, f"{where}: 같은 차가 두 번"
        assert to not in used_to, f"{where}: 같은 칸이 두 번"
        assert occupied.get(frm) == vin, f"{where}: 그 칸에 서 있는 차가 아니다 (reserved 는 assignments 로)"
        assert parse_slot(frm)[0] == parse_slot(to)[0], f"{where}: 다른 주차장으로 옮긴다"
        assert to in yard.where, f"{where}: 없는 칸"
        assert to not in closed and parse_slot(to)[1] not in closed_zones, f"{where}: 사용 불가 칸"
        assert not filled(to), f"{where}: 이미 차가 있거나 배정된 칸"
        col, i = yard.locate(frm)
        blocking = [col.slots[j] for j in col.front_of(i) if col.slots[j] in occupied]
        assert not blocking, f"{where}: 앞이 막혀 꺼낼 수 없다 ({blocking})"
        del occupied[frm]
        col, i = yard.locate(to)
        assert all(filled(col.slots[j]) for j in col.behind(i)), f"{where}: 안쪽이 비어 있다"
        assert not any(filled(col.slots[j]) for j in col.front_of(i)), f"{where}: 앞에 차가 있어 들어갈 수 없다"
        occupied[to] = vin
        used_to.add(to)
        moved.add(vin)

    slot_of_reserved = {v: s for s, v in reserved.items()}
    for a in got["assignments"]:
        slot = canonical(a["slot"])
        assert a.get("vin") or a.get("seq") is not None
        assert slot in yard.where and slot not in closed and parse_slot(slot)[1] not in closed_zones
        assert slot not in occupied and slot not in used_to, f"{slot}: 이미 쓰는 칸"
        if a.get("vin") in slot_of_reserved:
            reserved.pop(slot_of_reserved[a["vin"]])
        col, i = yard.locate(slot)
        assert all(filled(col.slots[j]) for j in col.behind(i)), f"{slot}: 안쪽이 비어 있다"
        assert not any(filled(col.slots[j]) for j in col.front_of(i)), f"{slot}: 앞에 차가 있다"
        reserved[slot] = a.get("vin") or str(a.get("seq"))
        used_to.add(slot)


def evaluate(client, body):
    r = client.post("/evaluate", json=body)
    assert r.status_code == 200, r.text
    return r.json()


# ---------------------------------------------------------------- 조건

@pytest.mark.parametrize("level", LEVELS)
def test_spec_example_keeps_conditions(client, yard, m3, level):
    body = dict(m3, level=level)
    check(yard, body, evaluate(client, body))


@pytest.mark.parametrize("level", LEVELS)
def test_dashboard_example_keeps_conditions(client, yard, level):
    """docs/dashboard/examples/order_request.json (M1) 에 level 을 더해 M3 로 쓴다. A4 에 차가 둘 있다."""
    body = dict(load_dashboard_example("order_request.json"), level=level)
    got = evaluate(client, body)
    check(yard, body, got)
    if level != "NONE":
        # A4-012-3 은 앞의 A4-012-4 를 먼저 옮겨야 꺼낼 수 있다
        assert [m["from_slot"] for m in got["moves"]] == ["A4-012-4", "A4-012-3"]
        assert all(m["to_slot"].startswith("A") for m in got["moves"])


@pytest.mark.parametrize("level", LEVELS)
@pytest.mark.parametrize("zone,amount", [("B3", 1.0), ("A4", 0.5), ("C2", 0.75)])
def test_busy_yard_keeps_conditions(client, yard, level, zone, amount):
    body = make_m3(yard, level, fill=0.7, zone=zone, amount=amount)
    check(yard, body, evaluate(client, body))


def test_closed_slots_are_avoided(client, yard):
    body = make_m3(yard, "MEDIUM", fill=0.05, zone="A4", seed=3)
    target = evaluate(client, body)["moves"][0]["to_slot"]
    body["yard"]["closed_slots"] = [target]
    got = evaluate(client, body)
    check(yard, body, got)
    assert target not in {m["to_slot"] for m in got["moves"]}


# ---------------------------------------------------------------- 단계 규칙 (Unreal 가짜 응답과 같은 규칙)

def _closed_cars(yard, body):
    closed = closed_slots(yard, body)
    return {s["vin"] for s in body["yard"]["slots"] if s["state"] == "occupied" and canonical(s["slot"]) in closed}


def test_small_moves_cars_of_first_ship(client, yard):
    body = make_m3(yard, "SMALL", fill=0.3, zone="B3")
    ship = {v["vin"]: v["ship"] for v in body["yard"]["vehicles"]}
    got = evaluate(client, body)
    s1 = {v for v in _closed_cars(yard, body) if ship[v] == "S1"}
    moved = {m["vin"] for m in got["moves"]}
    assert s1 <= moved
    # 나머지는 S1 차의 앞을 막아 함께 옮긴 차뿐이다
    assert all(canonical(m["from_slot"]) in closed_slots(yard, body) for m in got["moves"])
    assert got["assignments"] == []


def test_medium_moves_whole_zone_and_reassigns_incoming(client, yard):
    body = make_m3(yard, "MEDIUM", fill=0.3, zone="B3")
    got = evaluate(client, body)
    assert {m["vin"] for m in got["moves"]} == _closed_cars(yard, body)
    closed = closed_slots(yard, body)
    incoming = {s["vin"] for s in body["yard"]["slots"] if s["state"] == "reserved" and canonical(s["slot"]) in closed}
    assert incoming and {a["vin"] for a in got["assignments"]} == incoming


def test_large_adds_cars_from_other_zones_of_same_lot(client, yard):
    medium = evaluate(client, make_m3(yard, "MEDIUM", fill=0.3, zone="B3"))
    large = evaluate(client, make_m3(yard, "LARGE", fill=0.3, zone="B3"))
    assert len(large["moves"]) > len(medium["moves"])
    assert {m["vin"] for m in medium["moves"]} <= {m["vin"] for m in large["moves"]}
    assert all(m["from_slot"].startswith("B") for m in large["moves"])


def test_large_extra_is_capped(client, yard, monkeypatch):
    monkeypatch.setenv("FAKE_LARGE_MAX_EXTRA", "0")
    medium = evaluate(client, make_m3(yard, "MEDIUM", fill=0.3, zone="B3"))
    large = evaluate(client, make_m3(yard, "LARGE", fill=0.3, zone="B3"))
    assert len(large["moves"]) == len(medium["moves"])


@pytest.mark.parametrize("event", [
    {"type": "AMR_FAULT", "targets": ["AMR-B17", "AMR-B18"], "start_s": 138730, "duration_s": 7200},
    {"type": "DELIVERY_DELAY", "target": "F2", "count": 38, "delay_s": 7200, "start_s": 138730},
])
def test_amr_fault_and_delivery_delay_have_no_moves(client, yard, event):
    """AMR 고장과 출고 지연에는 옮기는 차가 없고, 무대응과 같은 숫자의 카드를 준다."""
    base = make_m3(yard, "NONE", fill=0.3)
    base["events"] = [event]
    results = [evaluate(client, dict(base, level=lv)) for lv in LEVELS]
    assert all(r["moves"] == [] and r["assignments"] == [] for r in results)
    assert all(r["summary"] == results[0]["summary"] for r in results)


def test_zone_closed_story_and_recommendation(client, yard):
    """안쪽에 먼저 실을 차가 선 야적장. 무대응이면 S1 이 늦고, 대응하면 정시. 추천은 정시인 단계 가운데 moved 최소."""
    results = []
    for lv in LEVELS:
        got = evaluate(client, make_m3(yard, lv, fill=0.08, zone="B3", ordered=True, duration_s=43200))
        results.append({"level": lv, "summary": got["summary"]})
    by = {r["level"]: r["summary"] for r in results}
    assert not by["NONE"]["ships"][0]["on_time"]
    assert by["NONE"]["ships"][0]["expected_s"] > by["NONE"]["ships"][0]["planned_s"]
    assert all(s["on_time"] for s in by["MEDIUM"]["ships"])
    assert by["NONE"]["load_time_s"] > by["MEDIUM"]["load_time_s"]
    assert by["NONE"]["moved"] == 0 < by["SMALL"]["moved"] < by["MEDIUM"]["moved"] < by["LARGE"]["moved"]
    on_time = [r for r in results if all(s["on_time"] for s in r["summary"]["ships"])]
    expected = min(on_time, key=lambda r: r["summary"]["moved"])["level"]
    assert client.post("/recommend", json={"events": [], "results": results}).json()["level"] == expected


def test_closed_to_the_end_is_late(client, yard):
    got = evaluate(client, make_m3(yard, "NONE", fill=0.08, zone="B3", ordered=True, duration_s=None))
    s1 = got["summary"]["ships"][0]
    assert not s1["on_time"] and s1["expected_s"] > s1["planned_s"]


def test_same_input_same_answer(client, yard):
    body = make_m3(yard, "LARGE", fill=0.5, zone="B2")
    assert evaluate(client, body) | {"elapsed_ms": 0} == evaluate(client, copy.deepcopy(body)) | {"elapsed_ms": 0}


def test_three_digit_or_short_column_names(client, yard):
    """명세 예시는 `C2-14-1` 처럼 열을 두 자리로도 쓴다. 받은 이름은 그대로 돌려주고, 새 칸은 Unreal 모양으로 준다."""
    body = load_dashboard_example("order_request.json")
    for s in body["yard"]["slots"]:
        s["slot"] = s["slot"].replace("-012-", "-12-")
    got = evaluate(client, dict(body, level="MEDIUM"))
    assert [m["from_slot"] for m in got["moves"]] == ["A4-12-4", "A4-12-3"]
    assert all(len(m["to_slot"].split("-")[1]) == 3 for m in got["moves"])


def test_without_layout_answers_empty_moves(client, m3, monkeypatch):
    import app.main as main
    monkeypatch.setattr(main, "get_yard", lambda: None)
    got = client.post("/evaluate", json=dict(load_dashboard_example("order_request.json"), level="MEDIUM")).json()
    assert got["moves"] == [] and got["assignments"] == []


def test_full_yard_is_fast_enough(client, yard):
    """12,150칸의 70% 가 찬 상태. Unreal 은 30초 안에 네 단계를 기다린다."""
    body = make_m3(yard, "LARGE", fill=0.7, zone="B4")
    t = time.perf_counter()
    got = evaluate(client, body)
    assert time.perf_counter() - t < 10
    check(yard, body, got)


# ---------------------------------------------------------------- 검사기 자체

def test_checker_rejects_spec_example_moves(yard, m3, m4):
    """M4 예시는 앞 차(B3-117-1)를 먼저 옮기고 B3-117-2 를 옮긴다(docs/specs 9bd9425). 앞 차를 옮기는 건을 빼면
    B3-117-2 는 앞의 B3-117-1 에 차가 있어 꺼낼 수 없다. 검사기가 이것을 잡아야 한다."""
    inner = [dict(m, order=1) for m in m4["moves"] if canonical(m["from_slot"]) == "B3-117-2"]
    assert inner, "M4 예시에 B3-117-2 를 옮기는 건이 없다"
    with pytest.raises(AssertionError, match="앞이 막혀"):
        check(yard, m3, {"moves": inner, "assignments": []})


def test_checker_rejects_dashboard_example_small(yard):
    """docs/dashboard/examples/order_result.json 의 SMALL 은 A4-012-3 만 옮기는데, 앞에 A4-012-4 가 있다."""
    body = load_dashboard_example("order_request.json")
    small = next(j for j in load_dashboard_example("order_result.json")["jobs"] if j["level"] == "SMALL")
    with pytest.raises(AssertionError, match="앞이 막혀"):
        check(yard, body, small)


@pytest.mark.parametrize("bad,match", [
    ({"to_slot": "B1-001-1"}, "다른 주차장"),
    ({"to_slot": "A4-020-1"}, "사용 불가"),
    ({"to_slot": "A3-001-4"}, "안쪽이 비어"),
])
def test_checker_rejects_broken_moves(client, yard, bad, match):
    body = dict(load_dashboard_example("order_request.json"), level="MEDIUM")
    got = evaluate(client, body)
    got["moves"][0].update(bad)
    with pytest.raises(AssertionError, match=match):
        check(yard, body, got)
