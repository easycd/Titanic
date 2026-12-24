"""대응안 생성 (C-01, 연창). v3 (#19 로봇 배분, not_loaded 반영): 실을 차례가 막히는 기간에 걸리는 차만 미리 빼고, 무대응보다 나빠지지 않게 줄인다.

계산 서버는 단계마다 이 함수로 재배치 목록을 받고, 간이 모형(model/simple_model.py, C-02)으로 그 결과를 어림한다.

    propose(req, yard) -> (moves, assignments)
    propose_scored(req, yard) -> (moves, assignments, (summary, robots) 또는 None)   main.run 이 쓴다

- req: M3 를 dict 로 푼 것 (base_s, level, yard, events). 값이 없는 칸은 빠져 있다
- yard: simple_model.Yard. 여러 요청이 같이 쓰므로 고치지 않는다
- moves: [{"vin", "from_slot", "to_slot", "order"}]  이미 서 있는 차를 옮긴다 (명세 6.3)
- assignments: [{"vin" 또는 "seq", "slot"}]          아직 주차하지 않은 차가 설 칸 (명세 6.3)

실을 차례 어림: 무대응을 간이 모형으로 한 번 돌려 배마다 선적 시작과 다 실린 시각을 얻고, 그 배의 차를
(지역 차례, seq) 차례로 그 사이에 고르게 놓는다. 배가 정해지지 않은 차(ship 빈 글자)는 다음에 떠날 배의 차로 본다.
갇힘: 차가 선 칸이 막히는 동안(앞뒤 TRAP_MARGIN_S 여유)에 그 차를 실을 차례가 오면 갇힌다고 본다.
막힘이 그 차를 싣기 전에 끝나거나 실은 뒤에 시작하면 옮기지 않는다 (옮기면 선적과 같은 로봇 시간을 쓴다).

단계:
- SMALL : 갇힐 차 가운데 다음에 떠날 배의 차를 미리 빼고, 그 배의 새 차가 갇힐 칸에 서지 않게 배정한다
- MEDIUM: 갇힐 차 모두를 미리 빼고, 폐쇄 전에 들어오는 차 모두가 갇힐 칸에 서지 않게 배정한다.
          막힐 칸에 오는 중(reserved)인 차도 다른 칸을 준다
- LARGE : MEDIUM 에 더해, 같은 주차장에서 선적 때 앞을 막을 차를 미리 옮겨 본다
- 단계마다 옮길 차를 실을 차례가 이른 것부터 전부, 1/2, 0(배정만) 으로 줄여 간이 모형으로 돌리고
  (늦는 배 수, 못 싣는 차, 선적 시간, 옮긴 대수)가 가장 작은 안을 낸다. 같은 단계에서 옮기지 않는 안보다 나쁘면 빈 목록을 낸다
  (무대응이 아닌 단계는 옮기지 않아도 막힐 칸에 새 차를 세우지 않으므로 무대응과 결과가 다르다)
- 평가는 계산 서버(main.run)와 같이 robots() 의 로봇 배분을 넣어 한다. 사용 불가 전에 다 못 옮기는 꼬리는 잘라 다시 본다
- 기준 시각에 이미 막힌 칸의 차는 꺼낼 수 없다(closed_retrievable 거짓, 재원과 정함). 그 차는 옮기지 않는다
- AMR_FAULT, DELIVERY_DELAY 는 아직 옮기는 차가 없다

재배치가 지키는 조건 (api.md "재배치가 지켜야 할 조건", 간이 모형의 검사와 같음):
- 같은 주차장 안에서만 옮긴다
- 통로 쪽에 차가 있으면 그 차를 먼저 옮긴다 (작은 order). 오는 중인 차가 막고 있으면 그 차는 옮기지 않는다
- 받는 칸은 비어 있고, 언제든 막히지 않고, 안쪽 칸이 모두 찼다
- 받는 칸은 아직 비울 차가 남은 줄에는 두지 않는다 (다시 막지 않게)

받는 칸 고르기: 같은 줄 안쪽의 더 먼저 실릴 차를 새로 막는 수가 가장 적은 칸, 같으면 그 차를 배에 싣는 일 시간
(simple_model.job_time, 출구까지 거리)이 가장 짧은 칸.

배정(assignments)은 간이 모형이 앞으로 나올 차를 세우는 방식(출고 시각 + 이동 시간 차례, 기본 채움 차례)을 그대로 따라 하며,
기본 칸이 그 차를 가둘 칸일 때만 다른 칸을 준다. 생산계획서는 main.py 와 같이 yard.plan_ref 로 PLAN_DIR(없으면 data/demo)에서 찾는다.
"""
from __future__ import annotations

