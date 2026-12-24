"""계산 서버 (C-05). 명세 docs/specs/02-interface.md 4절의 계산 서버 API.

- POST /evaluate   M3 → M4   대응안(C-01, app/planner.py)을 받아 간이 모형(C-02, model/simple_model.py)으로 어림한다
- POST /recommend  M7 → M8   추천(C-09, app/recommend.py)
- GET  /health     200

주소, 메시지, 토큰, 오류 모양은 도현의 가짜 계산 서버(backend/fake-scorer)와 같다. 서버는 주소만 바꿔 끼우면 된다.
"""
from __future__ import annotations

import copy
import csv
import hmac
import io
import logging
import os
import sys
import time
from functools import lru_cache
from pathlib import Path

from fastapi import FastAPI, Request
from fastapi.concurrency import run_in_threadpool
from fastapi.exceptions import RequestValidationError
from fastapi.responses import JSONResponse, Response

from . import baseline, planner
from . import robots as robot_rule
from .models import (EvaluateRequest, EvaluateResponse, PlanChange, PlanRequest, PlanResponse,
                     RecommendRequest, RecommendResponse)
from .recommend import recommend as pick_recommendation

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "model"))
import simple_model  # noqa: E402

VERSION = "0.1.0"
log = logging.getLogger("scorer")
app = FastAPI(title="scorer", version=VERSION, description="계산 서버: 대응안을 만들고 간이 모형으로 예상치를 낸다")

# 간이 모형이 셈하지 않는 칸. api.md(9efae03)대로 null 로 주고, 응답에서 빠지지 않게 한다. Unreal 은 '-' 로 보인다
NULLABLE = ("exit_wait_avg_s", "exit_wait_max_s", "amr_distance_m")   # 모형이 셈하지 못하면 null (지금은 모두 셈한다. C-04)


@lru_cache(maxsize=1)
def layout_hash() -> tuple[int, str]:
    """yard_slots.csv 의 칸 수와 판 hash. 줄마다 slot,x_m,y_m 과 줄바꿈을 이은 바이트(좌표는 파일에 적힌 글자 그대로)의 FNV-1a 64 (backend.md)"""
    h, n = 0xcbf29ce484222325, 0
    with open(ROOT / "data" / "yard_slots.csv", encoding="utf-8", newline="") as f:
        for r in csv.DictReader(f):
            n += 1
            for b in (f"{r['slot']},{r['x_m']},{r['y_m']}" + "\n").encode("utf-8"):
                h = ((h ^ b) * 0x100000001b3) & 0xFFFFFFFFFFFFFFFF
    return n, f"{h:016x}"


@lru_cache(maxsize=1)
def get_yard() -> simple_model.Yard:
    yard = simple_model.Yard()
    log.info("칸 %d개", len(yard.slot))
    return yard


@lru_cache(maxsize=8)
def get_plan(plan_ref: str) -> list[dict] | None:
    """yard.plan_ref(파일 이름)로 생산계획서를 찾는다. PLAN_DIR 이 없으면 data/demo/ 에서 찾는다."""
    if not plan_ref:
        return None
    path = Path(os.environ.get("PLAN_DIR", ROOT / "data" / "demo")) / Path(plan_ref).name
    if not path.exists():
        log.warning("생산계획서 %s 가 없다. 앞으로 나올 차 없이 계산한다", path)
        return None
    with open(path, encoding="utf-8-sig", newline="") as f:
        return list(csv.DictReader(f))


def scorer_version() -> str:
    return os.environ.get("SCORER_VERSION", f"scorer@{VERSION}")


def error(status: int, code: str, message: str, field: str | None = None) -> JSONResponse:
    body = {"code": code, "message": message}
    if field:
        body["field"] = field
    return JSONResponse(status_code=status, content=body)


@app.middleware("http")
async def check_token(request: Request, call_next):
    token = os.environ.get("SCORER_TOKEN", "").strip()
    if token and request.url.path != "/health":
        given = request.headers.get("X-Scorer-Token", "")
        if not hmac.compare_digest(given.encode(), token.encode()):
            return error(401, "UNAUTHORIZED", "X-Scorer-Token 이 맞지 않습니다.")
    return await call_next(request)


def _field(loc: tuple) -> str:
    out = ""
    for part in loc[1:] if loc and loc[0] == "body" else loc:
        out += f"[{part}]" if isinstance(part, int) else (f".{part}" if out else str(part))
    return out


@app.exception_handler(RequestValidationError)
async def invalid_body(_: Request, exc: RequestValidationError):
    first = (exc.errors() or [{}])[0]
    loc = tuple(first.get("loc", ()))
    if (first.get("ctx") or {}).get("field"):           # 이벤트 종류마다 꼭 있어야 하는 칸 (models.Event)
        loc += (first["ctx"]["field"],)
    field = _field(loc)
    if first.get("type") == "missing":
        return error(400, "MISSING_FIELD", f"{field} 이 없습니다.", field or None)
    return error(400, "INVALID_FIELD", f"{field or '본문'} 이 틀렸습니다: {first.get('msg', '')}", field or None)


@app.get("/health")
async def health():
    return {"status": "ok", "scorer_version": scorer_version(), "layout_slots": len(get_yard().slot)}


