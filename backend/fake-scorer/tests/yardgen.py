"""시험용 대기장 상태 만들기. 열마다 안쪽부터 무작위 깊이까지 채운, 규칙에 맞는 상태를 만든다."""

from __future__ import annotations

import random

from app.yard import Yard

REGIONS = ["미국", "유럽", "중동"]


def make_m3(yard: Yard, level: str, *, fill: float = 0.7, seed: int = 7, zone: str = "B3",
            amount: float = 1.0, base_s: int = 138730, reserved_every: int = 40,
            ordered: bool = False, duration_s: int | None = 21600) -> dict:
    """ordered 이면 열마다 안쪽에 먼저 실을 차(S1, 미국 먼저)를 둔다. 실제 기본 규칙에 가까운 상태다."""
    rnd = random.Random(seed)
    slots, vehicles = [], []
    seq = 0
    for col in sorted(yard.columns.values(), key=lambda c: (c.zone, c.number)):
        seen = set()
        for start in (0, len(col.slots) - 1):
            side = tuple(col.side(start))
            if side in seen:
                continue
            seen.add(side)
            depth = len(side)
            n = sum(rnd.random() < fill for _ in range(depth))
            cars = [(rnd.choice(["S1", "S2"]), rnd.choice(REGIONS)) for _ in range(n)]
            if ordered:
                cars.sort(key=lambda c: (c[0], REGIONS.index(c[1])))
            for i, (ship, region) in zip(reversed(side[depth - n:]), cars):   # 안쪽부터 n칸
                seq += 1
                vin = f"TESTVIN{seq:010d}"
                state = "reserved" if seq % reserved_every == 0 else "occupied"
                slots.append({"slot": col.slots[i], "state": state, "vin": vin})
                vehicles.append({"vin": vin, "seq": seq, "region": region, "ship": ship,
                                 "state": "IN_TRANSIT" if state == "reserved" else "PARKED"})
    return {
        "level": level,
        "base_s": base_s,
        "yard": {
            "plan_ref": "production_plan.csv",
            "next_seq": seq + 1,
            "slots": slots,
            "vehicles": vehicles,
            "robots": {"B": 28, "C": 16},
            "closed_slots": [],
            "ships": [
                {"ship": "S1", "departure_s": base_s + 19670, "capacity": 1452, "loaded": 812},
                {"ship": "S2", "departure_s": base_s + 55670, "capacity": 1452, "loaded": 168},
            ],
        },
        "events": [{"type": "ZONE_CLOSED", "target": zone, "amount": amount,
                    "start_s": base_s, "duration_s": duration_s}],
    }
