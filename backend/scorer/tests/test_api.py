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
NULLABLE = {"exit_wait_avg_s", "exit_wait_max_s", "amr_distance_m"}   # 계산 서버가 셈하지 못하면 null (api.md, 9efae03)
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


def _result(level, moved, load_time_s, late=None):
    summary = dict(relocations=0, out_of_order=0, blocked=0, load_time_s=load_time_s, exit_wait_avg_s=3, exit_wait_max_s=65,
                   departures=0, moved=moved)
    if late is not None:
        summary["ships"] = [dict(ship=f"S{i + 1}", planned_s=100, expected_s=100, on_time=i >= late) for i in range(2)]
    return dict(level=level, summary=summary)


@pytest.mark.parametrize("results, want", [
    # 배가 모두 정시인 단계 가운데 옮기는 차가 가장 적은 것
    ([_result("NONE", 0, 900, late=1), _result("SMALL", 30, 800, late=0), _result("MEDIUM", 10, 850, late=0)], "MEDIUM"),
    # 정시인 단계가 없으면 늦는 배가 가장 적은 것, 같으면 선적이 빨리 끝나는 것
    ([_result("NONE", 0, 900, late=2), _result("SMALL", 30, 700, late=1), _result("MEDIUM", 10, 650, late=1)], "MEDIUM"),
    # 배 정보가 없으면 선적이 가장 빨리 끝나는 것
    ([_result("NONE", 0, 900), _result("SMALL", 30, 700), _result("LARGE", 90, 700)], "SMALL"),
])
def test_recommend_rule(client, results, want):
    """가짜 계산 서버(PR #8)와 같은 차례로 고른다."""
    r = client.post("/recommend", json=dict(events=[], results=results))
    assert r.status_code == 200 and r.json()["level"] == want


def test_unreal_example(client):
    """develop 의 api.md 예시 요청(closed_slots 범위 모양, layout, ships[].load_start_s, vehicles[].plan_off_s)을 받는다."""
    m1 = json.loads(EXAMPLE.read_text(encoding="utf-8"))
    r = client.post("/evaluate", json=dict(m1, level="NONE"))
    assert r.status_code == 200, r.text
    assert r.json()["summary"]["exit_wait_avg_s"] is None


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
