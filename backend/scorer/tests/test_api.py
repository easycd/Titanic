"""계산 서버 API 가 명세 4절(M3 → M4, M7 → M8)대로 답하는지 본다.

요청은 시연용 데이터(data/demo/initial_yard.json, events.json)로 만든다. 명세 예시 M3 는 아직 develop 에 없어서 쓰지 않는다.
"""
import copy
import json
from pathlib import Path

import pytest
from fastapi.testclient import TestClient

from app.main import app

DEMO = Path(__file__).resolve().parents[1] / "data" / "demo"
LEVELS = ["NONE", "SMALL", "MEDIUM", "LARGE"]
SUMMARY_KEYS = {"relocations", "out_of_order", "blocked", "load_time_s", "exit_wait_avg_s", "exit_wait_max_s", "departures", "moved"}
NULLABLE = set()   # 계산 서버가 셈하지 못하면 null 이어도 된다 (api.md, 9efae03). 이 계산 서버는 출구 대기와 AMR 이동 거리를 셈한다 (C-04)
EXAMPLE = Path(__file__).resolve().parents[3] / "docs" / "dashboard" / "examples" / "order_request.json"   # develop 의 Unreal 요청 예시


@pytest.fixture(scope="module")
def client():
    return TestClient(app)


@pytest.fixture(scope="module")
def m3():
    state = json.loads((DEMO / "initial_yard.json").read_text(encoding="utf-8"))
    events = json.loads((DEMO / "events.json").read_text(encoding="utf-8"))
    return dict(level="NONE", base_s=state["base_s"], yard=state["yard"], events=[events["events"][0]])


def test_health(client):
    r = client.get("/health")
    assert r.status_code == 200
    assert r.json()["layout_slots"] == 12150


@pytest.mark.parametrize("level", LEVELS)
def test_evaluate_shape(client, m3, level):
    r = client.post("/evaluate", json=dict(m3, level=level))
    assert r.status_code == 200, r.text
    body = r.json()
    assert body["level"] == level
    assert SUMMARY_KEYS <= set(body["summary"])
    assert all(isinstance(body["summary"][k], int) for k in SUMMARY_KEYS - NULLABLE)
    assert all(k in body["summary"] and body["summary"][k] is None for k in NULLABLE)   # 빠지지 않고 null
    assert isinstance(body["moves"], list) and isinstance(body["assignments"], list)
    assert body["scorer_version"].startswith("scorer@")
    assert body["elapsed_ms"] < 2000                    # 단계 하나 2초 이하 (MODEL.md 목표)


def test_none_has_no_moves(client, m3):
    body = client.post("/evaluate", json=m3).json()
    assert body["moves"] == [] and body["summary"]["moved"] == 0


def test_missing_level(client, m3):
    bad = copy.deepcopy(m3)
    del bad["level"]
    r = client.post("/evaluate", json=bad)
    assert r.status_code == 400
    assert r.json()["code"] == "MISSING_FIELD" and r.json()["field"] == "level"


def test_no_events(client, m3):
    r = client.post("/evaluate", json=dict(m3, events=[]))
    assert r.status_code == 400 and r.json()["code"] == "INVALID_FIELD"


def test_token(client, m3, monkeypatch):
    monkeypatch.setenv("SCORER_TOKEN", "secret")
    assert client.post("/evaluate", json=m3).status_code == 401
    assert client.post("/evaluate", json=m3, headers={"X-Scorer-Token": "secret"}).status_code == 200
    assert client.get("/health").status_code == 200        # /health 는 검사하지 않는다


def test_recommend(client, m3):
    results = []
    for level in LEVELS:
        body = client.post("/evaluate", json=dict(m3, level=level)).json()
        results.append(dict(level=level, summary=body["summary"]))
    r = client.post("/recommend", json=dict(events=m3["events"], results=results))
    assert r.status_code == 200
    assert r.json()["level"] in LEVELS and r.json()["reason"]


def _result(level, moved, load_time_s, late=None, not_loaded=None, load_all=None):
    summary = dict(relocations=0, out_of_order=0, blocked=0, load_time_s=load_time_s, exit_wait_avg_s=3, exit_wait_max_s=65,
                   departures=0, moved=moved)
    if load_all is not None:
        summary["load_time_all_s"] = load_all
    if not_loaded is not None:
        summary["not_loaded"] = not_loaded
    if late is not None:
        summary["ships"] = [dict(ship=f"S{i + 1}", planned_s=100, expected_s=100, on_time=i >= late) for i in range(2)]
    return dict(level=level, summary=summary)


