"""계산 서버(우린 님 PR #10, 254be48)와 같은 양식, 그리고 재원 님 답(PR #8 "팀이 정할 것" 2번)의 선적 시간과 LARGE 상한."""

from __future__ import annotations

import copy

import pytest

from app.yard import canonical
from conftest import load_dashboard_example
from test_moves import check, closed_slots, evaluate
from yardgen import make_m3

LEVELS = ["NONE", "SMALL", "MEDIUM", "LARGE"]
NULLABLE = {"exit_wait_avg_s", "exit_wait_max_s"}


# ---------------------------------------------------------------- 양식 (PR #10)

def test_layout_hash_matches_api_example(yard):
    """layout.json 으로 Unreal 과 같은 방법으로 셈한 판 hash 가 api.md 예시(계산 서버의 yard_slots.csv 로 셈한 값)와 같다."""
    lay = load_dashboard_example("order_request.json")["yard"]["layout"]
    assert (yard.count(), yard.layout_hash) == (lay["slots"], lay["hash"]) == (12150, "54e623adc5deb644")


@pytest.mark.parametrize("level", LEVELS)
def test_unreal_example_with_level_is_200(client, yard, level):
    """develop 의 docs/dashboard/examples/order_request.json 에 level 만 붙여 보낸다.
    closed_slots 범위 모양, layout, ships[].load_start_s, vehicles[].plan_off_s 가 들어 있다."""
    body = dict(load_dashboard_example("order_request.json"), level=level)
    r = client.post("/evaluate", json=body)
    assert r.status_code == 200, r.text
    got = r.json()
    assert all(k in got["summary"] and got["summary"][k] is None for k in NULLABLE)   # 빠지지 않고 null
    check(yard, body, got)


def test_layout_mismatch_is_400(client):
    body = dict(load_dashboard_example("order_request.json"), level="NONE")
    body["yard"]["layout"]["hash"] = "0000000000000000"
    r = client.post("/evaluate", json=body)
    assert r.status_code == 400
    assert r.json()["code"] == "LAYOUT_MISMATCH" and r.json()["field"] == "yard.layout"
    body["yard"]["layout"] = {"slots": 12149, "hash": "54e623adc5deb644"}               # 칸 수가 달라도
    assert client.post("/evaluate", json=body).json()["code"] == "LAYOUT_MISMATCH"
    body["yard"]["layout"] = {"slots": 12150, "hash": "54E623ADC5DEB644"}               # 대문자는 같은 값
    assert client.post("/evaluate", json=body).status_code == 200


def test_without_layout_field_is_not_checked(client):
    body = dict(load_dashboard_example("order_request.json"), level="NONE")
    del body["yard"]["layout"]
    assert client.post("/evaluate", json=body).status_code == 200


def test_bad_closed_range_is_400(client):
    body = dict(load_dashboard_example("order_request.json"), level="NONE")
    body["yard"]["closed_slots"] = [{"zone": "B5", "columns": [1], "until_s": None}]
    r = client.post("/evaluate", json=body)
    assert r.status_code == 400 and r.json()["field"].startswith("yard.closed_slots[0]")


def test_closed_slots_old_form_still_accepted(client, yard):
    body = make_m3(yard, "MEDIUM", fill=0.3, zone="B3")
    body["events"] = [{"type": "AMR_FAULT", "targets": ["AMR-B17"], "start_s": body["base_s"], "duration_s": 600}]
    target = next(s["slot"] for s in body["yard"]["slots"] if s["state"] == "occupied" and s["slot"].startswith("B2"))
    body["yard"]["closed_slots"] = [target]
    got = evaluate(client, body)
    assert target in {canonical(m["from_slot"]) for m in got["moves"]}
    check(yard, body, got)


# ---------------------------------------------------------------- 범위 모양으로 닫힌 구역의 재배치

def _range_body(yard, level: str, zone: str = "B3", until: str = "later", **kw) -> dict:
    """ZONE_CLOSED 이벤트 대신 closed_slots 범위 모양으로 구역 전체를 닫은 요청."""
    body = make_m3(yard, level, fill=0.3, zone=zone, **kw)
    cols = [c.number for c in yard.zone_columns(zone)]
    base = body["base_s"]
    until_s = {"later": base + 21600, "end": None, "past": base - 1}[until]
    body["yard"]["closed_slots"] = [{"zone": zone, "columns": [cols[0], cols[-1]], "until_s": until_s}]
    body["events"] = [{"type": "AMR_FAULT", "targets": ["AMR-B17"], "start_s": base, "duration_s": 600}]
    return body


@pytest.mark.parametrize("level", LEVELS)
def test_range_closure_moves_like_zone_event(client, yard, level):
    """같은 구역을 범위 모양으로 닫으면 ZONE_CLOSED 이벤트로 닫은 것과 같은 차를 옮긴다."""
    by_event = evaluate(client, make_m3(yard, level, fill=0.3, zone="B3"))
    body = _range_body(yard, level)
    by_range = evaluate(client, body)
    assert [m["vin"] for m in by_range["moves"]] == [m["vin"] for m in by_event["moves"]]
    assert {a["vin"] for a in by_range["assignments"]} == {a["vin"] for a in by_event["assignments"]}
    check(yard, body, by_range)


