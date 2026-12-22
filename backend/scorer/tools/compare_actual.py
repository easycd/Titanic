"""계산 서버의 예측과 실제값(Unreal 이나 yardsim 이 잰 값)을 칸마다 견주는 표 (C-11, TTN-25).

예측은 M4/M5 의 summary, 실제는 M6 의 {level, summary} 모양이다(docs/dashboard/api.md). 새 형식은 만들지 않는다.
두 가지를 읽는다.

  python -m tools.compare_actual <결과 조회.json>          GET /api/orders/{id} 결과. actual.level 의 jobs[].summary 와 actual.summary
  python -m tools.compare_actual <yardsim 폴더>            to_yardsim 이 만든 폴더. 단계마다 <LEVEL>/expected.json 과
                                                            <LEVEL>/actual.json(M6 본문, 또는 summary 만)이 있는 단계만 본다
  --csv <파일>  표를 CSV 로도 남긴다

차이는 실제 - 예측, 비율(실제 대비)은 차이 / 실제. 한쪽이 null 이거나 없으면 '-'.
실제가 0 인데 예측이 0 이 아니면 나눌 수 없어서 비율 칸에 '실제 0' 이라고 적는다(CSV 의 diff_pct 는 비움).
"""
from __future__ import annotations

import argparse
import csv
import json
import sys
from pathlib import Path

LEVELS = ("NONE", "SMALL", "MEDIUM", "LARGE")
FIELDS = ("load_time_s", "relocations", "out_of_order", "blocked", "moved", "departures",
          "exit_wait_avg_s", "exit_wait_max_s", "amr_work_s", "amr_distance_m")


def _summary(doc):
    """M6 본문({level, summary})이면 summary 를, summary 만이면 그대로"""
    return doc.get("summary", doc) if isinstance(doc, dict) else None


def rows(level: str, pred: dict, act: dict) -> list[dict]:
    """한 단계의 칸마다 한 줄. 배는 출항 예정 시각(expected_s)과 정시 여부를 따로 본다"""
    out = []

    def add(name, p, a):
        num = isinstance(p, (int, float)) and isinstance(a, (int, float)) and not isinstance(p, bool) and not isinstance(a, bool)
        d = a - p if num else None
        pct = (d / a * 100 if a else (0.0 if d == 0 else None)) if num else None
        out.append(dict(level=level, field=name, predicted=p, actual=a, diff=d, diff_pct=pct))

    for f in FIELDS:
        add(f, pred.get(f), act.get(f))
    ps = {s["ship"]: s for s in pred.get("ships") or []}
    as_ = {s["ship"]: s for s in act.get("ships") or []}
    for ship in sorted(set(ps) | set(as_)):
        p, a = ps.get(ship, {}), as_.get(ship, {})
        add(f"{ship}.expected_s", p.get("expected_s"), a.get("expected_s"))
        add(f"{ship}.on_time", p.get("on_time"), a.get("on_time"))
    return out


def from_order(doc: dict) -> list[dict]:
    act = doc.get("actual")
    if not act:
        raise ValueError("actual 이 null 이에요. Unreal 이 M6 으로 실제값을 보낸 뒤의 결과 조회를 주세요")
    job = next((j for j in doc.get("jobs", []) if j.get("level") == act.get("level")), None)
    if not job or not job.get("summary"):
        raise ValueError(f"실제값 단계 {act.get('level')} 의 예측 summary 가 jobs 에 없어요")
    return rows(act["level"], job["summary"], _summary(act))


def from_folder(root: Path) -> list[dict]:
    out = []
    for lv in LEVELS:
        e, a = root / lv / "expected.json", root / lv / "actual.json"
        if e.exists() and a.exists():
            out += rows(lv, json.loads(e.read_text(encoding="utf-8")), _summary(json.loads(a.read_text(encoding="utf-8"))))
    if not out:
        raise ValueError(f"{root} 에 expected.json 과 actual.json 이 같이 있는 단계가 없어요")
    return out


def load(path: Path) -> list[dict]:
    return from_folder(path) if path.is_dir() else from_order(json.loads(path.read_text(encoding="utf-8")))


def _num(v, sign=False) -> str:
    if isinstance(v, float) and not v.is_integer():
        return f"{v:+,.1f}" if sign else f"{v:,.1f}"
    return f"{int(v):+,}" if sign else f"{int(v):,}"


def _fmt(v, pct=False) -> str:
    if v is None:
        return "-"
    if isinstance(v, bool):
        return "제때" if v else "늦음"
    return f"{v:+.1f}%" if pct else _num(v)


def table(rs: list[dict]) -> str:
    lines = ["| 단계 | 칸 | 예측 | 실제 | 차이 | 비율(실제 대비) |", "| --- | --- | --- | --- | --- | --- |"]
    for r in rs:
        d = "-" if r["diff"] is None else _num(r["diff"], sign=True)
        pct = "실제 0" if r["diff"] is not None and r["diff_pct"] is None else _fmt(r["diff_pct"], True)
        lines.append(f"| {r['level']} | {r['field']} | {_fmt(r['predicted'])} | {_fmt(r['actual'])} | {d} | {pct} |")
    return "\n".join(lines)


def _main(argv=None) -> int:
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("src", type=Path)
    ap.add_argument("--csv", type=Path)
    a = ap.parse_args(argv)
    try:
        rs = load(a.src)
    except ValueError as e:
        print(e, file=sys.stderr)
        return 1
    print(table(rs))
    if a.csv:
        with open(a.csv, "w", encoding="utf-8-sig", newline="") as f:
            w = csv.DictWriter(f, fieldnames=list(rs[0]), lineterminator="\n")
            w.writeheader()
            w.writerows(rs)
    return 0


if __name__ == "__main__":
    sys.exit(_main())