import bisect
import copy
import os
import sys
from functools import lru_cache
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "model"))
import simple_model  # noqa: E402  (RANK, NOT_TARGET, relocations_in 를 간이 모형과 같이 쓴다)

from . import baseline as none_cache  # noqa: E402  (무대응 계산을 main.run 과 나눠 쓴다)
from . import robots as robot_rule  # noqa: E402

RANK = simple_model.RANK
NOT_TARGET = simple_model.NOT_TARGET
P = simple_model.PARAMS
ROOT = Path(__file__).resolve().parents[1]


@lru_cache(maxsize=8)
def _read_plan(plan_ref: str):
    if not plan_ref:
        return None
    path = Path(os.environ.get("PLAN_DIR", ROOT / "data" / "demo")) / Path(plan_ref).name
    return simple_model.read_csv(path) if path.exists() else None


def get_plan(req: dict) -> list[dict] | None:
    """yard.plan_ref 로 생산계획서를 읽는다 (main.get_plan 과 같은 곳). 없으면 None"""
    return _read_plan(req["yard"].get("plan_ref") or "")


@lru_cache(maxsize=1)
def _sailing() -> dict:
    return {r["ship"]: r for r in simple_model.read_csv(simple_model.SAILING)} if simple_model.SAILING.exists() else {}


def ship_windows(req: dict) -> dict[str, tuple[float, float]]:
    """배마다 (선적 시작, 선적 마감). 간이 모형과 같이 yard.ships 에 load_start_s 가 없으면 운항 계획에서 채운다."""
    base = req.get("base_s", 0)
    ships = {s["ship"]: dict(s) for s in req["yard"].get("ships") or []}
    for k, r in _sailing().items():
        s = ships.setdefault(k, dict(ship=k, departure_s=int(float(r["departure_s"]))))
        s.setdefault("load_start_s", int(float(r["load_start_s"])))
    simple_model.delay_ships(ships, req.get("events", []))          # 배 지연(SHIP_DELAY)은 모형과 같이 미룬다
    return {k: (max(base, s.get("load_start_s", base)), s["departure_s"] - P["load_cutoff_h"] * 3600)
            for k, s in ships.items()}


def _closures(req: dict, yard):
    return simple_model.closures(yard, req.get("events", []), req["yard"].get("closed_slots"))


def closed_slots(req: dict, yard) -> set[str]:
    """언제든 막히는 칸 모두: yard.closed_slots(범위 모양 또는 칸 이름)와 ZONE_CLOSED. 간이 모형의 closures 를 그대로 쓴다.
    받는 칸으로 쓰지 않는다 (곧 막힐 칸에 넣지 않게)."""
    out: set[str] = set()
    for slots, _, _ in _closures(req, yard):
        out |= slots
    return out


def closed_now(req: dict, yard) -> set[str]:
    """기준 시각에 이미 막힌 칸. 그 칸의 차는 꺼낼 수 없다(closed_retrievable 거짓, 재원과 정함)."""
    if simple_model.PARAMS["closed_retrievable"]:
        return set()
    return simple_model.closed_at(_closures(req, yard), req.get("base_s", 0))


def traps(req: dict, yard) -> list[tuple[set[str], float, float]]:
    """막히는 칸 묶음 [(칸, 시작, 끝)]. 기준 시각 뒤에도 막혀 있는 것만."""
    base = req.get("base_s", 0)
    return [(sl, a, b) for sl, a, b in _closures(req, yard) if b > base]

TRAP_MARGIN_S = 1800                            # 실을 차례 어림의 앞뒤 여유
FOREVER_LIKE = 10 ** 11                         # 간이 모형이 '못 실음'을 이 위로 낸다


def ship_of(vehicle: dict, default: str | None) -> str | None:
    """차의 배. 아직 정해지지 않았으면(빈 글자) default(다음에 떠날 배)."""
    return vehicle.get("ship") or default


def first_ship(req: dict) -> str | None:
    """다음에 떠날 배: 선적 마감이 기준 시각 뒤인 배 가운데 마감이 가장 이른 배. yard.ships 가 없으면 운항 계획으로."""
    base = req.get("base_s", 0)
    left = [(hi, k) for k, (_, hi) in ship_windows(req).items() if hi > base]
    return min(left)[1] if left else None


_REACH: dict = {}


