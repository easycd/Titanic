"""추천. backend.md: "두 배가 모두 정시인 단계 가운데 moved 가 가장 적은 것".

요약 숫자에 배마다 정시 여부(`ships`, 명세 6.4 의 제안 칸)가 없으면 정시를 알 수 없으므로
선적 소요 시간이 가장 짧은 단계를 고른다. 같으면 moved 가 적은 쪽, 그다음 덜 바꾸는 단계다.
"""

from __future__ import annotations

from .models import LEVEL_ORDER, LevelResult, RecommendResponse

NAMES = {"NONE": "무대응", "SMALL": "덜 바꿈", "MEDIUM": "중간", "LARGE": "많이 바꿈"}


def _rank(r: LevelResult) -> int:
    return LEVEL_ORDER.index(r.level)


def recommend(results: list[LevelResult]) -> RecommendResponse:
    with_ships = [r for r in results if r.summary.ships]
    if with_ships:
        on_time = [r for r in with_ships if all(s.on_time for s in r.summary.ships)]
        if on_time:
            best = min(on_time, key=lambda r: (r.summary.moved, r.summary.load_time_s, _rank(r)))
            n = len(best.summary.ships)
            ships = "두 배" if n == 2 else f"배 {n}척"
            reason = f"{ships} 모두 정시 출항이 가능한 단계 가운데 재배치 차량이 가장 적습니다({best.summary.moved}대)."
            return RecommendResponse(level=best.level, reason=reason)
        best = min(with_ships, key=lambda r: (sum(not s.on_time for s in r.summary.ships),
                                              r.summary.load_time_s, r.summary.moved, _rank(r)))
        late = sum(not s.on_time for s in best.summary.ships)
        reason = f"모든 배가 정시인 단계가 없어, 늦는 배가 가장 적은({late}척) 단계를 골랐습니다."
        return RecommendResponse(level=best.level, reason=reason)
    best = min(results, key=lambda r: (r.summary.load_time_s, r.summary.moved, _rank(r)))
    hours = best.summary.load_time_s / 3600
    reason = f"배마다 정시 여부가 없어, 선적 소요 시간이 가장 짧은 단계를 골랐습니다({hours:.1f}시간)."
    return RecommendResponse(level=best.level, reason=reason)
