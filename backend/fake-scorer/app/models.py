"""명세 docs/specs/02-interface.md 의 M3, M4, M7, M8.

받는 쪽은 너그럽게: 명세에 없는 칸(`_note`, 제안 칸, 앞으로 생길 칸)이 와도 버리지 않고 받는다.
보내는 쪽은 명세의 칸 이름 그대로 쓴다.
"""

from __future__ import annotations

from enum import Enum
from typing import Optional

from pydantic import BaseModel, ConfigDict, Field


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
    targets: Optional[list[str]] = None
    amount: Optional[float] = None
    count: Optional[int] = None
    delay_s: Optional[float] = None
    start_s: float
    duration_s: Optional[float] = None
    known_s: Optional[float] = None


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
    state: str


class Ship(Loose):
    ship: str
    departure_s: float
    capacity: Optional[int] = None
    loaded: Optional[int] = None


class YardState(Loose):
    plan_ref: Optional[str] = None
    next_seq: Optional[int] = None
    slots: list[SlotState] = Field(default_factory=list)
    vehicles: list[Vehicle] = Field(default_factory=list)
    robots: dict[str, int] = Field(default_factory=lambda: {"B": 28, "C": 16})
    closed_slots: list[str] = Field(default_factory=list)       # 제안(재원)
    ships: Optional[list[Ship]] = None                          # 제안(재원)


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


class Summary(Loose):
    relocations: int
    out_of_order: int
    blocked: int
    load_time_s: int
    exit_wait_avg_s: int
    exit_wait_max_s: int
    departures: int
    moved: int
    # 아래는 명세 6.4 에서 "제안" 인 칸. 대시보드가 쓴다
    ships: Optional[list[ShipResult]] = None
    amr_work_s: Optional[int] = None
    amr_distance_m: Optional[int] = None


class Assignment(BaseModel):
    vin: Optional[str] = None
    seq: Optional[int] = None
    slot: str


class Move(BaseModel):
    vin: str
    from_slot: str
    to_slot: str
    order: int


# ---------------------------------------------------------------- M4 계산 결과

class EvaluateResponse(BaseModel):
    level: Level
    summary: Summary
    assignments: list[Assignment]
    moves: list[Move]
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
