"""가짜 계산. 단계마다 재배치(moves)와 칸 배정(assignments)을 고르고 요약 숫자를 어림한다.

고르는 규칙은 docs/dashboard/backend.md 의 "서버가 없을 때 Unreal 의 가짜 응답"을 따른다.

| 단계   | 옮기는 차 |
| NONE   | 없음 |
| SMALL  | 사용 불가 구역의 차 가운데 가장 먼저 출항하는 배에 실을 차 |
| MEDIUM | 그 구역의 모든 차와 그 구역에 배정된 입고 예정 차(assignments) |
| LARGE  | MEDIUM 에 더해 같은 주차장 다른 구역의 차를 선적 차례대로. 더 옮기는 대수는 MEDIUM 에서 옮긴 대수까지 |

사용 불가 칸은 yard.closed_slots(범위 모양 {zone, columns, until_s} 또는 예전 칸 이름 글자)와 ZONE_CLOSED 이벤트다.
옮겨 갈 칸은 같은 주차장에서 안쪽부터 채울 수 있는 칸을 고른다(backend.md "재배치의 조건").
AMR 고장과 출고 지연에는 옮기는 차가 없다(무대응과 같은 숫자).

요약 숫자는 어림값이다. 상수는 아래 Params 에 모았다.
선적 시간은 로봇 수로 나누지 않고, 배마다 "시간당 선적 대수 상한"으로 센다(재원 님 답, PR #8 "팀이 정할 것" 2번).
배 하나의 선적: 차가 상한의 간격(3600 / 상한 초)으로 한 대씩 떠나고, 마지막 차는 선적 1대 시간 뒤에 배에 닿는다.
"""

from __future__ import annotations

import math
from dataclasses import dataclass, field

from .models import (
    Assignment, EvaluateRequest, Level, Move, ShipResult, Summary,
)
from .yard import Yard, canonical, parse_slot

REGION_ORDER = ["미국", "유럽", "중동"]       # 선적 순서 (docs/simulation.md)


@dataclass(frozen=True)
class Params:
    """어림에 쓰는 상수. 근거는 docs/simulation.md 의 거리와 로봇 속도, docs/dashboard 예시의 크기."""
    # 선적 1대 시간: 차 한 대를 칸에서 배까지 실어 나르는 시간 (초). 재원 님 답: A 360, B 420, C 600
    load_cycle_s: dict = field(default_factory=lambda: {"A": 360, "B": 420, "C": 600})
    # 배마다 시간당 선적 대수 상한. 재원 님 측정 대기라 임시값이다 (README "설정")
    load_rate_per_h: float = 300.0
    load_rate_by_ship: dict = field(default_factory=dict)        # 배 이름 → 그 배만 다른 상한
    # 선적 중 앞을 막은 차를 옮겨 세우는 데 드는 시간 (초). 한 번 옮겨 세우면 선적 줄을 relocation_s / 선적 1대 시간 대만큼 쓴다
    relocation_s: int = 150
    # 대응안의 재배치 한 건에 로봇이 쓰는 시간 (출발부터 대기 자리로 돌아오기까지, 초). A 는 왕복 6~8분
    move_work_s: dict = field(default_factory=lambda: {"A": 420, "B": 180, "C": 240})
    # 로봇이 움직이는 거리 (m)
    load_trip_m: dict = field(default_factory=lambda: {"A": 500, "B": 750, "C": 1200})
    relocation_trip_m: int = 60
    move_trip_m: dict = field(default_factory=lambda: {"A": 900, "B": 250, "C": 300})
    # 공장 출구 대기는 셈하지 않는다. 계산 서버(PR #10)처럼 null 로 준다
    exit_wait_avg_s: int | None = None
    exit_wait_max_s: int | None = None
    # LARGE 에서 다른 구역에서 더 옮기는 차의 상한. None 이면 MEDIUM 에서 옮긴 대수
    large_max_extra: int | None = None

    def rate(self, ship: str) -> float:
        return self.load_rate_by_ship.get(ship, self.load_rate_per_h)


