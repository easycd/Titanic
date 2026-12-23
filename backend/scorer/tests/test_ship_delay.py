"""배 지연 SHIP_DELAY (제안, api.md "이벤트"). 그 배의 출항을 미루고, 선적 시작은 아직 시작 전이면 같이 미룬다.
10:00 시연 상태(data/demo/yard_1000.json)로 본다."""
import json
from pathlib import Path

import pytest

from app import main
from app.models import EvaluateRequest
from model import simple_model as M

DEMO = Path(__file__).resolve().parents[1] / "data" / "demo"
STATE = json.loads((DEMO / "yard_1000.json").read_text(encoding="utf-8"))
BASE = STATE["base_s"]
S1_6H = dict(type="SHIP_DELAY", target="S1", delay_s=21600, start_s=BASE)


def ships(summary):
    return {s["ship"]: s for s in summary["ships"]}


def test_delay_ships_rules():
    sh = {"S1": dict(ship="S1", departure_s=1000, load_start_s=0), "S2": dict(ship="S2", departure_s=5000, load_start_s=3000)}
    first, unknown = M.delay_ships(sh, [dict(type="SHIP_DELAY", target="S1", delay_s=100, start_s=500),    # 싣는 중 → 출항만
                                        dict(type="SHIP_DELAY", target="S2", delay_s=200, start_s=500),    # 선적 전 → 둘 다
                                        dict(type="SHIP_DELAY", target="S9", delay_s=50, start_s=0),
                                        dict(type="ZONE_CLOSED", target="B1", start_s=0)])
    assert first == {"S1": 1000, "S2": 5000}
    assert (sh["S1"]["departure_s"], sh["S1"]["load_start_s"]) == (1100, 0)
    assert (sh["S2"]["departure_s"], sh["S2"]["load_start_s"]) == (5200, 3200)
    assert unknown == ["S9"]


@pytest.fixture(scope="module")
def runs():
    none = main.run(EvaluateRequest(**dict(STATE, level="NONE", events=[dict(type="DELIVERY_DELAY", target="F2", count=1, delay_s=0, start_s=BASE)])))
    out = {lv: main.run(EvaluateRequest(**dict(STATE, level=lv, events=[S1_6H]))) for lv in ("NONE", "SMALL", "MEDIUM", "LARGE")}
    return none, out


def test_departure_moves_and_on_time_uses_delayed(runs):
    """S1 출항이 6시간 늦춰져 planned_s 도 늦춰진 출항. 정시는 늦춰진 출항까지 다 실었는가로 본다 (기본)"""
    before, out = runs
    b, a = ships(before["summary"])["S1"], ships(out["NONE"]["summary"])["S1"]
    assert a["planned_s"] == b["planned_s"] + 21600
    assert a["expected_s"] >= a["planned_s"]
    assert ships(out["NONE"]["summary"])["S2"]["planned_s"] == ships(before["summary"])["S2"]["planned_s"]


def test_levels_same_without_plan(runs):
    """배 지연에는 아직 대응안이 없어서 네 단계의 배 결과와 옮긴 차가 같다 (출고 지연과 같은 모습)"""
    _, out = runs
    for lv, r in out.items():
        assert r["summary"]["moved"] == 0, lv
        assert r["summary"]["ships"] == out["NONE"]["summary"]["ships"], lv


def test_on_time_original_switch():
    """정시 기준을 원래 출항으로 바꾸면(팀 확인 전 스위치) 늦춰진 배는 늘 늦음"""
    req = EvaluateRequest(**dict(STATE, level="NONE", events=[S1_6H])).model_dump(mode="json", exclude_none=True)
    plan = main.get_plan(STATE["yard"].get("plan_ref", ""))
    s, _ = M.evaluate(req, plan, yard=main.get_yard(), params=dict(ship_delay_on_time="original"))
    s1 = ships(s)["S1"]
    assert s1["on_time"] is False and s1["expected_s"] - s1["planned_s"] >= 21600


def test_unknown_ship_in_detail():
    req = EvaluateRequest(**dict(STATE, level="NONE", events=[dict(S1_6H, target="S9")])).model_dump(mode="json", exclude_none=True)
    plan = main.get_plan(STATE["yard"].get("plan_ref", ""))
    _, d = M.evaluate(req, plan, yard=main.get_yard())
    assert d["unknown_ships"] == ["S9"]


def test_ship_done_s_not_clipped():
    """ships[].done_s 는 대상 차를 모두 실은 시각이고 출항으로 자르지 않는다. 못 싣는 차가 남으면 None (제안, 재원 2026-12-22)"""
    out = main.run(EvaluateRequest(**dict(STATE, level="NONE", events=[dict(type="DELIVERY_DELAY", target="F2", count=1, delay_s=0, start_s=BASE)])))
    for s in out["summary"]["ships"]:
        if s["done_s"] is None:
            continue
        assert s["expected_s"] == max(s["done_s"], s["planned_s"])
        if s["on_time"]:
            assert s["done_s"] <= s["planned_s"]
    assert any(s["done_s"] is not None and s["done_s"] < s["expected_s"] for s in out["summary"]["ships"])   # 제때 끝난 배는 출항보다 이른 시각이 보인다