def _by_reach(yard, lot: str, ship: str | None) -> list[str]:
    """주차장의 칸을 배에 싣는 일 시간 차례로. 요청마다 같으므로 한 번만 만든다."""
    if (lot, ship) not in P["road"]:
        ship = next(k for (l, k) in P["road"] if l == lot)
    key = (id(yard), lot, ship)
    if key not in _REACH:
        slots = [sl for sl in yard.order if yard.slot[sl]["lot"] == lot]
        _REACH[key] = sorted(slots, key=lambda sl: simple_model.job_time(yard, sl, ship, 0, P))
    return _REACH[key]


_POS: dict = {}
_STACKS: dict = {}


def _reach_pos(reach: list[str]) -> dict[str, int]:
    """_by_reach 목록의 칸 -> 차례. 목록이 요청마다 같으므로 한 번만 만든다."""
    key = id(reach)
    if key not in _POS:
        _POS[key] = {sl: i for i, sl in enumerate(reach)}
    return _POS[key]


def _lot_stacks(yard, lot: str) -> list:
    """주차장의 줄 목록."""
    key = (id(yard), lot)
    if key not in _STACKS:
        _STACKS[key] = sorted({yard.slot[sl]["stack"] for sl in yard.order if yard.slot[sl]["lot"] == lot})
    return _STACKS[key]


def baseline(req: dict, yard, plan_rows):
    """무대응을 간이 모형으로 돌린 (summary, detail). req 의 단계와 상관없이 NONE 으로 돌린다
    (무대응이 아닌 단계는 막힐 칸에 새 차를 세우지 않아 결과가 다르다). main.run 과 같은 캐시를 쓰므로 고치지 않는다."""
    return none_cache.none_result(req, plan_rows, yard, simple_model.evaluate)


def robots(req: dict, yard, moves: list[dict], default_park: dict[str, int]) -> dict | None:
    """로봇 배분 jobs[].robots. main.run 이 이 함수가 있으면 M4 에 이 값을 내고, _score 도 같은 값으로 평가한다.
    지금은 app/robots.py 의 임시 규칙(Unreal 가짜 응답 규칙)을 그대로 쓴다. 그 규칙은 받는 범위
    (park ≥ 1, park + relocate ≤ 조 수 − 1)를 지킨다. 바꿀 때도 이 범위를 지켜야 낸 값과 평가한 값이 같다."""
    return robot_rule.propose(req, moves, default_park, yard, P["hub_of_lot"], P["t_reloc_dedicated"])


def load_estimates(req: dict, plan_rows, detail: dict, nxt: str | None) -> dict[str, float]:
    """차마다 실을 차례의 어림 시각. 배마다 (지역 차례, seq) 차례로 선적 시작과 다 실린 시각 사이에 고르게 놓는다."""
    y = req["yard"]
    windows = ship_windows(req)
    dep = {s["ship"]: s["departure_s"] for s in y.get("ships") or []}
    cars: dict[str, list] = {}
    for v in y.get("vehicles", []):
        r = RANK.get(v.get("region"), NOT_TARGET)
        k = ship_of(v, nxt)
        if r != NOT_TARGET and k in windows:
            cars.setdefault(k, []).append((r, v.get("seq") or 0, v["vin"]))
    late = simple_model.delayed_off(y)          # 늦춰져 아직 공장에 있는 차는 next_seq 앞이어도 센다
    for row in plan_rows or []:
        if int(row["seq"]) < y.get("next_seq", 0) and int(row["seq"]) not in late:
            continue
        r = RANK.get(row.get("region"), NOT_TARGET)
        k = ship_of(row, nxt)
        if r != NOT_TARGET and k in windows:
            cars.setdefault(k, []).append((r, int(row["seq"]), row["vin"]))
    out = {}
    for k, lst in cars.items():
        start = max(windows[k][0], req.get("base_s", 0))
        end = detail.get("done_s", {}).get(k, windows[k][1])
        if end > FOREVER_LIKE:
            end = dep.get(k, windows[k][1])
        lst.sort()
        n = len(lst)
        for i, (_, _, vin) in enumerate(lst):
            out[vin] = start + (i + 0.5) / n * max(0.0, end - start)
    return out


def trapped(slot: str, when: float | None, tr) -> bool:
    """slot 에 선 차를 when 무렵에 실으려는데 그 칸이 막혀 있는가."""
    if when is None:
        return False
    return any(slot in sl and a - TRAP_MARGIN_S <= when < b + TRAP_MARGIN_S for sl, a, b in tr)


