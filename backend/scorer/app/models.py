"""명세 docs/specs/02-interface.md 의 M3, M4, M7, M8.

도현의 가짜 계산 서버(backend/fake-scorer/app/models.py, 커밋 2d47304, PR #8)를 가져와 api.md 확정(2026-12-18)에 맞춰 고쳤다
(closed_slots 범위 모양, layout, ships[].load_start_s, vehicles[].plan_off_s, exit_wait null).
두 서버가 같은 양식으로 답해야 서버가 주소만 바꿔 끼울 수 있으므로, 고칠 때는 양쪽을 함께 고친다.
받는 쪽은 너그럽게(명세에 없는 칸도 받는다), 보내는 쪽은 명세의 칸 이름 그대로.
"""

from __future__ import annotations

from enum import Enum
from typing import Annotated, Optional, Union

from pydantic import BaseModel, ConfigDict, Field, model_validator
from pydantic_core import PydanticCustomError


class Level(str, Enum):
    NONE = "NONE"
    SMALL = "SMALL"
    MEDIUM = "MEDIUM"
    LARGE = "LARGE"


LEVEL_ORDER = [Level.NONE, Level.SMALL, Level.MEDIUM, Level.LARGE]


class Loose(BaseModel):
    model_config = ConfigDict(extra="allow")


# ---------------------------------------------------------------- 6.1 이벤트

class Event(Loose):
    type: str
    target: Optional[str] = None
    # AMR 번호. 'AMR-' 뒤 첫 글자가 인계 구역이다(AMR-B17 → B). 다른 모양이면 400 (Unreal 콘솔이 고장 시간 "6"을 번호로 넣은 적이 있다, 2026-12-21)
    targets: Optional[list[Annotated[str, Field(pattern=r"^AMR-[A-Za-z][0-9]+$")]]] = None
    amount: Optional[float] = None
    count: Optional[int] = None
    delay_s: Optional[float] = None
    start_s: float
    duration_s: Optional[float] = None
    known_s: Optional[float] = None

    # 종류마다 꼭 있어야 하는 칸 (api.md "이벤트"). 출고 지연에서 빠지면 계산 중에 오류(500)가 났고,
    # 사용 불가에서 target 이 빠지면 아무 칸도 막지 않은 채 계산했다 (2026-12-22).
    # AMR 고장도 targets 가 없거나 비면 고장 없이 조용히 계산했다 (#27 리뷰, 연창)
    @model_validator(mode="after")
    def _required_by_type(self):
        need = {"ZONE_CLOSED": ("target",), "DELIVERY_DELAY": ("target", "count", "delay_s"),
                "AMR_FAULT": ("targets",), "SHIP_DELAY": ("target", "delay_s")}.get(self.type, ())
        for name in need:
            if getattr(self, name) in (None, []):
                raise PydanticCustomError("missing", "{type} 에는 {field} 이 있어야 합니다", dict(type=self.type, field=name))
        return self


# ---------------------------------------------------------------- 6.2 대기장 상태

class SlotState(Loose):
    slot: str
    state: str                                  # empty, reserved, occupied
    vin: Optional[str] = None


class Vehicle(Loose):
    vin: str
    seq: Optional[int] = None
    region: Optional[str] = None
    ship: Optional[str] = None
    plan_off_s: Optional[float] = None                          # api.md 확정 (2026-12-18)
    state: str


class Ship(Loose):
    ship: str
    departure_s: float
    load_start_s: Optional[float] = None                        # api.md 확정 (2026-12-18)
    capacity: Optional[int] = None
    loaded: Optional[int] = None


class ClosedRange(Loose):
    """base_s 에 이미 막힌 칸. 구역과 이어진 열 범위(양 끝 포함), 풀리는 시각(끝까지면 null). api.md 확정 (2026-12-18)"""
    zone: str
    columns: list[int] = Field(min_length=2, max_length=2)
    until_s: Optional[float] = None


class Layout(Loose):
    """칸 구조 판. hash 는 yard_slots.csv 의 줄마다 slot,x_m,y_m 과 줄바꿈을 이은 바이트의 FNV-1a 64 (backend.md)"""
    slots: int
    hash: str


class DelayedCar(Loose):
    """앞서 적용한 출고 지연으로 늦춰졌고 base_s 에 아직 공장에 있는 차. off_s 는 늦춰진 출고 시각 (api.md, 2026-12-23 재원)"""
    seq: int = Field(ge=0)
    off_s: float


