"""추천 (C-09, 연창·우린). 기준은 정해지지 않았다(명세 정해지지 않은 것 "추천의 기준").

정하기 전까지 쓰는 임시 규칙. 도현의 가짜 계산 서버(backend/fake-scorer/app/recommend.py, PR #8)와 같은 차례로 고른다 (2026-12-18 도현과 맞춤).
- 배가 모두 정시인 단계가 있으면 그 가운데 옮기는 차(moved) → 모든 배의 선적 시간(load_time_all_s) → 덜 바꾸는 단계 차례로 (backend.md 의 Unreal 가짜 응답 규칙)
- 없으면 늦는 배의 수 → 못 싣는 차(not_loaded) → 선적 시간 → 옮기는 차 → 덜 바꾸는 단계 차례로.
  못 싣는 차를 선적 시간보다 먼저 본다. 차를 덜 실으면 선적이 빨리 끝나서, 안 보면 B1 끝까지 폐쇄에서 무대응을 권한다 (2026-12-21).
  대응안 생성(planner.score_key, #12)과 같은 차례다
- 요약 숫자에 배마다 정시 여부(ships)가 없으면 선적 시간 → 옮기는 차 → 덜 바꾸는 단계 차례로

이유(reason)는 고른 단계를 무대응과 견줘 무엇이 나아지고 무엇을 치르는지 쓴다 (2026-12-22). 전에는 모든 단계의 늦는 배가
같아도 "늦는 배가 가장 적은 단계"라고 써서, 실제로 가른 기준(선적 시간)이 대시보드에 보이지 않았다.
선적 시간 차이가 한 시간이 안 되면 숫자 없이 "조금"으로 쓴다(NOISE_S). 고르는 차례는 그대로다.
"""
from .models import LEVEL_ORDER, Event, LevelResult, RecommendResponse

NAME = {"NONE": "무대응", "SMALL": "덜 바꿈", "MEDIUM": "중간", "LARGE": "많이 바꿈"}


def _rank(r: LevelResult) -> int:
    return LEVEL_ORDER.index(r.level)


def _late(r: LevelResult) -> int:
    return sum(1 for s in r.summary.ships if not s.on_time)


def _not_loaded(r: LevelResult) -> int:
    return r.summary.not_loaded or 0


def _load(r: LevelResult) -> int:
    """모든 배가 끝나는 때까지의 선적 시간. load_time_s 는 잰 배까지라(2026-12-23), 추천은 두 배를 다 본다 (재원·연창 동의).
    가짜 계산 서버처럼 load_time_all_s 가 없으면 load_time_s"""
    s = r.summary
    return s.load_time_all_s if s.load_time_all_s is not None else s.load_time_s


NOISE_S = 3600     # Unreal 도 칸 배치에 따라 S1 끝 시각이 ±1시간쯤 흔들린다 (재원 측정, MODEL.md C-08 마무리)


def _span(seconds: float) -> str:
    """선적이 당겨지거나 밀린 크기. 한 시간이 안 되면 숫자 없이 "조금"(흔들림과 비슷한 크기라 크기를 내세우지 않는다,
    재원 2026-12-22. AMR 고장 SMALL 의 7분 당김이 이 경우). 두 시간이 넘으면 시간으로"""
    if abs(seconds) < NOISE_S:
        return "조금"
    m = abs(seconds) / 60
    return f"{m / 60:.1f}시간" if m >= 120 else f"{m:.0f}분"


