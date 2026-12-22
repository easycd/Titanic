"""로봇 배분 jobs[].robots (api.md "로봇 배분", 2026-12-21).

대응안 생성(C-01, 연창)이 배분을 정하기 전까지 쓰는 임시 규칙. Unreal 가짜 응답의 규칙(docs/dashboard/backend.md
"서버가 없을 때 Unreal 의 가짜 응답")을 그대로 옮겼다. planner 에 robots(req, yard, moves, default_park) 가 생기면 그쪽을 쓴다.

- 야적장 사용 불가(미리 알림): 그 구역 moves 를 사용 불가 전에 다 옮길 전용 조 = 대수 × 8분 ÷ (start_s − base_s) 에 여유 15%,
  2조 이상, (조 수 − 주차 조)의 3분의 2 이하. 전용 조를 두면 주차 조를 기본보다 두 조 줄인다. 지금(start_s = base_s)이면 두지 않는다
- AMR 고장: 구역마다 고장 난 조 수 × 단계(1, 2, 3)만큼 주차 조를 줄인다
- 출고 지연: 두 구역 모두 단계 + 1 조만큼 주차 조를 줄인다
- 주차 조는 기본의 절반 아래로 줄이지 않는다. 무대응(NONE)은 주지 않는다
"""
from __future__ import annotations

import math

STEP = {"SMALL": 1, "MEDIUM": 2, "LARGE": 3}


def propose(req: dict, moves: list[dict], default_park: dict[str, int], yard, hub_of_lot: dict[str, str],
            t_move: float = 480.0) -> dict | None:
    step = STEP.get(req.get("level"))
    if not step:
        return None
    robots = req.get("yard", {}).get("robots") or {}
    base = req["base_s"]
    out: dict[str, dict] = {}

    def lower_park(h: str, k: int) -> None:
        floor = math.ceil(default_park[h] / 2)
        k = max(floor, k)
        cur = out.setdefault(h, {}).get("park")
        out[h]["park"] = k if cur is None else min(cur, k)

    for e in req.get("events", []):
        kind = e.get("type")
        if kind == "ZONE_CLOSED":
            lead = e.get("start_s", base) - base
            if lead <= 0:
                continue
            count: dict[str, int] = {}
            for m in moves:
                s = yard.slot.get(m.get("from_slot"))
                if s:
                    h = hub_of_lot[s["lot"]]
                    count[h] = count.get(h, 0) + 1
            for h, n_moves in count.items():
                if h not in robots or h not in default_park:
                    continue
                park = max(1, default_park[h] - 2)
                relocate = max(2, math.ceil(n_moves * t_move / lead * 1.15))
                relocate = min(relocate, (robots[h] - park) * 2 // 3)
                if relocate > 0:
                    out.setdefault(h, {})["relocate"] = relocate
                    cur = out[h].get("park")
                    out[h]["park"] = park if cur is None else min(cur, park)
        elif kind == "AMR_FAULT":
            down: dict[str, int] = {}
            for t in e.get("targets") or []:
                parts = t.split("-")
                if len(parts) == 2 and parts[1]:
                    down[parts[1][0]] = down.get(parts[1][0], 0) + 1
            for h, n in down.items():
                if h in default_park:
                    lower_park(h, default_park[h] - n * step)
        elif kind == "DELIVERY_DELAY":
            for h in default_park:
                lower_park(h, default_park[h] - (step + 1))
    return out or None