DEFAULT_LOT = "B"


@dataclass
class Plan:
    moves: list[Move]
    assignments: list[Assignment]
    summary: Summary


# ---------------------------------------------------------------- 입력 정리

class State:
    """M3 를 읽어 칸과 차를 찾기 쉽게 둔다. 칸 이름은 Unreal 모양(`B3-117-5`)으로 맞춘다."""

    def __init__(self, req: EvaluateRequest, yard: Yard | None):
        self.req = req
        self.yard = yard
        self.base_s = req.base_s
        self.vehicles = {v.vin: v for v in req.yard.vehicles if v.state != "LOADED"}
        self.original: dict[str, str] = {}          # Unreal 모양 → 받은 칸 이름
        self.occupied: dict[str, str] = {}          # 칸 → vin
        self.reserved: dict[str, str] = {}
        self.slot_of: dict[str, str] = {}           # vin → 칸
        for s in req.yard.slots:
            sid = canonical(s.slot)
            self.original[sid] = s.slot
            if not s.vin:
                continue
            if s.state == "occupied":
                self.occupied[sid] = s.vin
                self.slot_of[s.vin] = sid
            elif s.state == "reserved":
                self.reserved[sid] = s.vin
                self.slot_of.setdefault(s.vin, sid)

        # 배: 운항 계획이 있으면 출항 순서, 없으면 이름 순서
        self.ships = sorted(req.yard.ships or [], key=lambda s: (s.departure_s, s.ship))
        names = [s.ship for s in self.ships]
        for v in self.vehicles.values():
            if v.ship and v.ship not in names:
                names.append(v.ship)
        self.ship_rank = {n: i for i, n in enumerate(names[: len(self.ships)])}
        for n in sorted(names[len(self.ships):]):
            self.ship_rank[n] = len(self.ship_rank)

        self.closed, self.closed_zones, self.slot_end = self._closures()

    def _closures(self) -> tuple[set[str], set[str], dict[str, float | None]]:
        """사용 불가 칸과, 칸마다 풀리는 시각(끝까지면 None).

        - yard.closed_slots 의 범위 모양 {zone, columns, until_s}: 그 구역의 열 범위(양 끝 포함). base_s 전에 풀렸으면 뺀다
        - yard.closed_slots 의 칸 이름 글자(예전 모양): 그 칸. 풀리는 시각을 모르니 끝까지로 본다
        - ZONE_CLOSED 이벤트: 구역의 열을 열 번호 차례로 amount 만큼. start_s + duration_s 에 풀린다
        한 칸이 여럿에 걸리면 늦게 풀리는 쪽을 쓴다.
        """
        closed: set[str] = set()
        zones: set[str] = set()
        end: dict[str, float | None] = {}

        def close(sids, until: float | None) -> None:
            for sid in sids:
                if sid in end and (end[sid] is None or until is None):
                    end[sid] = None
                else:
                    end[sid] = until if sid not in end else max(end[sid], until)
                closed.add(sid)

        def zone_slots(zone: str, cols: list[int] | None) -> list[str]:
            """배치도가 없으면 받은 칸 가운데 그 구역(과 열 범위)의 칸만 가린다."""
            if self.yard is not None:
                if cols is None:
                    return [sid for c in self.yard.zone_columns(zone) for sid in c.slots]
                return self.yard.range_slots(zone, cols[0], cols[1])
            lo, hi = sorted(cols) if cols else (None, None)
            return [sid for sid in list(self.occupied) + list(self.reserved)
                    if (p := parse_slot(sid)) and p[1] == zone and (lo is None or lo <= p[2] <= hi)]

        for item in self.req.yard.closed_slots:
            if isinstance(item, str):
                close([canonical(item)], None)
                continue
            if item.until_s is not None and item.until_s <= self.base_s:
                continue                                  # 이미 풀렸다
            close(zone_slots(item.zone.strip(), item.columns), item.until_s)
        for e in self.req.events:
            if e.type != "ZONE_CLOSED" or not e.target:
                continue
            zone = e.target.strip()
            zones.add(zone)
            e_end = None if e.duration_s is None else e.start_s + e.duration_s
            ratio = 1.0 if e.amount is None else min(max(e.amount, 0.0), 1.0)
            if self.yard is not None:
                cols = self.yard.zone_columns(zone)
                close([sid for col in cols[: math.ceil(len(cols) * ratio - 1e-9)] for sid in col.slots], e_end)
            else:
                close(zone_slots(zone, None), e_end)
        return closed, zones, end

    def load_key(self, vin: str) -> tuple:
        """선적 차례: 출항이 이른 배, 지역 순서(미국, 유럽, 중동), 계획서 순번."""
        v = self.vehicles.get(vin)
        if v is None:
            return (len(self.ship_rank) + 1, len(REGION_ORDER), 1 << 30, vin)
        ship = self.ship_rank.get(v.ship, len(self.ship_rank)) if v.ship else len(self.ship_rank)
        region = REGION_ORDER.index(v.region) if v.region in REGION_ORDER else len(REGION_ORDER)
        return (ship, region, v.seq if v.seq is not None else 1 << 30, vin)

    def lot_of(self, vin: str) -> str:
        sid = self.slot_of.get(vin)
        p = parse_slot(sid) if sid else None
        return p[0] if p else DEFAULT_LOT

    def zone_end(self, sid: str) -> float | None:
        """사용 불가 칸이 풀리는 시각. 끝까지 닫혀 있으면 None"""
        return self.slot_end.get(sid)


