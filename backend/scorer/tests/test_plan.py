"""C-10 바뀐 생산계획 (POST /plan). 시연 계획서(data/demo/production_plan.csv)로 본다."""
import csv
import io
import json
from pathlib import Path

import pytest
from fastapi.testclient import TestClient

from app.main import app

DEMO = Path(__file__).resolve().parents[1] / "data" / "demo"
F2 = dict(type="DELIVERY_DELAY", target="F2", count=38, delay_s=7200, start_s=36000)


@pytest.fixture(scope="module")
def client():
    return TestClient(app)


@pytest.fixture(scope="module")
def plan():
    with open(DEMO / "production_plan.csv", encoding="utf-8-sig", newline="") as f:
        return {int(r["seq"]): r for r in csv.DictReader(f)}


def test_delay_changes_only_delayed_cars(client, plan):
    """F2 38대 2시간: 10:00 뒤에 F2 에서 나올 앞 38대만, 원래 값 + 7200 으로 바뀐다. 다른 차는 없다."""
    r = client.post("/plan", json=dict(plan_ref="production_plan.csv", events=[F2]))
    assert r.status_code == 200
    body = r.json()
    assert body["changed"] == 38 == len(body["changes"])
    want = sorted((s for s, row in plan.items() if row["factory"] == "F2" and int(row["plan_off_s"]) >= 36000),
                  key=lambda s: (int(plan[s]["plan_off_s"]), s))[:38]
    assert sorted(c["seq"] for c in body["changes"]) == sorted(want)
    for c in body["changes"]:
        row = plan[c["seq"]]
        assert c["vin"] == row["vin"] and c["factory"] == "F2" and c["ship"] == row["ship"]
        assert c["plan_off_s"] == int(row["plan_off_s"]) and c["new_plan_off_s"] == c["plan_off_s"] + 7200
        assert c["delay_s"] == 7200


def test_other_events_change_nothing(client):
    """구역 폐쇄와 AMR 고장은 생산계획을 바꾸지 않는다."""
    events = json.loads((DEMO / "events.json").read_text(encoding="utf-8"))["events"]
    others = [e for e in events if e["type"] != "DELIVERY_DELAY"]
    body = client.post("/plan", json=dict(plan_ref="production_plan.csv", events=others)).json()
    assert body["changed"] == 0 and body["changes"] == []


def test_already_out_cars_skipped(client):
    """next_seq 앞의 차는 이미 나왔으므로 바꾸지 않는다. M1 본문(yard 안의 plan_ref, next_seq)도 받는다."""
    full = client.post("/plan", json=dict(plan_ref="production_plan.csv", events=[F2])).json()["changes"]
    cut = sorted(c["seq"] for c in full)[10]
    body = client.post("/plan", json=dict(yard=dict(plan_ref="production_plan.csv", next_seq=cut), events=[F2])).json()
    assert all(c["seq"] >= cut for c in body["changes"]) and body["changed"] == 38


def test_delayed_cars_listed(client, plan):
    """yard.delayed 의 차는 next_seq 앞이어도 표에 나오고, off_s 가 새 출고 시각이다. 이번 출고 지연은 다시 걸지 않는다."""
    full = client.post("/plan", json=dict(plan_ref="production_plan.csv", events=[F2])).json()["changes"]
    first = min(c["seq"] for c in full)
    off = int(plan[first]["plan_off_s"]) + 5400
    yard = dict(plan_ref="production_plan.csv", next_seq=first + 1, delayed=[dict(seq=first, off_s=off)])
    body = client.post("/plan", json=dict(yard=yard, events=[F2])).json()
    got = {c["seq"]: c for c in body["changes"]}
    assert got[first]["new_plan_off_s"] == off and got[first]["delay_s"] == 5400
    assert body["changed"] == 39                     # 늦춰진 1대 + 이번 F2 38대 (first 는 세지 않는다)


def test_csv(client):
    r = client.post("/plan?format=csv", json=dict(plan_ref="production_plan.csv", events=[F2]))
    assert r.status_code == 200 and r.headers["content-type"].startswith("text/csv")
    assert "attachment" in r.headers["content-disposition"]
    rows = list(csv.DictReader(io.StringIO(r.content.decode("utf-8-sig"))))
    assert len(rows) == 38
    assert list(rows[0]) == ["seq", "vin", "factory", "ship", "plan_off_s", "new_plan_off_s", "delay_s"]


@pytest.mark.parametrize("body, field", [
    (dict(events=[F2]), "plan_ref"),
    (dict(plan_ref="nope.csv", events=[F2]), "plan_ref"),
])
def test_errors(client, body, field):
    r = client.post("/plan", json=body)
    assert r.status_code == 400 and r.json()["field"] == field
