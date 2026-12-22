"""실험용 임시 대응안 생성기. 연창의 대응안 생성(C-01, app/planner.py)이 들어오기 전에 조건별 실험(C-07)을 돌리려고 둔다.

규칙은 docs/dashboard/backend.md 의 "서버가 없을 때 Unreal 의 가짜 응답"이다.
- NONE: 옮기지 않는다
- SMALL: 사용 불가 칸에 선 차 가운데 다음에 출항하는 배에 실을 차
- MEDIUM: 사용 불가 칸에 선 차 모두 (줄임: 그 칸으로 오던 차의 assignments 는 만들지 않는다)
- LARGE: MEDIUM 에 더해 같은 주차장 다른 구역에서 앞이 막힌 다음 배의 차를 선적 차례대로 MEDIUM 대수만큼
옮길 차 앞을 막은 차도 같이 옮기고(명세 6.3), 통로 쪽 차부터 order 를 준다. 옮겨 갈 칸은 같은 주차장에서 기본 채움 차례로,
안쪽부터 채울 수 있고 이벤트 동안 막히지 않는 칸을 고른다.
"""
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "model"))
import simple_model as M  # noqa: E402


def propose(req, yard):
    level = req.get("level")
    if level == "NONE":
        return [], []
    y = req["yard"]
    occ = {s["slot"]: s["vin"] for s in y.get("slots", []) if s.get("state") == "occupied"}
    veh = {v["vin"]: v for v in y.get("vehicles", [])}
    events = req.get("events", [])
    closes = M.closures(yard, events, y.get("closed_slots"))
    shut = set()                                    # 이벤트가 막는 칸 (기간 중 어느 때든)
    for slots, a, b in closes:
        shut |= slots
    if not shut:
        return [], []                               # AMR 고장, 출고 지연은 가짜 응답에서도 옮기는 차가 없다
    ships = sorted(y.get("ships", []), key=lambda s: s["departure_s"])
    nxt = next((s["ship"] for s in ships if s["departure_s"] > req["base_s"]), None)
    first_region = min(M.RANK, key=M.RANK.get)

    def next_ship_car(v):
        info = veh.get(v, {})
        return (info.get("ship") or "") == nxt if info.get("ship") else info.get("region") == first_region

    closed_cars = [sl for sl in occ if sl in shut]
    if level == "SMALL":
        picked = [sl for sl in closed_cars if next_ship_car(occ[sl])]
    else:
        picked = list(closed_cars)
    if level == "LARGE":
        lots = {yard.slot[sl]["lot"] for sl in closed_cars}
        extra = [sl for sl in occ if sl not in shut and yard.slot[sl]["lot"] in lots and next_ship_car(occ[sl])
                 and any(n in occ for n in yard.nearer(sl))]
        extra.sort(key=lambda sl: (M.RANK.get(veh.get(occ[sl], {}).get("region"), 99), veh.get(occ[sl], {}).get("seq", 0)))
        picked += extra[:len(picked)]

    # 앞을 막은 차도 같이, 통로 쪽부터
    want = set()
    for sl in picked:
        want.add(sl)
        want |= {n for n in yard.nearer(sl) if n in occ}
    order = sorted(want, key=lambda sl: (yard.slot[sl]["stack"], yard.slot[sl]["rows"]))
    moves = []
    taken = set(occ)
    busy_stacks = {yard.slot[sl]["stack"] for sl in order}     # 옮길 차가 남은 줄에는 세우지 않는다 (뒤에 꺼낼 차 앞을 막는다)
    for sl in order:
        lot = yard.slot[sl]["lot"]
        to = next((k for k in yard.order if yard.slot[k]["lot"] == lot and k not in taken and k not in shut
                   and yard.slot[k]["stack"] not in busy_stacks and all(d in taken for d in yard.deeper(k))), None)
        if to is None:
            continue
        taken.discard(sl)
        taken.add(to)
        moves.append(dict(order=len(moves) + 1, vin=occ[sl], from_slot=sl, to_slot=to))
    return moves, []
