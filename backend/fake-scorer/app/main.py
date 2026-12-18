"""가짜 계산 서버 (Jira TTN-41).

명세 docs/specs/02-interface.md 4절의 계산 서버 API 를 흉내 낸다.
- POST /evaluate   M3 → M4
- POST /recommend  M7 → M8
- GET  /health     200

양식, 오류, 토큰은 계산 서버(backend/scorer, 우린 님 PR #10)와 같다. 서버는 주소만 바꿔 끼우면 된다.
"""

from __future__ import annotations

import asyncio
import hmac
import logging
import os
import random
import time
from functools import lru_cache

from fastapi import FastAPI, Request
from fastapi.concurrency import run_in_threadpool
from fastapi.exceptions import RequestValidationError
from fastapi.responses import JSONResponse

from . import settings as settings_mod
from .models import EvaluateRequest, EvaluateResponse, RecommendRequest, RecommendResponse
from .planner import Params, plan
from .recommend import recommend as pick_recommendation
from .yard import Yard, find_layout, load_layout

VERSION = "0.1.0"
log = logging.getLogger("fake-scorer")

app = FastAPI(title="fake-scorer", version=VERSION,
              description="진짜 계산 서버가 나오기 전에 서버와 Unreal 연결을 시험하는 가짜 계산 서버")

_rng = random.Random(os.environ.get("FAKE_SEED") or None)

# 셈하지 않는 칸. 계산 서버(PR #10)처럼 응답에서 빼지 않고 null 로 준다. Unreal 은 '-' 로 보인다
NULLABLE = ("exit_wait_avg_s", "exit_wait_max_s")


@lru_cache(maxsize=1)
def get_yard() -> Yard | None:
    path = find_layout()
    if path is None:
        log.warning("layout.json 을 찾지 못했다. moves 와 assignments 를 비워서 답한다 (LAYOUT_JSON 확인)")
        return None
    yard = load_layout(path)
    log.info("배치도 %s: %d칸", path, yard.count())
    return yard


def scorer_version() -> str:
    return os.environ.get("SCORER_VERSION", f"fake-scorer@{VERSION}")


def error(status: int, code: str, message: str, field: str | None = None) -> JSONResponse:
    body = {"code": code, "message": message}
    if field:
        body["field"] = field
    return JSONResponse(status_code=status, content=body)


# ---------------------------------------------------------------- 공통 처리

@app.middleware("http")
async def check_token(request: Request, call_next):
    token = settings_mod.load().token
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
    errors = exc.errors()
    first = errors[0] if errors else {}
    field = _field(tuple(first.get("loc", ())))
    if first.get("type") == "missing":
        return error(400, "MISSING_FIELD", f"{field} 이 없습니다.", field or None)
    return error(400, "INVALID_FIELD", f"{field or '본문'} 이 틀렸습니다: {first.get('msg', '')}", field or None)


async def maybe_fail(path: str, level: str | None = None) -> JSONResponse | None:
    """시험용: 지연, 그리고 503 이나 500 을 일부러 돌려준다."""
    s = settings_mod.load()
    if s.delay_s:
        await asyncio.sleep(s.delay_s)
    if not s.fail_status or path not in s.fail_paths:
        return None
    if level is not None and s.fail_levels and level not in s.fail_levels:
        return None
    if s.fail_rate >= 1.0 or _rng.random() < s.fail_rate:
        if s.fail_status == 503:
            return error(503, "BUSY", "가짜 계산 서버가 바쁩니다(시험용 설정 FAKE_FAIL_STATUS=503).")
        return error(500, "INTERNAL", "가짜 계산 서버 오류입니다(시험용 설정 FAKE_FAIL_STATUS=500).")
    return None


# ---------------------------------------------------------------- 주소

@app.get("/health")
async def health():
    yard = get_yard()
    return {"status": "ok", "scorer_version": scorer_version(), "layout_slots": yard.count() if yard else 0}


def params_from_settings() -> Params:
    s = settings_mod.load()
    base = Params()
    return Params(large_max_extra=s.large_max_extra,
                  load_rate_per_h=s.load_rate_per_h or base.load_rate_per_h,
                  load_rate_by_ship=dict(s.load_rate_by_ship))


def layout_mismatch(req: EvaluateRequest, yard: Yard | None) -> JSONResponse | None:
    """요청의 칸 구조 판이 서버의 layout.json 과 다르면 400. 칸 구조가 다르면 계산이 엉뚱해진다 (backend.md)"""
    lay = req.yard.layout
    if lay is None or yard is None:
        return None                                   # 판을 보내지 않았거나, 배치도가 없어 비교할 수 없다
    if (lay.slots, lay.hash.strip().lower()) == (yard.count(), yard.layout_hash):
        return None
    return error(400, "LAYOUT_MISMATCH",
                 f"칸 구조가 계산 서버와 다릅니다(요청 {lay.slots}칸 {lay.hash}, 계산 서버 {yard.count()}칸 {yard.layout_hash}).",
                 "yard.layout")


@app.post("/evaluate", response_model=EvaluateResponse)
async def evaluate(req: EvaluateRequest):
    started = time.perf_counter()
    yard = get_yard()
    bad = layout_mismatch(req, yard)
    if bad is not None:
        return bad
    failed = await maybe_fail("evaluate", req.level.value)
    if failed is not None:
        return failed
    result = await run_in_threadpool(plan, req, yard, params_from_settings())
    resp = EvaluateResponse(
        level=req.level,
        summary=result.summary,
        assignments=result.assignments,
        moves=result.moves,
        scorer_version=scorer_version(),
        elapsed_ms=round((time.perf_counter() - started) * 1000),
    )
    body = resp.model_dump(mode="json", exclude_none=True)
    for k in NULLABLE:                                  # 셈하지 않은 칸은 빼지 않고 null 로
        body["summary"].setdefault(k, None)
    return JSONResponse(content=body)


@app.post("/recommend", response_model=RecommendResponse)
async def recommend(req: RecommendRequest):
    failed = await maybe_fail("recommend")
    if failed is not None:
        return failed
    return pick_recommendation(req.results)
