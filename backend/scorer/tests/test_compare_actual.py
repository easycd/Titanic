"""C-11 예측과 실제값 견주기 (tools/compare_actual.py). api.md 의 예시 파일(M5 결과 조회, M6 실제값)로 본다."""
import csv
import json
from pathlib import Path

import pytest

from tools import compare_actual as C

EX = Path(__file__).resolve().parents[3] / "docs" / "dashboard" / "examples"
ORDER = json.loads((EX / "order_result.json").read_text(encoding="utf-8"))
ACTUAL = json.loads((EX / "actual.json").read_text(encoding="utf-8"))


def by_field(rs):
    return {r["field"]: r for r in rs}


def test_order_compares_chosen_level():
    """결과 조회에 실제값이 들어오면 그 단계(actual.level)의 예측과 견준다"""
    rs = C.from_order(dict(ORDER, actual=ACTUAL))
    pred = next(j for j in ORDER["jobs"] if j["level"] == ACTUAL["level"])["summary"]
    assert {r["level"] for r in rs} == {ACTUAL["level"]}
    f = by_field(rs)
    assert f["load_time_s"]["diff"] == ACTUAL["summary"]["load_time_s"] - pred["load_time_s"]
    assert f["S1.expected_s"]["actual"] == 127300
    assert f["S1.on_time"]["diff"] is None                    # 참·거짓은 차이를 내지 않는다
    assert "not_loaded" not in f                              # M6 에 없는 칸은 견주지 않는다


def test_order_without_actual():
    with pytest.raises(ValueError, match="actual"):
        C.from_order(ORDER)


def test_null_is_dash():
    """계산 서버가 셈하지 못한 칸(null)은 '-' (api.md: 오차도 '-')"""
    rs = C.rows("SMALL", dict(exit_wait_avg_s=None, load_time_s=100), dict(exit_wait_avg_s=4, load_time_s=110))
    f = by_field(rs)
    assert f["exit_wait_avg_s"]["diff"] is None
    assert f["load_time_s"]["diff"] == 10 and f["load_time_s"]["diff_pct"] == pytest.approx(100 / 11)
    text = C.table(rs)
    assert "| SMALL | exit_wait_avg_s | - | 4 | - | - |" in text
    assert "| SMALL | load_time_s | 100 | 110 | +10 | +9.1% |" in text
    assert "비율(실제 대비)" in text.splitlines()[0]


def test_actual_zero_ratio():
    """실제가 0 이면 비율을 나눌 수 없다: 값 없음('-')과 구분해 '실제 0' 으로 적는다"""
    text = C.table(C.rows("MEDIUM", dict(blocked=3, moved=0), dict(blocked=0, moved=0)))
    assert "| MEDIUM | blocked | 3 | 0 | -3 | 실제 0 |" in text
    assert "| MEDIUM | moved | 0 | 0 | +0 | +0.0% |" in text


def test_folder_and_csv(tmp_path):
    """to_yardsim 폴더: expected.json 과 actual.json 이 같이 있는 단계만 본다"""
    pred = next(j for j in ORDER["jobs"] if j["level"] == "MEDIUM")["summary"]
    (tmp_path / "MEDIUM").mkdir()
    (tmp_path / "MEDIUM" / "expected.json").write_text(json.dumps(pred), encoding="utf-8")
    (tmp_path / "MEDIUM" / "actual.json").write_text(json.dumps(ACTUAL), encoding="utf-8")
    (tmp_path / "NONE").mkdir()
    (tmp_path / "NONE" / "expected.json").write_text(json.dumps(pred), encoding="utf-8")   # 실제값 없음 → 빠짐
    out = tmp_path / "cmp.csv"
    assert C._main([str(tmp_path), "--csv", str(out)]) == 0
    with open(out, encoding="utf-8-sig", newline="") as f:
        got = list(csv.DictReader(f))
    assert {r["level"] for r in got} == {"MEDIUM"}
    assert len(got) == len(C.FIELDS) + 2 * 2                  # 칸 10개 + 배 2척 × (출항 시각, 정시)


def test_folder_prefers_measured_ship(tmp_path, capsys):
    """expected_next.json(잰 배만 센 예측)이 있으면 그것과 견주고, --all-ships 면 expected.json 과 견준다.
    여기 expected.json 은 2026-12-23 전 서버 응답(모든 배를 셈, load_time_all_s 없음)이라 구간이 다르다고 적는다"""
    pred = dict(next(j for j in ORDER["jobs"] if j["level"] == "MEDIUM")["summary"])
    pred.pop("load_time_all_s")
    nxt = dict(pred, load_time_s=ACTUAL["summary"]["load_time_s"])
    (tmp_path / "MEDIUM").mkdir()
    (tmp_path / "MEDIUM" / "expected.json").write_text(json.dumps(pred), encoding="utf-8")
    (tmp_path / "MEDIUM" / "expected_next.json").write_text(json.dumps(nxt), encoding="utf-8")
    (tmp_path / "MEDIUM" / "actual.json").write_text(json.dumps(ACTUAL), encoding="utf-8")
    got = {r["field"]: r for r in C.load(tmp_path)}
    assert got["load_time_s"]["diff"] == 0
    assert C.window_note(tmp_path) is None
    got = {r["field"]: r for r in C.load(tmp_path, all_ships=True)}
    assert got["load_time_s"]["predicted"] == pred["load_time_s"]
    assert C._main([str(tmp_path), "--all-ships"]) == 0
    assert "구간이 달라요" in capsys.readouterr().out


def test_window_note_new_server(tmp_path):
    """2026-12-23 뒤 서버 응답(load_time_all_s 가 있음)은 실제값과 같은 구간이라 결과 조회와 폴더 모두 안내를 붙이지 않는다"""
    order = tmp_path / "order.json"
    order.write_text(json.dumps(ORDER), encoding="utf-8")
    assert C.window_note(order) is None
    pred = next(j for j in ORDER["jobs"] if j["level"] == "MEDIUM")["summary"]
    (tmp_path / "MEDIUM").mkdir()
    (tmp_path / "MEDIUM" / "expected.json").write_text(json.dumps(pred), encoding="utf-8")
    assert C.window_note(tmp_path, all_ships=True) is None
    old = dict(ORDER, jobs=[dict(j, summary={k: v for k, v in j["summary"].items() if k != "load_time_all_s"}) if "summary" in j else j
                            for j in ORDER["jobs"]])
    order.write_text(json.dumps(old), encoding="utf-8")
    assert "구간이 달라요" in C.window_note(order)


def test_empty_folder(tmp_path):
    assert C._main([str(tmp_path)]) == 1