@pytest.mark.parametrize("results, want", [
    # 배가 모두 정시인 단계 가운데 옮기는 차가 가장 적은 것
    ([_result("NONE", 0, 900, late=1), _result("SMALL", 30, 800, late=0), _result("MEDIUM", 10, 850, late=0)], "MEDIUM"),
    # 정시인 단계가 없으면 늦는 배가 가장 적은 것, 같으면 선적이 빨리 끝나는 것
    ([_result("NONE", 0, 900, late=2), _result("SMALL", 30, 700, late=1), _result("MEDIUM", 10, 650, late=1)], "MEDIUM"),
    # 늦는 배가 같으면 못 싣는 차가 적은 것. 덜 실어 선적이 빨리 끝나는 무대응을 고르지 않는다 (B1 끝까지 폐쇄)
    ([_result("NONE", 0, 600, late=1, not_loaded=924), _result("SMALL", 0, 700, late=1, not_loaded=706),
      _result("MEDIUM", 0, 700, late=1, not_loaded=706)], "SMALL"),
    # 배 정보가 없으면 선적이 가장 빨리 끝나는 것
    ([_result("NONE", 0, 900), _result("SMALL", 30, 700), _result("LARGE", 90, 700)], "SMALL"),
])
def test_recommend_rule(client, results, want):
    """가짜 계산 서버(PR #8)와 같은 차례로 고른다."""
    r = client.post("/recommend", json=dict(events=[], results=results))
    assert r.status_code == 200 and r.json()["level"] == want


@pytest.mark.parametrize("results, want, has, lacks", [
    # 모든 단계가 같으면(출고 지연) 무대응. 같은데도 "늦는 배가 가장 적은 단계"라고 쓰지 않는다
    ([_result(lv, 0, 237666, late=1) for lv in LEVELS], "NONE", ["나아지지 않아"], ["가장 적은"]),
    # 늦는 배는 같고 선적만 7분 당겨지면(AMR 고장 SMALL) 당겨진 것을 이유로 쓰되, 한 시간 안이라 숫자는 내세우지 않는다
    ([_result("NONE", 0, 238621, late=1)] + [_result(lv, 0, 238200, late=1) for lv in ("SMALL", "MEDIUM", "LARGE")],
     "SMALL", ["선적이 조금 일찍", "그래도 1척은 늦습니다"], ["가장 적은", "옮깁니다", "7분"]),
    # 못 싣는 차가 줄고 더 싣느라 선적이 늦게 끝나면(B1 끝까지 MEDIUM) 둘 다 쓴다
    ([_result("NONE", 0, 178505, late=2, not_loaded=924), _result("SMALL", 93, 186483, late=2, not_loaded=613),
      _result("MEDIUM", 758, 234430, late=1, not_loaded=46), _result("LARGE", 758, 234430, late=1, not_loaded=46)],
     "MEDIUM", ["2척에서 1척", "924대에서 46대", "15.5시간 늦게", "758대를 옮기고"], []),
    # 무대응도 정시면 바꾸지 않는다
    ([_result(lv, 0, 232763, late=0) for lv in LEVELS], "NONE", ["무대응으로도"], []),
])
def test_recommend_reason(client, results, want, has, lacks):
    """이유는 무대응과 견줘 실제로 가른 것을 쓴다 (2026-12-22, 숫자는 10:00 시연 이벤트의 계산값)."""
    body = client.post("/recommend", json=dict(events=[], results=results)).json()
    assert body["level"] == want
    assert all(s in body["reason"] for s in has), body["reason"]
    assert not any(s in body["reason"] for s in lacks), body["reason"]


def test_recommend_reason_uses_measured_ship(client):
    """고르기는 두 배(load_time_all_s)로 하되, 문장의 선적 시간은 잰 배(load_time_s)로 쓴다.
    대시보드 카드의 단축 시간(무대응 load_time_s - 단계 load_time_s)과 숫자가 맞아야 한다 (2026-12-24)"""
    results = [_result("NONE", 0, 100000, late=1, load_all=240000), _result("SMALL", 0, 92800, late=1, load_all=239000),
               _result("MEDIUM", 0, 92800, late=1, load_all=239500)]
    body = client.post("/recommend", json=dict(events=[], results=results)).json()
    assert body["level"] == "SMALL"                     # 두 배 기준으로 고른다
    assert "2.0시간 일찍" in body["reason"], body["reason"]   # 잰 배: 100000 - 92800 = 2시간
    assert "조금" not in body["reason"], body["reason"]       # 두 배 기준이면 1000초라 "조금"