def test_range_closure_only_the_given_columns(client, yard):
    """열 범위만 닫는다. 범위 밖 열의 차는 옮기지 않고, 옮겨 갈 칸도 범위 안에 두지 않는다."""
    body = _range_body(yard, "MEDIUM")
    cols = [c.number for c in yard.zone_columns("B3")]
    half = cols[len(cols) // 2]
    body["yard"]["closed_slots"][0]["columns"] = [half, cols[0]]                   # 거꾸로 적어도 된다
    closed = closed_slots(yard, body)
    got = evaluate(client, body)
    assert got["moves"]
    assert all(canonical(m["from_slot"]) in closed or _front_of_closed(yard, body, m) for m in got["moves"])
    assert all(int(canonical(m["from_slot"]).split("-")[1]) <= half for m in got["moves"])
    check(yard, body, got)


def _front_of_closed(yard, body, move) -> bool:
    col, i = yard.locate(canonical(move["from_slot"]))
    return any(col.slots[j] in closed_slots(yard, body) for j in col.behind(i))


def test_range_closure_already_open_is_ignored(client, yard):
    got = evaluate(client, _range_body(yard, "MEDIUM", until="past"))
    assert got["moves"] == [] and got["assignments"] == []


def test_range_closure_to_the_end_is_late(client, yard):
    """until_s 가 null 이면 끝까지 닫혀 있다. 무대응이면 남은 차를 출항까지 싣지 못한다."""
    body = _range_body(yard, "NONE", until="end", ordered=True)
    got = evaluate(client, body)
    s1 = got["summary"]["ships"][0]
    assert not s1["on_time"] and got["summary"]["out_of_order"] > 0


# ---------------------------------------------------------------- 선적 시간: 배마다 시간당 선적 대수 상한

def _load_time(client, body) -> int:
    return evaluate(client, body)["summary"]["load_time_s"]


def test_load_time_does_not_divide_by_robots(client, yard):
    body = make_m3(yard, "NONE", fill=0.2, zone="B3")
    few = copy.deepcopy(body)
    few["yard"]["robots"] = {"B": 2, "C": 1}
    assert _load_time(client, body) == _load_time(client, few)


def test_load_time_follows_hourly_rate(client, yard, monkeypatch):
    body = make_m3(yard, "NONE", fill=0.2, zone="B3", duration_s=600)
    base = _load_time(client, body)                                               # 임시값 300대/시간
    monkeypatch.setenv("FAKE_LOAD_RATE_PER_H", "600")
    faster = _load_time(client, body)
    monkeypatch.setenv("FAKE_LOAD_RATE_PER_H", "150")
    slower = _load_time(client, body)
    assert slower > base > faster
    n = len(body["yard"]["vehicles"])
    assert abs(slower - base - n * (3600 / 150 - 3600 / 300)) < 3600              # 대수 × 간격 차이만큼 늘어난다


def test_rate_per_ship(client, yard, monkeypatch):
    """S2 만 느리게 하면 S1 출항 예상은 그대로이고 S2 만 늦어진다."""
    body = make_m3(yard, "NONE", fill=0.2, zone="B3", duration_s=600)
    before = evaluate(client, body)["summary"]["ships"]
    monkeypatch.setenv("FAKE_LOAD_RATE_PER_H", "S2=20,300")
    after = evaluate(client, body)["summary"]["ships"]
    assert after[0] == before[0]
    assert after[1]["expected_s"] > before[1]["expected_s"]


def test_load_start_s_is_respected(client, yard):
    """배의 선적 시작 시각 전에는 싣지 않는다."""
    body = make_m3(yard, "NONE", fill=0.05, zone="B3", duration_s=600)
    s2 = body["yard"]["ships"][1]
    late = copy.deepcopy(body)
    late["yard"]["ships"][1]["load_start_s"] = s2["departure_s"] - 600
    assert _load_time(client, late) > _load_time(client, body)
    assert _load_time(client, late) >= s2["departure_s"] - 600 - body["base_s"]


def test_bad_rate_setting_falls_back(client, yard, monkeypatch):
    body = make_m3(yard, "NONE", fill=0.2, zone="B3")
    base = _load_time(client, body)
    monkeypatch.setenv("FAKE_LOAD_RATE_PER_H", "빠르게,-5,S1=0")
    assert _load_time(client, body) == base


# ---------------------------------------------------------------- LARGE: 더 옮기는 대수는 MEDIUM 에서 옮긴 대수까지

@pytest.mark.parametrize("zone,fill", [("B3", 0.3), ("B2", 0.6), ("C1", 0.5)])
def test_large_extra_up_to_medium_moved(client, yard, zone, fill):
    medium = evaluate(client, make_m3(yard, "MEDIUM", fill=fill, zone=zone))
    body = make_m3(yard, "LARGE", fill=fill, zone=zone)
    large = evaluate(client, body)
    extra = len(large["moves"]) - len(medium["moves"])
    assert 0 <= extra <= len(medium["moves"])
    check(yard, body, large)


def test_large_extra_env_overrides(client, yard, monkeypatch):
    medium = evaluate(client, make_m3(yard, "MEDIUM", fill=0.6, zone="B2"))
    monkeypatch.setenv("FAKE_LARGE_MAX_EXTRA", "5")
    large = evaluate(client, make_m3(yard, "LARGE", fill=0.6, zone="B2"))
    assert len(medium["moves"]) < len(large["moves"]) <= len(medium["moves"]) + 5     # 앞 차를 함께 옮기는 것도 센다
