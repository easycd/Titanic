"""야적장 칸과 열의 규칙.

Unreal 이 쓰는 규칙을 그대로 옮겼다.
- 칸 목록: `FVehicleLog::LoadYard` (unreal/Source/Titanic/Core/TwinVehicleLog.cpp)
- 열마다 들어오는 통로와 안쪽 깊이: `FYardFlow` 의 열 준비 부분 (unreal/Source/Titanic/Core/TwinYard.cpp)
- 칸 구조 판 hash: `FDashClient::RequestJson` (unreal/Source/Titanic/Dashboard/DashOrder.cpp)

한 열은 남쪽부터 1~8 칸이다. 통로가 남북 두 쪽에 다 닿는 열은 남쪽 절반을 남쪽 통로에서,
북쪽 절반을 북쪽 통로에서 들어간다. 통로에서 먼 칸이 안쪽이고, 안쪽부터 채워야 한다.
Unreal 에서 A 주차장 일부 열은 선적 도로 사정으로 쓰지 않는데, 그 조건은 옮기지 않았다.
"""

from __future__ import annotations

import json
import math
import os
import re
from dataclasses import dataclass, field
from pathlib import Path

SLOT_RE = re.compile(r"^([A-Z])(\d+)-(\d+)-(\d+)$")
FNV_OFFSET, FNV_PRIME, MASK64 = 0xcbf29ce484222325, 0x100000001b3, 0xFFFFFFFFFFFFFFFF


def parse_slot(slot_id: str) -> tuple[str, str, int, int] | None:
    """`B3-117-5` → (주차장 B, 구역 B3, 열 117, 칸 5). 열이 세 자리가 아니어도 받는다."""
    m = SLOT_RE.match(slot_id.strip())
    if not m:
        return None
    lot, zone_no, col, row = m.groups()
    return lot, f"{lot}{int(zone_no)}", int(col), int(row)


def canonical(slot_id: str) -> str:
    """Unreal 의 칸 이름(`%s-%03d-%d`)으로 바꾼다. 모르는 모양이면 그대로 둔다."""
    p = parse_slot(slot_id)
    if p is None:
        return slot_id
    _, zone, col, row = p
    return f"{zone}-{col:03d}-{row}"


@dataclass
class Column:
    lot: str
    zone: str
    number: int
    slots: list[str]                    # 남쪽부터
    south: bool = False                 # 남쪽 통로가 닿는가
    north: bool = False

    @property
    def usable(self) -> bool:
        return self.south or self.north

    def from_north(self, index: int) -> bool:
        n = len(self.slots)
        return self.north and (not self.south or index >= n // 2)

    def side(self, index: int) -> list[int]:
        """같은 통로로 드나드는 칸들의 번호(0부터), 통로 쪽부터 안쪽 순서."""
        n = len(self.slots)
        if self.from_north(index):
            start = n // 2 if self.south else 0
            return list(range(n - 1, start - 1, -1))
        end = n // 2 if self.north else n
        return list(range(0, end))

    def front_of(self, index: int) -> list[int]:
        """그 칸과 통로 사이의 칸들. 통로 쪽부터."""
        s = self.side(index)
        return s[: s.index(index)]

    def behind(self, index: int) -> list[int]:
        """그 칸보다 안쪽의 칸들."""
        s = self.side(index)
        return s[s.index(index) + 1:]

    def depth(self, index: int) -> int:
        """안쪽이 0. Unreal 의 기본 채움 순서에서 쓰는 값과 같다."""
        s = self.side(index)
        return len(s) - 1 - s.index(index)


@dataclass
class Yard:
    columns: dict[tuple[str, int], Column] = field(default_factory=dict)
    where: dict[str, tuple[Column, int]] = field(default_factory=dict)   # 칸 이름 → (열, 번호)
    source: str = ""
    layout_hash: str = ""               # 칸 구조 판 hash (아래 load_layout)

    def locate(self, slot_id: str) -> tuple[Column, int] | None:
        return self.where.get(canonical(slot_id))

    def zone_columns(self, zone: str) -> list[Column]:
        return sorted((c for c in self.columns.values() if c.zone == zone), key=lambda c: c.number)

    def lot_zones(self, lot: str) -> list[str]:
        return sorted({c.zone for c in self.columns.values() if c.lot == lot}, key=lambda z: int(z[1:]))

    def count(self) -> int:
        return len(self.where)

    def range_slots(self, zone: str, first: int, last: int) -> list[str]:
        """closed_slots 의 범위 모양 {zone, columns: [처음, 끝]} 이 가리키는 칸들. 양 끝 열을 넣는다."""
        lo, hi = sorted((first, last))
        return [sid for c in self.zone_columns(zone) if lo <= c.number <= hi for sid in c.slots]


def load_layout(path: str | os.PathLike) -> Yard:
    data = json.loads(Path(path).read_text(encoding="utf-8"))
    yard_json = data["yard"]
    pitch = float(yard_json.get("slot", {}).get("pitch", 5.6))
    yard = Yard(source=str(path))
    h = FNV_OFFSET
    for zone_json in yard_json["zones"]:
        lot = zone_json["id"]
        yaw = float(zone_json["yaw"])
        c, s = math.cos(math.radians(yaw)), math.sin(math.radians(yaw))
        rot = math.radians(yaw + 90.0)                      # 차는 띠를 가로질러 선다
        dx, dy = math.cos(rot) * pitch, math.sin(rot) * pitch

        def v(x: float, y: float) -> float:
            return -x * s + y * c

        for band in zone_json["bands"]:
            for x0, y0, count, zone_no, col_no in band["cols"]:
                count, zone_no, col_no = int(count), int(zone_no), int(col_no)
                zone = f"{lot}{zone_no}"
                ids = [f"{zone}-{col_no:03d}-{k + 1}" for k in range(count)]
                v_first = v(x0, y0)
                v_last = v(x0 + dx * (count - 1), y0 + dy * (count - 1))
                col = Column(lot=lot, zone=zone, number=col_no, slots=ids)
                col.south = band["south"] is not None and abs(v_first - pitch / 2 - band["v0"]) < 0.3
                col.north = band["north"] is not None and abs(v_last + pitch / 2 - band["v1"]) < 0.3
                yard.columns[(zone, col_no)] = col
                for i, sid in enumerate(ids):
                    yard.where[sid] = (col, i)
                    # 칸 구조 판 hash: 칸마다 "slot,x_m,y_m\n"(좌표는 소수 둘째 자리)의 FNV-1a 64. Unreal 과 같은 차례, 같은 좌표다.
                    # 계산 서버(PR #10)가 yard_slots.csv 로 셈한 값과 같다 (지금 54e623adc5deb644, backend.md)
                    line = "%s,%.2f,%.2f\n" % (sid, x0 + dx * i, y0 + dy * i)
                    for b in line.encode("ascii"):
                        h = ((h ^ b) * FNV_PRIME) & MASK64
    yard.layout_hash = f"{h:016x}"
    return yard


def find_layout() -> Path | None:
    """`LAYOUT_JSON` 이 있으면 그것, 없으면 저장소의 unreal/Content/Data/layout.json 을 찾는다."""
    env = os.environ.get("LAYOUT_JSON")
    if env:
        p = Path(env)
        return p if p.is_file() else None
    here = Path(__file__).resolve()
    for parent in here.parents:
        p = parent / "unreal" / "Content" / "Data" / "layout.json"
        if p.is_file():
            return p
    return None
