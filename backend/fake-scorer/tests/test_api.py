"""주소마다 명세 예시로 확인한다. /evaluate: M3 → M4, /recommend: M7 → M8."""

from __future__ import annotations

import copy

import pytest

from shape import same_shape
from yardgen import make_m3

LEVELS = ["NONE", "SMALL", "MEDIUM", "LARGE"]

# 명세 6.4 에서 "제안" 으로 적힌 요약 숫자. 대시보드가 쓰므로 함께 보낸다
M4_EXTRA = {"$.summary": {"ships", "amr_work_s", "amr_distance_m"},
            "$.assignments[]": {"vin"}}          # 6.3: 칸 배정은 `vin` 또는 `seq`
M4_OPTIONAL = {"$.assignments[]": {"seq"}}
# 셈하지 않는 칸. 계산 서버(PR #10)처럼 빠지지 않고 null (api.md, 9efae03)
NULLABLE = {"exit_wait_avg_s", "exit_wait_max_s"}
M4_NULLABLE = {"$.summary": NULLABLE}


def test_health(client):
    r = client.get("/health")
    assert r.status_code == 200
    assert r.json()["status"] == "ok"


@pytest.mark.parametrize("level", LEVELS)
def test_evaluate_m3_answers_in_m4_shape(client, m3, m4, level):
    body = dict(m3, level=level)
    r = client.post("/evaluate", json=body)
    assert r.status_code == 200, r.text
    got = r.json()
    assert got["level"] == level
    assert same_shape(m4, got, extra=M4_EXTRA, optional=M4_OPTIONAL, nullable=M4_NULLABLE) == []
    assert got["summary"]["moved"] == len(got["moves"])
    assert all(k in got["summary"] and got["summary"][k] is None for k in NULLABLE)   # 빠지지 않고 null
    if level == "NONE":
        assert got["moves"] == [] and got["assignments"] == []


def test_evaluate_example_level_is_echoed(client, m3):
    """M3 예시 그대로(level MEDIUM) 보내도 된다."""
    r = client.post("/evaluate", json=m3)
    assert r.status_code == 200
    assert r.json()["level"] == m3["level"]


def test_evaluate_items_in_m4_shape(client, yard, m4):
    """M3 예시는 닫힌 구역(A4)에 차가 없어 moves 가 빈다. 목록 항목의 모양은 차가 있는 상태로 본다."""
    got = client.post("/evaluate", json=make_m3(yard, "MEDIUM", fill=0.3)).json()
    assert got["moves"] and got["assignments"]
    assert same_shape(m4, got, extra=M4_EXTRA, optional=M4_OPTIONAL, nullable=M4_NULLABLE) == []


def test_recommend_m7_answers_in_m8_shape(client, m7, m8):
    r = client.post("/recommend", json=m7)
    assert r.status_code == 200, r.text
    got = r.json()
    assert same_shape(m8, got) == []
    assert got["level"] in {x["level"] for x in m7["results"]}
    assert got["reason"]


def test_recommend_m7_without_ships_picks_shortest_load(client, m7):
    """M7 예시에는 배마다 정시 여부가 없다. 선적 소요 시간이 가장 짧은 MEDIUM 을 고른다."""
    assert client.post("/recommend", json=m7).json()["level"] == "MEDIUM"


def test_recommend_prefers_on_time_with_fewest_moves(client, m7):
    body = copy.deepcopy(m7)
    ships = {"NONE": [False, True], "SMALL": [True, True], "MEDIUM": [True, True]}
    for r in body["results"]:
        r["summary"]["ships"] = [
            {"ship": f"S{i + 1}", "planned_s": 100, "expected_s": 100 if ok else 200, "on_time": ok}
            for i, ok in enumerate(ships[r["level"]])]
    got = client.post("/recommend", json=body).json()
    assert got["level"] == "SMALL"                    # 둘 다 정시인 SMALL, MEDIUM 가운데 moved 가 적은 쪽
    assert "정시" in got["reason"]


# ---------------------------------------------------------------- 틀린 요청

def test_missing_field_is_400(client, m3):
    body = {k: v for k, v in m3.items() if k != "level"}
    r = client.post("/evaluate", json=body)
    assert r.status_code == 400
    assert r.json()["code"] == "MISSING_FIELD"
    assert r.json()["field"] == "level"


def test_old_numeric_level_is_400(client, m3):
    """예전 명세의 숫자 단계(0~3)는 받지 않는다."""
    r = client.post("/evaluate", json=dict(m3, level=2))
    assert r.status_code == 400
    assert r.json()["code"] == "INVALID_FIELD"
    assert r.json()["field"] == "level"


def test_bad_nested_field_names_path(client, m3):
    body = copy.deepcopy(m3)
    body["events"][0]["start_s"] = "언제"
    r = client.post("/evaluate", json=body)
    assert r.status_code == 400
    assert r.json()["field"] == "events[0].start_s"


def test_empty_results_is_400(client):
    r = client.post("/recommend", json={"events": [], "results": []})
    assert r.status_code == 400


# ---------------------------------------------------------------- 토큰

def test_token_required_when_set(client, m3, monkeypatch):
    monkeypatch.setenv("SCORER_TOKEN", "secret-1")
    assert client.post("/evaluate", json=m3).status_code == 401
    r = client.post("/evaluate", json=m3, headers={"X-Scorer-Token": "wrong"})
    assert r.status_code == 401
    assert r.json()["code"] == "UNAUTHORIZED"
    assert client.post("/recommend", json={"results": []}, headers={"X-Scorer-Token": "x"}).status_code == 401
    assert client.post("/evaluate", json=m3, headers={"X-Scorer-Token": "secret-1"}).status_code == 200
    assert client.get("/health").status_code == 200   # 살아 있는지는 토큰 없이 본다


def test_token_not_checked_when_unset(client, m3):
    assert client.post("/evaluate", json=m3, headers={"X-Scorer-Token": "anything"}).status_code == 200