# ---------------------------------------------------------------- 칸 고르기

class Targets:
    """옮겨 갈 칸. 같은 주차장, 사용 불가가 아니고, 비어 있고, 안쪽이 모두 찼고, 앞이 비어 있는 칸.

    열의 통로 쪽마다 지금 넣을 수 있는 칸 하나를 기억해 두고, 차를 넣은 쪽만 다시 계산한다.
    고르는 차례: 안쪽 차보다 늦게 실을 차라서 새로 앞을 막게 되는 칸은 뒤로, 그다음 가까운 구역,
    안쪽 깊이(빈 열의 안쪽부터 여러 열에 나눠 넣는다), 구역, 열 번호.
    """

    def __init__(self, st: State, leaving: set[str]):
        self.st = st
        self.leaving = leaving                        # 이번 계획에서 차가 떠나는 칸
        self.taken: dict[str, str] = {}               # 이번 계획에서 차를 넣기로 한 칸 → vin
        self.sides: dict[str, list[dict]] = {}        # 주차장 → 통로 쪽 목록
        for col in st.yard.columns.values():
            if not col.usable or col.zone in st.closed_zones:
                continue
            seen = set()
            for start in (0, len(col.slots) - 1):
                order = tuple(col.side(start))        # 통로 쪽부터 안쪽 순서
                if order in seen:
                    continue
                seen.add(order)
                side = {"col": col, "order": order}
                self._refresh(side)
                self.sides.setdefault(col.lot, []).append(side)

    def _car(self, sid: str) -> str | None:
        if sid in self.leaving:
            return None
        return self.st.occupied.get(sid) or self.st.reserved.get(sid) or self.taken.get(sid)

    def _refresh(self, side: dict) -> None:
        """그 통로 쪽에서 지금 넣을 수 있는 칸과, 그 칸 안쪽 차들 가운데 가장 먼저 실을 차의 차례."""
        col, order = side["col"], side["order"]
        side["slot"], side["inner_key"] = None, None
        inner_key = None
        for k in range(len(order) - 1, -1, -1):       # 안쪽부터
            sid = col.slots[order[k]]
            car = self._car(sid)
            if car is not None:
                key = self.st.load_key(car)
                inner_key = key if inner_key is None or key < inner_key else inner_key
                continue
            if sid in self.st.closed or sid in self.leaving:
                return                                # 막혔거나 사용 불가: 그 앞은 쓰지 않는다
            if any(self._car(col.slots[j]) is not None or col.slots[j] in self.leaving for j in order[:k]):
                return                                # 앞에 차가 있어 들어갈 수 없다
            side["slot"], side["inner_key"], side["depth"] = order[k], inner_key, len(order) - 1 - k
            return

    def pick(self, lot: str, near_zone: str | None, vin: str) -> str | None:
        near = int(near_zone[1:]) if near_zone and near_zone[1:].isdigit() else 1
        mine = self.st.load_key(vin)
        best, best_key = None, None
        for side in self.sides.get(lot, ()):
            i = side["slot"]
            if i is None:
                continue
            col = side["col"]
            zone_no = int(col.zone[1:])
            blocks = side["inner_key"] is not None and side["inner_key"] < mine
            key = (blocks, abs(zone_no - near), side["depth"], zone_no, col.number, i)
            if best_key is None or key < best_key:
                best, best_key = side, key
        if best is None:
            return None
        sid = best["col"].slots[best["slot"]]
        self.taken[sid] = vin
        self._refresh(best)
        return sid