def run(req: EvaluateRequest) -> dict:
    body = req.model_dump(mode="json", exclude_none=True)
    yard = get_yard()
    plan = get_plan(body["yard"].get("plan_ref", ""))
    moves, assignments, scored = planner.propose_scored(body, yard)
    if scored is not None and getattr(planner, "robots", None):
        # 대응안 생성이 고른 안을 이미 같은 로봇 배분(planner.robots)으로 평가했다. 다시 돌리지 않는다
        summary, robots = scored
        return dict(summary=copy.deepcopy(summary), moves=moves, assignments=assignments, robots=robots)
    robots = None
    if body["level"] == "NONE" and not moves and not assignments:
        summary, _ = baseline.none_result(body, plan, yard, simple_model.evaluate)   # 다른 단계가 먼저 돌렸으면 그 결과
        return dict(summary=copy.deepcopy(summary), moves=moves, assignments=assignments, robots=None)
    if body["level"] != "NONE":
        # 기본 주차 조 수를 알려고 대응 없이 한 번 돌린다. B1 끝까지 폐쇄에서 약 1초라 주문마다 한 번만 (baseline)
        _, base_detail = baseline.none_result(body, plan, yard, simple_model.evaluate)
        rule = getattr(planner, "robots", None)
        if rule:                                        # 연창의 대응안 생성이 배분을 정하면 그쪽을 쓴다
            robots = rule(body, yard, moves, base_detail["reserve"])
        else:
            robots = robot_rule.propose(body, moves, base_detail["reserve"], yard, simple_model.PARAMS["hub_of_lot"],
                                        simple_model.PARAMS["t_reloc_dedicated"])
    summary, _ = simple_model.evaluate(body, plan, moves, assignments, yard=yard, robots_plan=robots)
    return dict(summary=summary, moves=moves, assignments=assignments, robots=robots)


@app.post("/evaluate", response_model=EvaluateResponse)
async def evaluate(req: EvaluateRequest):
    started = time.perf_counter()
    lay = req.yard.layout
    if lay is not None and (lay.slots, lay.hash.lower()) != layout_hash():   # 칸 구조가 다르면 예상치가 엉뚱해진다 (backend.md)
        n, h = layout_hash()
        return error(400, "LAYOUT_MISMATCH", f"칸 구조가 계산 서버와 다릅니다(요청 {lay.slots}칸 {lay.hash}, 계산 서버 {n}칸 {h}).", "yard.layout")
    try:
        out = await run_in_threadpool(run, req)
    except Exception:                                   # 계산 중 오류는 500. 서버는 SCORER_ERROR 로 기록한다 (명세 4절)
        log.exception("evaluate 실패")
        return error(500, "INTERNAL", "계산 중 오류가 났습니다.")
    resp = EvaluateResponse(level=req.level, scorer_version=scorer_version(),
                            elapsed_ms=round((time.perf_counter() - started) * 1000), **out)
    body = resp.model_dump(mode="json", exclude_none=True)
    for k in NULLABLE:                                  # 셈하지 못한 칸은 빼지 않고 null 로
        body["summary"].setdefault(k, None)
    for s in body["summary"].get("ships", []):          # 못 싣는 차가 남은 배의 done_s 도 빼지 않고 null 로 (api.md, 연창 #49 리뷰)
        s.setdefault("done_s", None)
    return JSONResponse(content=body)


@app.post("/recommend", response_model=RecommendResponse)
async def recommend(req: RecommendRequest):
    return pick_recommendation(req.results, req.events)


PLAN_COLUMNS = list(PlanChange.model_fields)


@app.post("/plan", response_model=PlanResponse)
async def revised_plan(req: PlanRequest, format: str = "json"):
    """C-10 바뀐 생산계획. 출고 지연을 반영해 출고 시각이 바뀐 차만, 원래 값과 새 값을 낸다.
    ?format=csv 면 같은 칸의 CSV 를 내려받는다. 구역 폐쇄와 AMR 고장은 생산계획을 바꾸지 않는다."""
    plan_ref = req.plan_ref or (req.yard.plan_ref if req.yard else None)
    next_seq = req.next_seq if req.next_seq is not None else (req.yard.next_seq if req.yard else None)
    if not plan_ref:
        return error(400, "MISSING_FIELD", "plan_ref 가 없습니다.", "plan_ref")
    if format not in ("json", "csv"):
        return error(400, "INVALID_FIELD", "format 은 json 또는 csv 입니다.", "format")
    plan = get_plan(plan_ref)
    if plan is None:
        return error(400, "INVALID_FIELD", f"생산계획서 {plan_ref} 를 찾지 못했습니다.", "plan_ref")
    events = [e.model_dump(mode="json", exclude_none=True) for e in req.events]
    delayed = {d.seq: d.off_s for d in req.yard.delayed} if req.yard else {}
    changes = simple_model.revised_plan(plan, events, next_seq or 0, delayed=delayed)
    if format == "csv":
        out = io.StringIO()
        w = csv.DictWriter(out, fieldnames=PLAN_COLUMNS, lineterminator="\n")
        w.writeheader()
        w.writerows(changes)
        name = f"plan_changes_{Path(plan_ref).stem}.csv"
        return Response(content="\ufeff" + out.getvalue(), media_type="text/csv; charset=utf-8",
                        headers={"Content-Disposition": f'attachment; filename="{name}"'})
    return PlanResponse(plan_ref=Path(plan_ref).name, changed=len(changes), changes=changes, scorer_version=scorer_version())
