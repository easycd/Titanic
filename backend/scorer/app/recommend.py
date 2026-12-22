"""추천 (C-09, 연창·우린). 기준은 정해지지 않았다(명세 정해지지 않은 것 "추천의 기준").

정하기 전까지 쓰는 임시 규칙. 도현의 가짜 계산 서버(backend/fake-scorer/app/recommend.py, PR #8)와 같은 차례로 고른다 (2026-12-18 도현과 맞춤).
- 배가 모두 정시인 단계가 있으면 그 가운데 옮기는 차(moved) → 선적 시간(load_time_s) → 덜 바꾸는 단계 차례로 (backend.md 의 Unreal 가짜 응답 규칙)
- 없으면 늦는 배의 수 → 못 싣는 차(not_loaded) → 선적 시간 → 옮기는 차 → 덜 바꾸는 단계 차례로.
  못 싣는 차를 선적 시간보다 먼저 본다. 차를 덜 실으면 선적이 빨리 끝나서, 안 보면 B1 끝까지 폐쇄에서 무대응을 권한다 (2026-12-21)
- 요약 숫자에 배마다 정시 여부(ships)가 없으면 선적 시간 → 옮기는 차 → 덜 바꾸는 단계 차례로
"""
from .models import LEVEL_ORDER, LevelResult, RecommendResponse

NAME = {"NONE": "무대응", "SMALL": "덜 바꿈", "MEDIUM": "중간", "LARGE": "많이 바꿈"}


def _rank(r: LevelResult) -> int:
    return LEVEL_ORDER.index(r.level)


def _late(r: LevelResult) -> int:
    return sum(1 for s in r.summary.ships if not s.on_time)


def _not_loaded(r: LevelResult) -> int:
    return r.summary.not_loaded or 0


def recommend(results: list[LevelResult]) -> RecommendResponse:
    with_ships = [r for r in results if r.summary.ships]
    if with_ships:
        on_time = [r for r in with_ships if _late(r) == 0]
        if on_time:
            best = min(on_time, key=lambda r: (r.summary.moved, r.summary.load_time_s, _rank(r)))
            reason = f"배가 모두 제때 떠나는 단계 가운데 옮기는 차가 가장 적습니다({best.summary.moved}대)."
        else:
            best = min(with_ships, key=lambda r: (_late(r), _not_loaded(r), r.summary.load_time_s, r.summary.moved, _rank(r)))
            reason = f"모든 배가 제때 떠나는 단계가 없어, 늦는 배가 가장 적은({_late(best)}척) 단계를 권합니다."
            most = max(_not_loaded(r) for r in with_ships)
            if most > _not_loaded(best):
                reason += f" 못 싣는 차가 {most}대에서 {_not_loaded(best)}대로 줄어듭니다."
    else:
        best = min(results, key=lambda r: (r.summary.load_time_s, r.summary.moved, _rank(r)))
        reason = f"배마다 정시 여부가 없어, 선적이 가장 빨리 끝나는 단계를 권합니다({best.summary.load_time_s / 3600:.1f}시간)."
    return RecommendResponse(level=best.level, reason=f"{NAME[best.level.value]}: {reason}")