# ---------------------------------------------------------------- 단계마다 고르기

def _closed_cars(st: State) -> list[str]:
    return sorted((vin for sid, vin in st.occupied.items() if sid in st.closed), key=st.load_key)


def _blockers(st: State, occupied: dict[str, str]) -> list[tuple[str, str]]:
    """(앞을 막는 차, 막힌 차 가운데 가장 먼저 실을 차). 같은 통로 쪽에서 더 늦게 실을 차가 앞에 있으면 막는다."""
    out = []
    if st.yard is None:
        return out
    for sid, vin in occupied.items():
        loc = st.yard.locate(sid)
        if loc is None:
            continue
        col, i = loc
        mine = st.load_key(vin)
        behind = [occupied[col.slots[j]] for j in col.behind(i) if col.slots[j] in occupied]
        earlier = [b for b in behind if st.load_key(b) < mine]
        if earlier:
            out.append((vin, min(earlier, key=st.load_key)))
    return out


def _select(st: State, level: Level, p: Params, large_cap: int = 0) -> tuple[list[str], list[str]]:
    """옮길 차(우선 순서대로)와 칸을 다시 줄 입고 예정 차. large_cap 은 LARGE 가 다른 구역에서 더 옮기는 차의 상한."""
    if level == Level.NONE or not st.closed:
        return [], []                                 # 사용 불가 칸이 없으면(AMR 고장, 출고 지연) 무대응과 같다
    closed = _closed_cars(st)
    if level == Level.SMALL:
        if not closed:
            return [], []
        first_ship = st.load_key(closed[0])[0]
        return [v for v in closed if st.load_key(v)[0] == first_ship], []
    incoming = sorted((vin for sid, vin in st.reserved.items() if sid in st.closed), key=st.load_key)
    if level == Level.MEDIUM:
        return closed, incoming
    lots = {parse_slot(s)[0] for s in st.closed if parse_slot(s)}
    others = {sid: vin for sid, vin in st.occupied.items()
              if sid not in st.closed and (q := parse_slot(sid)) and q[0] in lots}
    extra = sorted(_blockers(st, others), key=lambda b: (st.load_key(b[1]), st.load_key(b[0])))
    seen = set(closed)
    picked = []
    for blocker, _ in extra:
        if blocker not in seen and len(picked) < large_cap:
            seen.add(blocker)
            picked.append(blocker)
    return closed + picked, incoming


def _order_moves(st: State, chosen: list[str]) -> list[str]:
    """앞 차를 먼저. 고른 차의 앞을 막은 차도 함께 옮긴다."""
    order: list[str] = []
    done: set[str] = set()
    for vin in chosen:
        loc = st.yard.locate(st.slot_of[vin])
        if loc is None:
            continue
        col, i = loc
        for j in col.front_of(i) + [i]:
            front = st.occupied.get(col.slots[j])
            if front and front not in done:
                done.add(front)
                order.append(front)
    return order