# 배 단위 갇힘 (B1_PLANNER.md, 재원). 참이면 이미 서 있는 차는 차마다의 실을 차례 어림 대신, 그 배의 선적 기간
# (기준 시각 또는 선적 시작 ~ 무대응에서 다 실린 시각)이 막힘과 겹치면 갇힌다고 보고, 다음 배 차부터, 같은 배에서는
# 꺼내는 데 덜 옮기는 줄부터 옮긴다. 고르게 나눈 어림이 B1 의 앞 차례 S1 을 폐쇄 전에 실린다고 보지만 Core 에서는
# 대부분 갇히기 때문이다. 다만 간이 모형도 그 차를 폐쇄 전에 싣는다고 보아 이 목록을 더 나쁘게 평가하므로
# (yard_1000 B1 끝까지 MEDIUM 못 싣는 차 46 -> 221), 모형이 Core 와 맞을 때까지 끈다.
# yardsim 으로 견줄 때는 환경 변수 PLANNER_SHIP_TRAP=1 로 켠다.
SHIP_TRAP = os.environ.get("PLANNER_SHIP_TRAP") == "1"


def ship_spans(req: dict, detail: dict) -> dict[str, tuple[float, float]]:
    """배마다 (선적이 남은 기간의 시작, 무대응에서 다 실린 시각). 다 못 실으면 선적 마감."""
    base = req.get("base_s", 0)
    out = {}
    for k, (a, b) in ship_windows(req).items():
        done = detail.get("done_s", {}).get(k, b)
        out[k] = (max(a, base), b if done > FOREVER_LIKE else done)
    return out


def ship_trapped(slot: str, ship: str | None, spans: dict, tr) -> bool:
    """slot 에 선 ship 의 차가, 그 배를 싣는 기간 가운데 막힌 칸에 있게 되는가."""
    if ship not in spans:
        return False
    lo, hi = spans[ship]
    return any(slot in sl and lo < b + TRAP_MARGIN_S and a - TRAP_MARGIN_S <= hi for sl, a, b in tr)


def dig_order(targets: list[str], yard, occ: dict, ship: dict[str, str | None], dep: dict[str, float],
              est: dict[str, float]) -> list[str]:
    """옮길 칸 차례: 먼저 떠나는 배의 차부터, 같은 배에서는 그 배의 차 한 대를 꺼내는 데 옮길 차(바깥 차 포함)가
    적은 줄부터. 한 줄의 같은 배 차는 같이 꺼낸다. 폐쇄 전에 다 못 옮기면 꼬리가 잘리므로 싼 것을 앞에 둔다."""
    groups: dict[tuple, list[str]] = {}
    for sl in targets:
        groups.setdefault((yard.slot[sl]["stack"], ship[sl]), []).append(sl)
    cost = {}
    for sls in groups.values():
        deepest = max(sls, key=lambda s: len(yard.nearer(s)))
        n_out = 1 + sum(1 for n in yard.nearer(deepest) if n in occ)
        for sl in sls:
            cost[sl] = n_out / len(sls)
    return sorted(targets, key=lambda sl: (dep.get(ship[sl], FOREVER_LIKE), cost[sl], yard.slot[sl]["stack"],
                                           est.get(occ[sl], 0.0)))