B1_HALF = [dict(type="ZONE_CLOSED", target="B1", amount=0.5, start_s=57600, duration_s=43200)]


@pytest.mark.parametrize("events, has, lacks", [
    # B1 50% 12시간: 차를 안 옮겨도 대응안이면 곧 닫힐 칸에 새 차를 세우지 않아 제때 떠난다. 그 까닭을 쓴다
    (B1_HALF, ["곧 닫힐 칸에 새 차를 세우지 않아", "무대응이면 1척이 늦습니다"], ["가장 적습니다"]),
    # 구역 폐쇄가 아니면 그 까닭을 쓰지 않는다
    ([], ["가장 적습니다(0대)"], ["곧 닫힐 칸"]),
])
def test_recommend_reason_zone_no_moves(client, events, has, lacks):
    results = [_result("NONE", 0, 238176, late=1)] + [_result(lv, 0, 232776, late=0) for lv in ("SMALL", "MEDIUM", "LARGE")]
    body = client.post("/recommend", json=dict(events=events, results=results)).json()
    want = "SMALL"
    assert body["level"] == want
    assert all(s in body["reason"] for s in has), body["reason"]
    assert not any(s in body["reason"] for s in lacks), body["reason"]


def test_unreal_example(client):
    """develop 의 api.md 예시 요청(closed_slots 범위 모양, layout, ships[].load_start_s, vehicles[].plan_off_s)을 받는다."""
    m1 = json.loads(EXAMPLE.read_text(encoding="utf-8"))
    r = client.post("/evaluate", json=dict(m1, level="NONE"))
    assert r.status_code == 200, r.text
    assert isinstance(r.json()["summary"]["exit_wait_avg_s"], int)


def test_layout_mismatch(client):
    m1 = json.loads(EXAMPLE.read_text(encoding="utf-8"))
    m1["yard"]["layout"]["hash"] = "0000000000000000"
    r = client.post("/evaluate", json=dict(m1, level="NONE"))
    assert r.status_code == 400 and r.json()["code"] == "LAYOUT_MISMATCH" and r.json()["field"] == "yard.layout"


def test_closed_slots_old_form(client, m3):
    """예전 모양(칸 이름 글자)도 받는다."""
    bad = copy.deepcopy(m3)
    bad["yard"]["closed_slots"] = ["B1-001-1"]
    assert client.post("/evaluate", json=bad).status_code == 200


def test_robots(client, m3):
    """무대응은 robots 를 주지 않는다. AMR 고장의 다른 단계는 주차 조를 고장 난 조 수 × 단계만큼 줄인다 (임시 규칙, app/robots.py)"""
    events = json.loads((DEMO / "events.json").read_text(encoding="utf-8"))["events"]
    fault = [e for e in events if e["type"] == "AMR_FAULT"]
    none = client.post("/evaluate", json=dict(m3, events=fault)).json()
    assert "robots" not in none
    parks = []
    for level in LEVELS[1:]:
        body = client.post("/evaluate", json=dict(m3, level=level, events=fault)).json()
        assert set(body["robots"]) == {"B", "C"}
        parks.append(body["robots"]["B"]["park"])
    assert parks[0] > parks[1] > parks[2] >= 1


def test_none_shared_between_levels(client, m3, monkeypatch):
    """한 주문의 단계들은 무대응 계산을 한 번만 한다 (baseline). 결과는 따로 계산한 것과 같다."""
    from app import baseline, main
    baseline.clear()
    calls = []
    real = main.simple_model.evaluate

    def counting(body, *a, **k):
        if body.get("level") == "NONE" and not k.get("robots_plan") and len(a) <= 1:
            calls.append(1)
        return real(body, *a, **k)

    monkeypatch.setattr(main.simple_model, "evaluate", counting)
    first = client.post("/evaluate", json=dict(m3, level="NONE")).json()
    for level in ("SMALL", "MEDIUM", "LARGE"):
        assert client.post("/evaluate", json=dict(m3, level=level, job_id=level)).status_code == 200
    again = client.post("/evaluate", json=dict(m3, level="NONE", job_id="again")).json()
    assert len(calls) == 1
    assert again["summary"] == first["summary"]