class YardState(Loose):
    plan_ref: Optional[str] = None
    next_seq: Optional[int] = None
    delayed: list[DelayedCar] = Field(default_factory=list)    # next_seq 앞뒤 모두. 없으면 빈 목록
    slots: list[SlotState] = Field(default_factory=list)
    vehicles: list[Vehicle] = Field(default_factory=list)
    robots: dict[str, int] = Field(default_factory=lambda: {"B": 40, "C": 16})   # Unreal 83fc301 에서 B 28 → 40
    layout: Optional[Layout] = None                             # api.md 확정 (2026-12-18)
    closed_slots: list[Union[ClosedRange, str]] = Field(default_factory=list)   # 범위 모양(확정). 예전 칸 이름 글자도 받는다
    ships: Optional[list[Ship]] = None                          # api.md 확정 (2026-12-18)


# ---------------------------------------------------------------- M3 계산 요청

class EvaluateRequest(Loose):
    level: Level
    base_s: float = Field(ge=0)
    yard: YardState
    events: list[Event] = Field(min_length=1)


# ---------------------------------------------------------------- 6.3, 6.4

class ShipResult(BaseModel):
    ship: str
    planned_s: int
    expected_s: int
    on_time: bool
    done_s: Optional[int] = None        # 제안. 대상 차를 모두 실은 시각. 못 싣는 차가 남거나 실을 차가 없으면 null
    not_loaded: Optional[int] = None    # 제안. 그 배의 대상 차 가운데 끝까지 막힌 칸에 갇혀 못 싣는 차


class Summary(Loose):
    relocations: int
    out_of_order: int
    blocked: int
    load_time_s: int                                            # 잰 배(base_s 뒤에 처음 떠나는 배)의 마지막 대상 차까지
    load_time_all_s: Optional[int] = None                       # 제안. 모든 배의 마지막 대상 차까지. 추천이 본다. 없으면 load_time_s
    exit_wait_avg_s: Optional[int] = None                       # 계산 서버가 셈하지 못하면 null (api.md, 9efae03)
    exit_wait_max_s: Optional[int] = None
    departures: int
    moved: int
    # 아래는 명세 6.4 에서 "제안" 인 칸. 대시보드가 쓴다
    ships: Optional[list[ShipResult]] = None
    amr_work_s: Optional[int] = None
    amr_distance_m: Optional[int] = None
    late_moves: Optional[int] = None                            # blocked 가운데 사용 불가 전에 시간이 모자라 못 옮긴 재배치 줄 (제안, M4 summary 에만)
    not_loaded: Optional[int] = None                            # 끝까지 막힌 칸에 갇혀 못 싣는 차 (제안, 12-21 재원 동의: M4 summary 에만)


class Assignment(BaseModel):
    vin: Optional[str] = None
    seq: Optional[int] = None
    slot: str


class Move(BaseModel):
    vin: str
    from_slot: str
    to_slot: str
    order: int


class RobotSplit(BaseModel):
    """인계 구역 하나의 로봇 배분 (api.md "로봇 배분 jobs[].robots", 2026-12-21). 없는 칸은 Unreal 기본 규칙"""
    park: Optional[int] = Field(default=None, ge=1)             # 선적하는 동안 주차하는 조
    relocate: Optional[int] = Field(default=None, ge=0)         # 재배치 전용 조. moves 가 끝나면 선적 조로 돌아간다


# ---------------------------------------------------------------- M4 계산 결과

class EvaluateResponse(BaseModel):
    level: Level
    summary: Summary
    assignments: list[Assignment]
    moves: list[Move]
    robots: Optional[dict[str, RobotSplit]] = None              # 선택. 무대응과 배분을 바꾸지 않는 단계는 빠진다. 서버가 M5 jobs[].robots 로 넘긴다
    scorer_version: str
    elapsed_ms: int


# ---------------------------------------------------------------- M7, M8 추천

class LevelResult(Loose):
    level: Level
    summary: Summary


class RecommendRequest(Loose):
    events: list[Event] = Field(default_factory=list)
    results: list[LevelResult] = Field(min_length=1)


class RecommendResponse(BaseModel):
    level: Level
    reason: str


# ---------------------------------------------------------------- C-10 바뀐 생산계획 (명세 밖, 2026-12-21 그룹 DM 에서 2번으로 정함)

class PlanRequest(Loose):
    """M1 의 yard.plan_ref, yard.next_seq 와 events 만 받는다. M1/M3 본문을 그대로 보내도 된다(yard 안에서 찾는다)."""
    plan_ref: Optional[str] = None
    next_seq: Optional[int] = Field(default=None, ge=0)
    yard: Optional[YardState] = None
    events: list[Event] = Field(default_factory=list)


class PlanChange(BaseModel):
    seq: int
    vin: str
    factory: str
    ship: Optional[str] = None
    plan_off_s: int
    new_plan_off_s: int
    delay_s: int


class PlanResponse(BaseModel):
    plan_ref: str
    changed: int
    changes: list[PlanChange]
    scorer_version: str
