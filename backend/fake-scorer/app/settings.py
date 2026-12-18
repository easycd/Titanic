"""환경변수. 요청마다 다시 읽으므로 띄운 채로 바꿀 수는 없지만, 테스트에서 바꾸기 쉽다."""

from __future__ import annotations

import os
from dataclasses import dataclass

LEVELS = {"NONE", "SMALL", "MEDIUM", "LARGE"}


def _float(name: str, default: float) -> float:
    raw = os.environ.get(name, "").strip()
    try:
        return float(raw) if raw else default
    except ValueError:
        return default


@dataclass(frozen=True)
class Settings:
    token: str                  # SCORER_TOKEN. 비어 있으면 머리말을 검사하지 않는다
    delay_s: float              # FAKE_DELAY_S. 계산 응답 전에 기다리는 초
    fail_status: int            # FAKE_FAIL_STATUS. 0 이면 끔, 503 또는 500
    fail_rate: float            # FAKE_FAIL_RATE. 0~1. 1 이면 항상
    fail_paths: frozenset       # FAKE_FAIL_PATHS. evaluate, recommend (쉼표로)
    fail_levels: frozenset      # FAKE_FAIL_LEVELS. /evaluate 에서 이 단계만 실패. 비면 모든 단계
    large_max_extra: int        # FAKE_LARGE_MAX_EXTRA. LARGE 가 다른 구역에서 더 옮기는 차의 상한


def load() -> Settings:
    status = int(_float("FAKE_FAIL_STATUS", 0))
    if status not in (0, 500, 503):
        status = 503
    paths = {p.strip().lower().lstrip("/") for p in os.environ.get("FAKE_FAIL_PATHS", "evaluate,recommend").split(",")}
    levels = {lv.strip().upper() for lv in os.environ.get("FAKE_FAIL_LEVELS", "").split(",")} & LEVELS
    return Settings(
        token=os.environ.get("SCORER_TOKEN", "").strip(),
        delay_s=max(0.0, _float("FAKE_DELAY_S", 0.0)),
        fail_status=status,
        fail_rate=min(1.0, max(0.0, _float("FAKE_FAIL_RATE", 1.0 if status else 0.0))),
        fail_paths=frozenset(p for p in paths if p),
        fail_levels=frozenset(levels),
        large_max_extra=max(0, int(_float("FAKE_LARGE_MAX_EXTRA", 100))),
    )