class _Plan:
    """기준 시각의 칸 상태를 복사해 두고, 옮길 때마다 고친다. req 와 yard 는 고치지 않는다."""

    def __init__(self, req: dict, yard, closed: set[str]):
        self.yard = yard
        self.closed = closed
        y = req["yard"]
        self.vehicle = {v["vin"]: v for v in y.get("vehicles", [])}
        # 간이 모형처럼 오는 중(reserved)인 칸도 찬 것으로 본다
        self.occ = {s["slot"]: s.get("vin") for s in y.get("slots", [])
                    if s.get("state") != "empty" and s["slot"] in yard.slot}
        self.reserved = {s["slot"] for s in y.get("slots", []) if s.get("state") == "reserved"}
        self.pending: set[str] = set()          # 아직 비울 차가 선 칸
        # 받을 칸으로 쓰지 않을 칸: 기준 시각에 찬 칸과 이미 한 번 받을 칸으로 쓴 칸. Unreal 코어는 목록을 받을 때
        # 받을 칸이 그때 비어 있고 다른 줄이 잡지 않았는지만 보고, 아니면 그 줄을 건너뛴다(FYardFlow::QueueRelocations).
        # 목록 안에서 비운 칸에 다른 차를 넣으면 그 줄이 건너뛰어지고, 그 칸에 들어온 차를 다시 옮기는 줄도 생겼다
        self.no_reuse: set[str] = set(self.occ)
        self.moves: list[dict] = []
        self.by_lot: dict[str, list[str]] = {}
        for sl in yard.order:
            self.by_lot.setdefault(yard.slot[sl]["lot"], []).append(sl)
        # 줄은 안쪽부터 차므로 세울 수 있는 칸은 줄마다 많아야 하나(안쪽부터 처음 빈 칸)다. 그 칸만 칸 차례대로 들고 있다가
        # 칸이 차거나 빌 때 그 줄만 고친다. 전에는 받을 칸을 찾을 때마다 주차장의 칸을 처음부터 훑었다(대응안 생성 시간의 절반)
        self._front: dict[tuple, str | None] = {}           # 줄 -> 다음에 세울 칸. 다 찼으면 None
        self._cands: dict[int, list[tuple[int, str]]] = {}  # 칸 차례 목록(_by_reach) -> [(차례, 칸)] 막히지 않은 줄의 다음 칸
        self._cand_lot: dict[int, tuple[str, dict]] = {}    # 칸 차례 목록 -> (주차장, 칸 -> 차례)

    def parked(self, slot: str) -> bool:
        vin = self.occ.get(slot)
        return (vin is not None and slot not in self.reserved
                and self.vehicle.get(vin, {}).get("state") == "PARKED")

    def fillable(self, slot: str) -> bool:
        y = self.yard
        if slot in self.occ or slot in self.closed or slot in self.no_reuse:
            return False
        if any(p in self.pending for p in y.stacks[y.slot[slot]["stack"]]):
            return False                        # 비울 차가 남은 줄에 넣으면 다시 막는다
        return all(d in self.occ for d in y.deeper(slot))

    def _open(self, slot: str) -> bool:
        """받을 칸 목록에 넣을 수 있는 다음 칸인가"""
        return slot not in self.closed and slot not in self.no_reuse

    def _frontier(self, stack) -> str | None:
        """줄에서 다음에 세울 칸: 안쪽부터 처음 빈 칸. 그보다 안쪽은 모두 찼다(fillable 의 마지막 조건)."""
        return next((sl for sl in self.yard.stacks[stack] if sl not in self.occ), None)

    def _candidates(self, lot: str, reach: list[str]) -> list[tuple[int, str]]:
        """주차장 lot 에서 세울 수 있을지 모르는 칸(줄마다 다음 칸, 막힌 칸 빼고)을 reach 차례로."""
        key = id(reach)
        if key not in self._cands:
            pos = _reach_pos(reach)
            out = []
            for st in _lot_stacks(self.yard, lot):
                if st not in self._front:
                    self._front[st] = self._frontier(st)
                f = self._front[st]
                if f is not None and self._open(f):
                    out.append((pos[f], f))
            out.sort()
            self._cands[key] = out
            self._cand_lot[key] = (lot, pos)
        return self._cands[key]

    def _put(self, slot: str, vin) -> None:
        """slot 에 vin 을 세운다(vin 이 None 이면 비운다). 그 줄의 다음 칸이 바뀌면 들고 있는 목록도 고친다."""
        st = self.yard.slot[slot]["stack"]
        known = st in self._front
        old = self._front.get(st)
        if vin is None:
            self.occ.pop(slot, None)
        else:
            self.occ[slot] = vin
        if not known:
            return                              # 아직 아무 목록에도 들지 않은 줄
        new = self._frontier(st)
        self._front[st] = new
        if new == old:
            return
        lot = self.yard.slot[slot]["lot"]
        for key, (name, pos) in self._cand_lot.items():
            if name != lot:
                continue
            c = self._cands[key]
            if old is not None and self._open(old):
                del c[bisect.bisect_left(c, (pos[old], old))]
            if new is not None and self._open(new):
                bisect.insort(c, (pos[new], new))

    def relocate(self, slot: str, to: str) -> str:
        """slot 의 차를 to 로 (occ 만 고친다). 옮긴 차의 vin"""
        vin = self.occ[slot]
        self._put(slot, None)
        self._put(to, vin)
        self.no_reuse.add(to)                   # 찬 뒤에 넣는다: 목록에서 빼는 때와 넣는 때 _open 이 같은 답을 내야 한다
        return vin

    def region_rank(self, vin: str | None) -> int:
        return RANK.get(self.vehicle.get(vin, {}).get("region"), NOT_TARGET)

    def blocks(self, slot: str, rank: int) -> int:
        """slot 에 rank 인 차를 세우면 새로 앞을 막게 되는 차 수: 같은 줄 안쪽에서 더 먼저 실릴 차."""
        return sum(1 for d in self.yard.deeper(slot) if self.region_rank(self.occ.get(d)) < rank)

    def destination(self, lot: str | None, avoid: str, rank: int = NOT_TARGET, ship: str | None = None) -> str | None:
        """받을 칸. 새로 막는 차가 가장 적은 칸을, 같으면 배에 싣는 일 시간이 짧은(출구에 가까운) 칸을 고른다.
        칸을 일 시간 차례로 미리 줄 세워 두므로, 새로 막는 차가 없는 첫 칸이 답이다."""
        best, best_cost = None, None
        y = self.yard
        for name in ([lot] if lot else sorted(self.by_lot)):
            reach = _by_reach(y, name, ship)
            for _, sl in self._candidates(name, reach):     # 줄마다 다음 칸만, 칸 차례대로 (fillable 과 같은 칸)
                if sl == avoid or any(p in self.pending for p in y.stacks[y.slot[sl]["stack"]]):
                    continue                    # 비울 차가 남은 줄에 넣으면 다시 막는다
                cost = self.blocks(sl, rank)
                if cost == 0:
                    return sl
                if best_cost is None or cost < best_cost:
                    best, best_cost = sl, cost
        return best

    def move(self, slot: str, ship_default: str | None = None) -> bool:
        """slot 의 차를 같은 주차장의 다른 칸으로. 통로 쪽 차를 먼저 옮긴다. 못 옮기면 False."""
        if slot not in self.occ:
            return True                         # 이미 옮겼다
        ahead = sorted((n for n in self.yard.nearer(slot) if n in self.occ), key=lambda n: self.yard.slot[n]["rows"])
        if any(not self.parked(n) for n in ahead) or not self.parked(slot):
            return False                        # 오는 중인 차는 moves 로 옮길 수 없다
        for n in ahead + [slot]:
            v = self.vehicle.get(self.occ[n], {})
            to = self.destination(self.yard.slot[n]["lot"], n, self.region_rank(self.occ[n]), ship_of(v, ship_default))
            if to is None:
                return False
            vin = self.relocate(n, to)
            self.pending.discard(n)
            self.moves.append(dict(vin=vin, from_slot=n, to_slot=to, order=len(self.moves) + 1))
        return True