# ---------------------------------------------------------------- 요약 숫자

def _summary(st: State, moves: list[Move], assignments: list[Assignment], p: Params) -> Summary:
    occupied = dict(st.occupied)
    reserved = dict(st.reserved)
    slot_of = dict(st.slot_of)
    for m in moves:
        occupied.pop(canonical(m.from_slot), None)
        occupied[m.to_slot] = m.vin
        slot_of[m.vin] = m.to_slot
    for a in assignments:
        old = st.slot_of.get(a.vin or "")
        if old:
            reserved.pop(old, None)
        if a.vin:
            reserved[a.slot] = a.vin
            slot_of[a.vin] = a.slot

    def lot(vin: str) -> str:
        sid = slot_of.get(vin)
        q = parse_slot(sid) if sid else None
        return q[0] if q else DEFAULT_LOT

    robots = max(1, sum(max(0, n) for n in st.req.yard.robots.values()))
    blockers = _blockers(st, occupied)
    relocations = len(blockers)

    # 사용 불가 칸에 남은 차는 그 칸이 다시 열린 뒤에야 실을 수 있다
    stuck: dict[str, list[tuple[str, float | None]]] = {}
    for sid, vin in list(occupied.items()) + list(reserved.items()):
        if sid in st.closed and vin in st.vehicles:
            stuck.setdefault(st.vehicles[vin].ship or "", []).append((vin, st.zone_end(sid)))

    by_ship: dict[str, list[str]] = {}
    for vin, v in st.vehicles.items():
        by_ship.setdefault(v.ship or "", []).append(vin)
    blocker_load: dict[str, float] = {}               # 배마다 옮겨 세우기가 쓰는 선적 줄 (대)
    for b, _ in blockers:
        if b in st.vehicles:
            s = st.vehicles[b].ship or ""
            blocker_load[s] = blocker_load.get(s, 0.0) + p.relocation_s / p.load_cycle_s.get(lot(b), 420)

    move_work = sum(p.move_work_s.get(parse_slot(m.to_slot)[0] if parse_slot(m.to_slot) else DEFAULT_LOT, 180)
                    for m in moves)
    t = st.base_s + move_work / robots              # 재배치는 로봇이 나눠 먼저 하고, 그다음 선적한다
    order = sorted(by_ship, key=lambda s: st.ship_rank.get(s, len(st.ship_rank)))
    departure = {s.ship: s.departure_s for s in st.ships}
    load_start = {s.ship: s.load_start_s for s in st.ships if s.load_start_s is not None}
    finish: dict[str, float] = {}
    out_of_order = 0
    for ship in order:
        stuck_here = {vin for vin, _ in stuck.get(ship, [])}
        cars = [v for v in by_ship[ship] if v not in stuck_here]
        gap = 3600.0 / p.rate(ship)                 # 시간당 선적 대수 상한의 간격 (로봇 수로 나누지 않는다)
        start = max(t, load_start.get(ship, t))     # 선적 시작 시각 전에는 싣지 않는다
        done = start
        if cars:
            lines = len(cars) + blocker_load.get(ship, 0.0)
            done = start + (lines - 1) * gap + max(p.load_cycle_s.get(lot(v), 420) for v in cars)
        normal = done
        for vin, end in sorted(stuck.get(ship, []), key=lambda x: (x[1] is None, x[1] or 0.0)):
            cycle = p.load_cycle_s.get(lot(vin), 420)
            if end is None:
                # 끝까지 닫혀 있으면 계획 출항까지 실을 수 없다. 출항 뒤 차례를 어기고 실은 것으로 센다
                out_of_order += 1
                done = max(done + gap, departure.get(ship, done) + cycle)
            elif end > normal:
                out_of_order += 1
                done = max(done + gap, end + cycle)
            else:
                done = done + gap                        # 선적이 끝나기 전에 풀렸다. 줄 끝에 한 대 더
        finish[ship] = done
        t = done

    ships_out = None
    if st.ships:
        ships_out = []
        for s in st.ships:
            f = finish.get(s.ship, st.base_s)
            on_time = f <= s.departure_s
            ships_out.append(ShipResult(ship=s.ship, planned_s=round(s.departure_s),
                                        expected_s=round(max(f, s.departure_s)), on_time=on_time))
        departures = sum(1 for s in st.ships if s.departure_s >= st.base_s)
    else:
        departures = len([s for s in by_ship if s])

    distance = sum(p.load_trip_m.get(lot(v), 750) for v in st.vehicles) \
        + relocations * p.relocation_trip_m \
        + sum(p.move_trip_m.get(parse_slot(m.to_slot)[0] if parse_slot(m.to_slot) else DEFAULT_LOT, 250)
              for m in moves)
    load_time = (max(finish.values()) - st.base_s) if finish and st.vehicles else 0
    return Summary(
        relocations=relocations,
        out_of_order=out_of_order,
        blocked=0,
        load_time_s=round(load_time),
        exit_wait_avg_s=p.exit_wait_avg_s,
        exit_wait_max_s=p.exit_wait_max_s,
        departures=departures,
        moved=len(moves),
        ships=ships_out,
        amr_work_s=round(move_work),
        amr_distance_m=round(distance),
    )