def _with_base(best: LevelResult, base: LevelResult | None, lead: str) -> str:
    """무대응(base)과 견줘 나아진 것, 치르는 것, 남는 늦음을 쓴다. 나아진 것이 없으면 lead"""
    if base is None or base.level == best.level:
        return lead
    fewer = []                                  # "~에서 ~로" 줄어드는 것
    if _late(best) < _late(base):
        fewer.append(f"늦는 배가 {_late(base)}척에서 {_late(best)}척으로")
    if _not_loaded(best) < _not_loaded(base):
        fewer.append(f"못 싣는 차가 {_not_loaded(base)}대에서 {_not_loaded(best)}대로")
    # 문장의 선적 시간은 잰 배(load_time_s)로 쓴다. 대시보드 카드의 단축 시간과 같은 값이라야 숫자가 맞는다.
    # 고르는 차례는 그대로 두 배(_load)다 (2026-12-24)
    d = base.summary.load_time_s - best.summary.load_time_s
    sentences = []
    if fewer:
        sentences.append("무대응보다 " + ", ".join(fewer) + " 줄어듭니다.")
    if d >= 60:
        sentences.append(("무대응보다 " if not fewer else "") + f"선적이 {_span(d)} 일찍 끝납니다.")
    if not sentences:
        return lead
    costs = []                                  # (이어 쓸 때, 끝낼 때)
    if best.summary.moved:
        costs.append((f"차 {best.summary.moved}대를 옮기고", f"차 {best.summary.moved}대를 옮깁니다."))
    if d <= -60:
        what = ("더 싣는 만큼 " if _not_loaded(best) < _not_loaded(base) else "") + f"선적은 {_span(d)} 늦게 끝"
        costs.append((what + "나고", what + "납니다."))
    if costs:
        sentences.append("대신 " + ", ".join(c[0] for c in costs[:-1]) + (" " if len(costs) > 1 else "") + costs[-1][1])
    if _late(best):
        sentences.append(f"그래도 {_late(best)}척은 늦습니다.")
    return " ".join(sentences)


def recommend(results: list[LevelResult], events: list[Event] | None = None) -> RecommendResponse:
    base = next((r for r in results if r.level.value == "NONE"), None)
    with_ships = [r for r in results if r.summary.ships]
    if with_ships:
        on_time = [r for r in with_ships if _late(r) == 0]
        if on_time:
            best = min(on_time, key=lambda r: (r.summary.moved, _load(r), _rank(r)))
            if best.level.value == "NONE":
                reason = "무대응으로도 배가 모두 제때 떠나 바꾸지 않습니다."
            else:
                closing = any(e.type == "ZONE_CLOSED" for e in events or [])
                if not best.summary.moved and closing:
                    # 대응안을 적용하면 곧 닫힐 칸에 새 차를 세우지 않는다. 모형(simple_model park_closes)과
                    # Unreal(ec44c1a)이 같다. 카드에는 0대 옮김만 보여서 왜 나아지는지 적는다 (B1 50%, 2026-12-22 연창 동의)
                    reason = "곧 닫힐 칸에 새 차를 세우지 않아, 차를 옮기지 않고도 배가 모두 제때 떠납니다."
                else:
                    reason = f"배가 모두 제때 떠나는 단계 가운데 옮기는 차가 가장 적습니다({best.summary.moved}대)."
                if base is not None and _late(base):
                    reason += f" 무대응이면 {_late(base)}척이 늦습니다."
        else:
            best = min(with_ships, key=lambda r: (_late(r), _not_loaded(r), _load(r), r.summary.moved, _rank(r)))
            if best.level.value == "NONE":
                reason = f"어느 단계도 무대응보다 나아지지 않아 바꾸지 않습니다(늦는 배 {_late(best)}척)."
            else:
                reason = _with_base(best, base if base in with_ships else None,
                                    f"모든 배가 제때 떠나는 단계가 없어, 늦는 배가 가장 적은({_late(best)}척) 단계를 권합니다.")
    else:
        best = min(results, key=lambda r: (_load(r), r.summary.moved, _rank(r)))
        reason = f"배마다 정시 여부가 없어, 선적이 가장 빨리 끝나는 단계를 권합니다({_load(best) / 3600:.1f}시간)."
    return RecommendResponse(level=best.level, reason=f"{NAME[best.level.value]}: {reason}")