def load_rank(vehicle: dict) -> tuple:
    return RANK.get(vehicle.get("region"), NOT_TARGET), vehicle.get("seq") or 0


def arrivals(req: dict, plan) -> list[tuple[float, int, dict]]:
    """앞으로 나올 차 [(칸에 서는 시각, seq, 계획서 줄)]. 간이 모형의 4단계와 같은 계산.
    출고 시각은 simple_model.planned_off(출고 지연 포함)를 그대로 쓰고, 모형처럼 이미 칸에 있거나
    오는 중(reserved)인 차는 뺀다(#28). 따로 셈하면 지연 규칙이 바뀔 때 모형과 어긋난다(#12 리뷰, 우린)."""
    y = req["yard"]
    parked = {s["vin"] for s in y.get("slots", []) if s.get("state") != "empty" and s.get("vin")}
    out = [(off + P["t_transit"].get(r["factory"], 400), seq, r)
           for seq, r, off in simple_model.planned_off(plan, req.get("events", []), y.get("next_seq", 0), P,
                                                       simple_model.delayed_off(y))
           if r["vin"] not in parked]
    out.sort(key=lambda a: a[0])
    return out


def assign_arrivals(req: dict, yard, plan_rows, state: _Plan, tr, est, ships: set | None, nxt) -> list[dict]:
    """폐쇄가 끝나기 전에 들어오는 차를 간이 모형의 기본 채움 차례대로 세워 보고,
    그 칸이 그 차를 가둘 칸이면 언제든 막히지 않는 칸을 배정한다. ships 가 있으면 그 배의 차만."""
    last = max((b for _, _, b in tr), default=-1)
    occ = dict(state.occ)
    # 간이 모형과 같이 세운다: 무대응이 아닌 단계는 미리 알린 사용 불가 칸에 기준 시각부터 새 차를 세우지 않는다
    # (simple_model.evaluate 의 park_closes). 다르게 흉내 내면 배정한 칸의 안쪽이 모형에서는 비어 blocked 가 된다
    base = req.get("base_s", 0)
    closes = [(sl, min(a, base) if a > base else a, b) for sl, a, b in _closures(req, yard)]
    order = yard.order
    trap_slots = set().union(*(sl for sl, _, _ in tr)) if tr else set()
    safe = [sl for sl in order if sl not in trap_slots and sl not in state.closed]
    out = []
    pointer = safe_ptr = 0
    n_order = len(order)
    shut_of: dict[tuple, set] = {}              # 걸린 폐쇄 묶음 -> 막힌 칸
    skip: dict[tuple, int] = {}                 # 걸린 폐쇄 묶음 -> 그 앞은 찼거나 막힌 칸뿐인 자리 (occ 는 늘기만 한다)

    def fillable(sl, shut):
        return sl not in occ and sl not in shut and all(d in occ for d in yard.deeper(sl))

    for t, _, r in arrivals(req, plan_rows):
        if t >= last:
            break
        while pointer < n_order and order[pointer] in occ:
            pointer += 1
        key = tuple(i for i, (_, a, b) in enumerate(closes) if a <= t < b)
        if key not in shut_of:
            shut_of[key] = set().union(*(closes[i][0] for i in key))
        shut = shut_of[key]
        k = max(pointer, skip.get(key, 0))
        while k < n_order and (order[k] in occ or order[k] in shut):
            k += 1
        skip[key] = k
        slot = next((order[j] for j in range(k, n_order) if fillable(order[j], shut)), None)
        if slot is None:
            break
        if slot in trap_slots and trapped(slot, est.get(r["vin"]), tr) and (ships is None or ship_of(r, nxt) in ships):
            while safe_ptr < len(safe) and safe[safe_ptr] in occ:
                safe_ptr += 1
            alt = next((safe[k] for k in range(safe_ptr, len(safe)) if fillable(safe[k], shut)), None)
            if alt is not None:
                slot = alt
                out.append(dict(vin=r["vin"], slot=alt))
        occ[slot] = r["vin"]
    return out