# ---------------------------------------------------------------- 진입점

def _place(st: State, chosen: list[str], incoming: list[str],
           limit: int | None = None) -> tuple[list[Move], list[Assignment]]:
    """고른 차를 앞 차부터 옮길 칸에 넣고, 입고 예정 차에 칸을 다시 준다. limit 이 있으면 그 대수까지만 옮긴다."""
    yard = st.yard
    moves: list[Move] = []
    assignments: list[Assignment] = []
    ordered = _order_moves(st, chosen)
    leaving = {st.slot_of[v] for v in ordered}
    targets = Targets(st, leaving)
    failed_columns: set[tuple[int, tuple[int, ...]]] = set()
    for vin in ordered:
        if limit is not None and len(moves) >= limit:
            break                                     # 앞에서부터 옮기므로 여기서 멈춰도 재배치 조건은 지켜진다
        sid = st.slot_of[vin]
        col, i = yard.locate(sid)
        side_key = (id(col), tuple(col.side(i)))
        if side_key in failed_columns:
            continue                                  # 앞 차를 못 옮겼으면 뒤 차도 꺼낼 수 없다
        to = targets.pick(col.lot, col.zone, vin)
        if to is None:
            failed_columns.add(side_key)
            continue
        moves.append(Move(vin=vin, from_slot=st.original.get(sid, sid), to_slot=to, order=len(moves) + 1))
    for vin in incoming:
        sid = st.slot_of[vin]
        q = parse_slot(sid)
        to = targets.pick(q[0], q[1], vin) if q else None
        if to is None:
            continue
        v = st.vehicles.get(vin)
        assignments.append(Assignment(vin=vin, seq=v.seq if v else None, slot=to))
    return moves, assignments


def plan(req: EvaluateRequest, yard: Yard | None, p: Params | None = None) -> Plan:
    p = p or Params()
    st = State(req, yard)
    moves: list[Move] = []
    assignments: list[Assignment] = []
    if yard is not None:
        cap, limit = 0, None
        if req.level == Level.LARGE:
            # 더 옮기는 대수(고른 차의 앞을 막아 함께 옮기는 차도 센다)는 기본으로 MEDIUM 에서 옮긴 대수까지 (재원 님 답)
            medium = len(_place(st, *_select(st, Level.MEDIUM, p))[0])
            cap = medium if p.large_max_extra is None else p.large_max_extra
            limit = medium + cap
        moves, assignments = _place(st, *_select(st, req.level, p, cap), limit)
    return Plan(moves=moves, assignments=assignments, summary=_summary(st, moves, assignments, p))