def test_demo_at_1000(client):
    """첫날 10:00 상태(yard_1000.json)에 AMR 고장을 넣으면 S1 이 늦는다. Unreal 무대응 실측 +59분 (backend.md 12-21)."""
    state = json.loads((DEMO / "yard_1000.json").read_text(encoding="utf-8"))
    events = json.loads((DEMO / "events.json").read_text(encoding="utf-8"))["events"]
    amr = [e for e in events if e["type"] == "AMR_FAULT"]
    body = dict(order_id="o-1000", job_id="j-1000", level="NONE", base_s=state["base_s"], yard=state["yard"], events=amr)
    r = client.post("/evaluate", json=body)
    assert r.status_code == 200
    s1 = next(s for s in r.json()["summary"]["ships"] if s["ship"] == "S1")
    assert 30 * 60 < s1["expected_s"] - s1["planned_s"] < 90 * 60


def test_ship_done_s_null_not_dropped(client, m3):
    """못 싣는 차가 남은 배도 ships[] 에 done_s 칸이 null 로 있다. main.run 이 아니라 /evaluate 응답으로 본다 (연창 #49 리뷰)"""
    body = client.post("/evaluate", json=m3).json()
    ships = body["summary"]["ships"]
    assert ships and all("done_s" in s for s in ships)
    assert body["summary"]["not_loaded"] > 0 and any(s["done_s"] is None for s in ships)


def test_bad_amr_target(client, m3):
    """AMR 번호가 아닌 값은 계산하지 않고 400 으로 돌려준다 (예전에는 500)."""
    body = dict(m3, events=[dict(type="AMR_FAULT", targets=["AMR-B05", "6"], start_s=m3["base_s"], duration_s=21600)])
    r = client.post("/evaluate", json=body)
    assert r.status_code == 400 and r.json()["code"] == "INVALID_FIELD"


def test_exit_wait_grows_with_fewer_park_pairs():
    """출구 대기 (C-04): 주차 조를 줄이면 늘어난다. Unreal 측정은 B 15·C 8 → 평균 3초, B 10·C 6 → 229초 (api.md).
    모형은 0초 → 수십 초로, 방향은 같고 크기는 작다 (MODEL.md)."""
    from app.main import get_plan, get_yard, simple_model
    state = json.loads((DEMO / "initial_yard.json").read_text(encoding="utf-8"))
    req = dict(base_s=0, yard=state["yard"], events=[], level="NONE")
    plan, yard = get_plan("production_plan.csv"), get_yard()
    full, _ = simple_model.evaluate(req, plan, yard=yard)
    fewer, _ = simple_model.evaluate(req, plan, yard=yard, robots_plan={"B": {"park": 10}, "C": {"park": 6}})
    assert full["exit_wait_avg_s"] <= 10
    assert fewer["exit_wait_avg_s"] > full["exit_wait_avg_s"] and fewer["exit_wait_max_s"] >= fewer["exit_wait_avg_s"]


@pytest.mark.parametrize("event, field", [
    (dict(type="DELIVERY_DELAY", count=38, delay_s=7200), "target"),
    (dict(type="DELIVERY_DELAY", target="F2", delay_s=7200), "count"),
    (dict(type="DELIVERY_DELAY", target="F2", count=38), "delay_s"),
    (dict(type="ZONE_CLOSED", amount=0.5, duration_s=43200), "target"),
    (dict(type="AMR_FAULT", duration_s=21600), "targets"),
    (dict(type="AMR_FAULT", targets=[], duration_s=21600), "targets"),
    (dict(type="SHIP_DELAY", delay_s=21600), "target"),
    (dict(type="SHIP_DELAY", target="S1"), "delay_s"),
])
def test_event_required_fields(client, m3, event, field):
    """종류마다 꼭 있어야 하는 칸이 빠지면 400 MISSING_FIELD (예전에는 출고 지연이 500)."""
    body = dict(m3, events=[dict(event, start_s=m3["base_s"])])
    r = client.post("/evaluate", json=body)
    assert r.status_code == 400
    assert r.json()["code"] == "MISSING_FIELD" and r.json()["field"] == f"events[0].{field}"