def score_key(summary: dict, n_moves: int) -> tuple:
    """작을수록 좋다: (늦는 배, 못 싣는 차, 선적 시간, 시간이 모자라 못 옮길 줄, 옮긴 대수). 못 싣는 차를 선적 시간보다 먼저 본다.
    덜 실으면 선적이 빨리 끝나므로, 안 보면 끝까지 폐쇄에서 무대응이 이긴다 (recommend.py 와 같은 차례).
    못 옮길 줄은 그 차가 갇히면 이미 못 싣는 차로 들어가므로, 같을 때 헛 줄이 적은 안을 고르는 데만 쓴다."""
    late = sum(1 for x in summary.get("ships", []) if not x.get("on_time"))
    # 선적 시간은 모든 배가 끝나는 때(load_time_all_s)로 본다. load_time_s 는 잰 배까지라 다음 배를 늦추는 안을 못 가린다 (재원 12-23)
    load_all = summary.get("load_time_all_s", summary["load_time_s"])
    return late, summary.get("not_loaded") or 0, load_all, summary.get("late_moves") or 0, n_moves


def _score(req: dict, plan_rows, yard, moves, assignments, default_park) -> tuple:
    """main.run 과 같이 로봇 배분을 넣어 평가한다.
    (score_key, blocked, 사용 불가 전에 못 옮긴 수, (summary, robots)). 마지막 것은 main.run 이 다시 평가하지 않게 넘긴다"""
    rb = robots(req, yard, moves, default_park)
    s, d = simple_model.evaluate(copy.deepcopy(req), plan_rows, moves, assignments, yard=yard, robots_plan=rb)
    return score_key(s, len(moves)), s["blocked"], d.get("late_moves", 0), (s, rb)


MAX_TRIM = 3                                    # 사용 불가 전에 못 옮기는 꼬리를 잘라 다시 볼 횟수


def propose(req: dict, yard) -> tuple[list[dict], list[dict]]:
    moves, assignments, _ = propose_scored(req, yard)
    return moves, assignments


def propose_scored(req: dict, yard) -> tuple[list[dict], list[dict], tuple | None]:
    """propose 와 같고, 고른 안을 평가한 (summary, robots) 를 같이 낸다. 평가하지 않았으면 None.
    main.run 은 이 값을 그대로 써서 같은 안을 간이 모형으로 한 번 더 돌리지 않는다 (LARGE 에서 평가 5번 → 4번)."""
    level = req.get("level")
    if level == "NONE":
        return [], [], None
    closed = closed_slots(req, yard)
    if not closed:
        return [], [], None                     # AMR_FAULT, DELIVERY_DELAY 는 아직 옮기지 않는다
    locked = closed_now(req, yard)              # 이미 막혀 꺼낼 수 없는 칸
    tr = traps(req, yard)
    plan_rows = get_plan(req)
    nxt = first_ship(req)
    _, none_detail = baseline(req, yard, plan_rows)
    est = load_estimates(req, plan_rows, none_detail, nxt)
    ships = {nxt} if level == "SMALL" else None

    probe = _Plan(req, yard, closed)

    spans = ship_spans(req, none_detail) if SHIP_TRAP else {}

    def is_target(sl):
        v = probe.vehicle.get(probe.occ[sl], {})
        caught = (ship_trapped(sl, ship_of(v, nxt), spans, tr) if SHIP_TRAP
                  else trapped(sl, est.get(v.get("vin")), tr))
        return (sl not in locked and probe.parked(sl) and probe.region_rank(probe.occ[sl]) != NOT_TARGET
                and (ships is None or ship_of(v, nxt) in ships) and caught)

    targets = sorted((sl for sl in probe.occ if sl in closed and is_target(sl)),
                     key=lambda sl: est.get(probe.occ[sl], 0.0))
    if SHIP_TRAP:
        ship_at = {sl: ship_of(probe.vehicle.get(probe.occ[sl], {}), nxt) for sl in targets}
        targets = dig_order(targets, yard, probe.occ, ship_at, {k: b for k, (_, b) in ship_windows(req).items()}, est)

    built: dict[tuple, tuple] = {}

    def build(slots):
        key = tuple(slots)
        if key not in built:                    # LARGE 는 targets 를 앞을 막을 차 찾기와 후보에 두 번 쓴다
            built[key] = _build(slots)
        return built[key]

    def _build(slots):
        state = _Plan(req, yard, closed)
        state.pending = set(slots)
        for sl in slots:
            state.move(sl, nxt)
        assignments = []
        if level in ("MEDIUM", "LARGE"):
            for sl in sorted(state.reserved & closed):
                vin = state.occ.get(sl)
                v = state.vehicle.get(vin, {})
                if vin and trapped(sl, est.get(vin), tr):
                    to = state.destination(None, sl, state.region_rank(vin), ship_of(v, nxt))
                    if to:
                        state.relocate(sl, to)
                        assignments.append(dict(vin=vin, slot=to))
        assignments += assign_arrivals(req, yard, plan_rows, state, tr, est, ships, nxt)
        return state, state.moves, assignments

    tries = [targets[:n] for n in sorted({len(targets), len(targets) // 2, 0}, reverse=True)]
    if level == "LARGE" and targets:            # 앞을 막을 차를 더 옮겨 본다 (MEDIUM 에 더해서. 갇힐 차가 없으면 옮기지 않는다)
        state, _, _ = build(targets)
        lots = {yard.slot[sl]["lot"] for sl in closed}
        blockers = [sl for sl, _ in simple_model.relocations_in(yard, state.occ, state.region_rank)
                    if yard.slot[sl]["lot"] in lots and sl not in closed and sl in probe.occ and probe.parked(sl)]
        blockers.sort(key=lambda sl: est.get(probe.occ[sl], 0.0))
        tries = [targets + blockers] + tries if blockers else tries

    default_park = none_detail["reserve"]
    # 견줄 기준은 무대응이 아니라 이 단계에서 옮기지 않는 안이다. 무대응이 아닌 단계는 옮기는 차가 없어도
    # 막힐 칸에 새 차를 세우지 않아(간이 모형, api.md) 결과가 무대응과 다르고, 빈 목록을 내면 그 결과가 된다
    key, _, _, scored = _score(req, plan_rows, yard, [], [], default_park)
    best = (key, [], [], scored)
    seen = set()
    for slots in tries:
        if tuple(slots) in seen:
            continue
        seen.add(tuple(slots))
        _, mv, asg = build(slots)
        if not mv and not asg:
            continue
        for _ in range(MAX_TRIM):
            key, blocked, late_moves, scored = _score(req, plan_rows, yard, mv, asg, default_park)
            # 사용 불가가 시작되기 전에 다 못 옮기는 차만 걸렸으면 뒤에서부터 그만큼 잘라 다시 본다.
            # 전용 조는 order 차례로 옮기므로 못 옮기는 것은 목록의 꼬리다
            if blocked and blocked == late_moves and len(mv) > late_moves:
                mv = mv[:len(mv) - late_moves]
                continue
            break
        # 시간이 모자라 못 옮긴 줄(late_moves)은 막힘으로 치지 않는다. 그 줄의 차가 갇히면 not_loaded 로 점수에 들어간다.
        # 길이 막히거나 받을 수 없는 칸처럼 규칙을 어긴 줄이 있는 안만 버린다 (연창 12-23: 순서를 바꾸면 그 줄은 꼬리의 S2)
        if blocked - late_moves == 0 and key < best[0]:
            best = (key, mv, asg, scored)
    return best[1], best[2], best[3]
