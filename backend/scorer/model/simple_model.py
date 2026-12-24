"""간이 모형 시제품 (C-02). backend/scorer/MODEL.md 의 계산 순서를 그대로 옮겼다. 파이썬 표준 라이브러리만 쓴다.

    python backend/scorer/model/simple_model.py <요청.json> [--moves 대응안.json] [--plan 생산계획서.csv]

요청은 명세 M3 모양(base_s, level, yard, events). 대응안은 {"moves": [...], "assignments": [...]}.
결과는 명세 6.4 의 summary 와, 숫자가 어디서 왔는지 보는 detail 이다.

아직 줄인 곳은 "줄임:" 으로 적었다.
"""
import argparse
import csv
import heapq
import json
import math
import os
import sys
from pathlib import Path

DATA = Path(__file__).resolve().parents[1] / "data"
# 운항 계획. 읽기만 한다. 이미지 안에서는 저장소 모양이 아니라서 SAILING_PLAN 으로 준다(Dockerfile)
SAILING = Path(os.environ.get("SAILING_PLAN") or Path(__file__).resolve().parents[3] / "unreal" / "Content" / "Data" / "sim" / "sailing_plan.csv")
RANK = {"미국": 0, "유럽": 1, "중동": 2}          # 선적 지역 순서 (yard.py 의 LOAD["order"])
NOT_TARGET = 99                                     # 이번에 싣지 않는 차. 앞을 막으면 옮겨야 한다
FOREVER = 10 ** 12

# 매개변수. 근거는 MODEL.md "매개변수"와 "코어로 잰 값"
PARAMS = dict(
    speed_loaded=2.5, speed_empty=3.0, speed_slot=1.2, pitch=5.6,
    t_fixed=96.0,                                   # 집기, 들기, 돌기, 내리기와 그 밖. calibrate.py 로 맞춤 (2026-12-21 develop 8131a23 코어, 두 실행 중앙값 101, 92 의 평균)
    exit={"A": (3360.0, -230.0), "B": (3360.0, -230.0), "C": (2930.0, -125.0)},   # 주차장에서 선적 도로로 나가는 곳 (어림)
    home={"B": (3358.0, -156.0), "C": (2278.0, -110.0)},                          # 인계 구역의 로봇 대기 자리 (layout.json)
    road={("A", "S1"): 240.0, ("A", "S2"): 370.0, ("B", "S1"): 240.0, ("B", "S2"): 370.0,
          ("C", "S1"): 430.0, ("C", "S2"): 700.0},                                # 선적 도로 입구에서 배까지 (simulation.md)
    hub_of_lot={"A": "B", "B": "B", "C": "C"},
    # 배 안 층: 채우는 차례대로 (이름, 자리, 같은 배 간격 초, 한 대에 더 걸리는 초).
    # 재원이 경사로 규칙을 푼 코어(feat/dashboard-hud 9da9429)로 잰 값. 고치기 전(배마다 경사로에 한 조)의 값은 MODEL.md
    deck=[("1.7", 156, 30, 0), ("6.7", 144, 17, 20), ("9.2", 144, 17, 60), ("11.7", 144, 16, 100),
          ("14.2", 144, 15, 150), ("16.7", 144, 15, 170), ("19.2", 144, 17, 220), ("21.7", 144, 17, 240),
          ("-3.3", 144, 17, 150), ("-0.8", 144, 17, 50)],
    # 코어에서 선적에 실제로 쓰이는 조 수의 위 한계. develop 8131a23 코어(경사로 두 줄, 세 층 동시, B 40조) 두 실행에 맞추고
    # Unreal 시연 실측(재원, backend.md)으로 검증 (MODEL.md). C 는 두 실행으로 정해지지 않아 남는 조 모두(16 - 주차 8)로 둔다.
    # 9da9429 코어(경사로 한 줄)에서는 B 7, C 5 였다
    loaders={"B": 10, "C": 8},
    # C-08 맞추기 스위치. 기본값은 지금 모양(B, 상한 있음, 배율 1)이라 숫자가 바뀌지 않는다.
    # A(상한 풀고 선적 한 대 시간을 늘림)는 CALIBRATION_A. 팀이 정하면 기본값을 바꾼다 (MODEL.md "C-08 맞추기 스위치")
    use_loaders_cap=True,                           # 거짓이면 loaders 상한을 쓰지 않는다
    job_scale=1.0,                                  # 선적 한 대의 로봇 시간(job_time)에 곱한다
    t_transit={"EV": 503, "F1": 359, "F2": 371, "F3": 302, "F4": 256, "F5": 287},  # 공장을 나와 칸에 서기까지 평균 (측정)
    k_reloc=1.0,                                    # 옮겨 세움에 곱하는 보정 계수 (양쪽 통로를 셈한 뒤 1.0 으로 맞음. MODEL.md)
    t_park_mean=240.0,                              # 주차 한 대에 로봇이 쓰는 시간. 코어 ParkingPairs 의 처음 값
    # 주차에 남기는 조의 기본값 (구역별). Unreal 은 주차 시간을 재서 정하는데(ParkingPairs) 시연 데이터에서 B 15, C 8 이 나온다
    # (측정: api.md "B 15→10조, C 8→6조", 재원 12-21 덜 바꿈 B 13 = 기본 − 2). 없는 구역은 위 식(reserve)으로 셈.
    # 모형의 식(t_park_mean 고정)으로는 B 12 가 나와 robots.park 를 Unreal 과 다른 기준으로 줄이게 된다 (#19 리뷰)
    park_default={"B": 15, "C": 8},
    closed_retrievable=False,                       # 막힌 구역의 차를 기간 중에 꺼낼 수 있는가. 못 꺼낸다 (2026-12-18 재원)
    delay_pushes_followers=False,                   # 출고 지연 때 뒤따르는 차도 밀리는가. 첫 count 대만 늦는다 (2026-12-18 재원)
    load_start_s=None,                              # None 이면 배마다 운항 계획의 load_start_s
    rolling_loading=True,                           # 배마다 선적 시작부터 load_batch_s 마다 새로 선 차를 더 넣는다 (Unreal 9da9429)
    load_batch_s=1800,                              # 더 넣는 간격 (Unreal: 30분)
    load_cutoff_h=2.0,                              # 선적 마감: 출항 이 시간 전 (Unreal LoadCutoffHours)
    ship_delay_on_time="delayed",                   # 배 지연 때 정시 기준: "delayed" 늦춰진 출항(Unreal 과 같음, 2026-12-22 재원), "original" 원래 출항
    # 재배치 전용 조 {"B": n, "C": m}. 예전 시험용 칸(run_grid.py --reloc-pairs). 이제는 evaluate 의 robots_plan 의 relocate 와 같다.
    # robots_plan 에 그 구역의 relocate 가 있으면 그쪽을 쓴다
    reloc_pairs=None,
    # 참이면 잰 배(base_s 뒤에 처음 떠나는 배)만 싣는다고 보고 요약 숫자를 그 배가 다 실릴 때까지로 센다. Unreal·yardsim 의 실제값(M6)과
    # 같은 구간이다(docs/dashboard/README.md "실제값", backend.md load_time_s). 계산 서버 응답은 거짓(두 배 모두)이고 비교(tools)에서만 켠다
    measure_next_ship=False,
    t_reloc_dedicated=480.0,                        # 재배치 전용 조가 한 대를 옮기는 시간. 대기 자리에서 나가 옮기고 돌아오며 열이 비기를 기다린 것까지 (실측 약 8분, api.md 2026-12-21)
    # 재배치 줄 고르기 (reloc_queue). 참이면 전용 조가 있는 구역의 재배치를 Unreal 코어(TwinYard PumpRelocations)처럼
    # 열이 빈 줄부터 맡기고, 길이 막힌 줄은 건너뛰며, 오래 못 옮기면 남은 줄을 포기한다. 거짓이면 목록 차례대로 기준 시각에 옮긴다고 본다.
    # 아래 세 시간은 yardsim(develop d09db2a 코어)의 B1 끝까지 폐쇄 MEDIUM 558건 평균 (측정, 2026-12-22)
    reloc_queue=False,
    reloc_inner_first=True,     # 코어 f4c851a 부터. False 면 그 전 코어(안쪽 칸 길을 막는 줄도 바로 맡김)
    t_reloc_job=456.0,                              # 전용 조가 한 대에 쓰는 시간 (일 시작부터 대기 자리로 돌아오기까지)
    t_reloc_col_from=206.0,                         # 일 시작부터 꺼내는 열을 다 쓰기까지
    t_reloc_col_to=365.0,                           # 일 시작부터 넣는 열을 다 쓰기까지
    t_reloc_enter=150.0,                            # 열이 비기 이만큼 전에 일을 시작해도 열에 닿을 때는 비어 있다 (어림, 맞춤)
)

# C-08 의 A 안 (2026-12-22, 계산). 재원 실측 다섯 가지(이벤트 없음, AMR NONE·SMALL, 지연 NONE·MEDIUM)의 S1 늦음 순서가 맞고
# 크기는 두 배쯤 크다. 오차 절댓값 합 A 372분, 지금(B) 346분. 아직 기본값이 아니다
CALIBRATION_A = dict(use_loaders_cap=False, job_scale=2.7)


def read_csv(path):
    with open(path, encoding="utf-8-sig", newline="") as f:
        return list(csv.DictReader(f))


class Yard:
    """칸, 줄, 열.
    줄(stack)은 (구역, 열, 들어가는 쪽)이고 안쪽(rows_to_pass 가 큰 칸)부터 찬다. 주차할 때 쓴다.
    열(column)은 (구역, 열)의 칸을 남쪽부터 늘어놓은 것이고 통로가 닿는 끝(S, N)을 안다. 꺼낼 때 쓴다."""

    def __init__(self, data=DATA):
        self.slot = {}
        for r in read_csv(data / "yard_slots.csv"):
            self.slot[r["slot"]] = dict(lot=r["lot"], zone=r["zone"], column=int(r["column"]), row=int(r["row"]),
                                        x=float(r["x_m"]), y=float(r["y_m"]))
        self.order = []
        self.stacks = {}
        self.columns = {}
        for r in sorted(read_csv(data / "yard_access.csv"), key=lambda r: int(r["default_order"])):
            s = self.slot[r["slot"]]
            s["rows"] = int(r["rows_to_pass"])
            s["stack"] = (s["zone"], s["column"], r["aisle_side"])
            self.stacks.setdefault(s["stack"], []).append(r["slot"])
            col = self.columns.setdefault((s["zone"], s["column"]), dict(slots=[], exits=set()))
            col["slots"].append(r["slot"])
            col["exits"].add(r["aisle_side"])
            self.order.append(r["slot"])
        for k in self.stacks:
            self.stacks[k].sort(key=lambda sl: -self.slot[sl]["rows"])      # 안쪽부터
        for col in self.columns.values():
            col["slots"].sort(key=lambda sl: self.slot[sl]["row"])          # 남쪽부터

    def deeper(self, slot):
        s = self.slot[slot]
        return [x for x in self.stacks[s["stack"]] if self.slot[x]["rows"] > s["rows"]]

    def nearer(self, slot):
        s = self.slot[slot]
        return [x for x in self.stacks[s["stack"]] if self.slot[x]["rows"] < s["rows"]]


# ---------------------------------------------------------------- 이벤트 (기간이 있다)

def window(e):
    start = e.get("start_s", 0)
    dur = e.get("duration_s")
    return start, (start + dur if dur is not None else FOREVER)


def closures(yard, events, extra):
    """막힌 칸 목록 [(칸 집합, 시작, 끝)].
    yard.closed_slots 는 base_s 에 이미 막힌 칸(api.md): {"zone", "columns": [처음, 끝](양 끝 포함), "until_s"(끝까지면 null)}.
    예전 모양인 칸 이름 글자도 받는다(끝까지 막힘).
    ZONE_CLOSED 는 구역의 열을 열 번호 차례로 amount 비율만큼, start_s 부터 duration_s 동안 막는다 (backend.md)."""
    out = []
    names = set()
    for c in extra or []:
        if isinstance(c, str):
            names.add(c)
            continue
        lo, hi = (c.get("columns") or [0, 10 ** 6])[:2]
        until = c.get("until_s")
        slots = {k for k, s in yard.slot.items() if s["zone"] == c.get("zone") and lo <= s["column"] <= hi}
        out.append((slots, -FOREVER, FOREVER if until is None else until))
    if names:
        out.append((names, -FOREVER, FOREVER))
    for e in events:
        if e.get("type") == "ZONE_CLOSED":
            cols = sorted({s["column"] for s in yard.slot.values() if s["zone"] == e["target"]})
            shut = set(cols[:math.ceil(e.get("amount", 1) * len(cols))])
            out.append(({k for k, s in yard.slot.items() if s["zone"] == e["target"] and s["column"] in shut}, *window(e)))
    return out


def closed_at(closes, t):
    out = set()
    for slots, a, b in closes:
        if a <= t < b:
            out |= slots
    return out


def faults(events):
    """AMR_FAULT: (인계 구역, 시작, 끝) 목록. AMR-B17 → B. yard.robots 는 이벤트 전의 조 수로 본다 (PR #4 제안)."""
    out = []
    for e in events:
        if e.get("type") == "AMR_FAULT":
            for t in e.get("targets", []):
                out.append((t.split("-")[1][0], *window(e)))
    return out


def delay_ships(ships, events):
    """SHIP_DELAY: target 배의 출항(departure_s)을 delay_s 만큼 미룬다. 선적 시작(load_start_s)은 이벤트 시각(start_s)에
    아직 시작 전이면 같이 미루고, 이미 싣고 있으면 그대로 둔다(싣던 배는 계속 싣고 늦게 떠난다).
    ships 를 고치고, 배마다 원래 출항 시각과 yard.ships 에 없는 배 이름 목록을 돌려준다.
    줄임: 입항은 따로 보지 않는다. 선적 시작이 곧 배가 부두에 있는 때다"""
    original = {k: s["departure_s"] for k, s in ships.items()}
    unknown = []
    for e in events:
        if e.get("type") != "SHIP_DELAY":
            continue
        s = ships.get(e.get("target"))
        if s is None:
            unknown.append(e.get("target"))
            continue
        d = float(e.get("delay_s") or 0)
        if s.get("load_start_s") is not None and s["load_start_s"] >= e.get("start_s", 0):
            s["load_start_s"] = s["load_start_s"] + d
        s["departure_s"] = s["departure_s"] + d
    return original, unknown


def robots_at(robots, fault_list, hub, t):
    return max(1, robots.get(hub, 0) - sum(1 for h, a, b in fault_list if h == hub and a <= t < b))


def reserve(n, every, hub=None):
    """선적 중에도 주차에 남기는 조. park_default 에 구역이 있으면 그 값(Unreal 측정), 없으면
    코어의 ParkingPairs 와 같은 식: max(min(8, 전체/2), 주차 시간 / 입고 간격 × 1.5).
    every 는 이 구역으로 차가 들어오는 간격(초). 들어오는 차가 없으면 아래 한계만."""
    fixed = (PARAMS.get("park_default") or {}).get(hub)
    if fixed:
        return max(1, min(n - 1, fixed))
    floor = max(1, min(8, n // 2))
    if not every:
        return floor
    return max(floor, min(n - 1, math.ceil(PARAMS["t_park_mean"] / max(every, 1.0) * 1.5)))


def cap_of(p, hub):
    """선적에 쓰이는 조 수의 위 한계. use_loaders_cap 이 거짓이면 없음(None)"""
    return (p.get("loaders") or {}).get(hub) if p.get("use_loaders_cap", True) else None


def finish(start, work, hub, robots, fault_list, every, cap=None, park=None):
    """work(로봇 초)만큼의 일을, 시각에 따라 바뀌는 선적 조 수로 끝내는 시각.
    park 가 있으면 주차에 남기는 조를 기본 규칙(reserve) 대신 그 수로 둔다 (robots.<구역>.park, api.md)."""
    cuts = sorted({t for _, a, b in fault_list for t in (a, b) if t > start} | {FOREVER})
    t, left = start, work
    for nxt in cuts:
        n = robots_at(robots, fault_list, hub, t)
        k = max(1, n - (reserve(n, every, hub) if park is None else park))
        k = min(k, cap) if cap else k                 # 코어에서 선적에 실제로 쓰이는 조 수의 위 한계 (MODEL.md)
        if left <= k * (nxt - t):
            return t + left / k
        left -= k * (nxt - t)
        t = nxt
    return t


# ---------------------------------------------------------------- 시간

def exit_waits(exits, park, p):
    """공장 출구 대기 (C-04). 구역마다 주차 조 park[구역]개가 출구에 선 차례대로 차를 칸에 세운다.
    한 대에 t_park_mean(240초)만큼 묶인다. 대기 = 조가 와서 출발한 시각 − 출구에 선 시각 (backend.md).
    줄임: AMR 고장과 선적 시작 전후의 조 수 변화는 보지 않는다. 도착 간격이 고르게 들어와서, 조가 모자라면 대기가
    한꺼번에 커진다(240초 → 245초로 바꾸면 주차 B 10 조의 평균이 54초 → 313초). 측정 두 점에 억지로 맞추지 않았다 (MODEL.md)"""
    out = {}
    for hub, cars in exits.items():
        k = max(1, park.get(hub) or 1)
        free = [-FOREVER] * k                       # 조마다 다음에 비는 시각
        waits = []
        for ready, _ in sorted(cars):
            start = max(ready, heapq.heappop(free))
            waits.append(start - ready)
            heapq.heappush(free, start + p["t_park_mean"])
        out[hub] = waits
    return out


def delayed_off(yard_state) -> dict[int, float]:
    """yard.delayed: 앞서 적용한 출고 지연으로 늦춰졌고 base_s 에 아직 공장에 있는 차 {seq: 늦춰진 출고 시각} (api.md)"""
    return {int(d["seq"]): float(d["off_s"]) for d in (yard_state or {}).get("delayed") or []}


def planned_off(plan, events, next_seq=0, p=None, delayed=None):
    """생산계획서에 출고 지연(DELIVERY_DELAY)을 반영한 출고 시각. [(seq, 계획서 줄, 새 출고 시각)], 계획서 순서.
    next_seq 앞의 차(이미 나온 차)는 뺀다. 공장이 target 인 차 가운데 출고 시각이 start_s 이후인 앞 count 대가 delay_s 만큼 늦는다.
    뒤따르는 차는 밀리지 않는다(delay_pushes_followers, 2026-12-18 재원). 평가(evaluate)와 바뀐 계획(C-10, /plan)이 같이 쓴다.
    delayed({seq: off_s}, yard.delayed)의 차는 next_seq 앞이어도 넣고, 계획서의 plan_off_s 대신 off_s 에 나온다.
    이미 늦춰진 차라 이번 events 의 출고 지연은 이 차에 걸지도, count 로 세지도 않는다."""
    p = p or PARAMS
    delayed = delayed or {}
    delays = [e for e in events if e.get("type") == "DELIVERY_DELAY"]
    left = [e["count"] for e in delays]             # 요청은 고치지 않는다 (단계마다 같은 요청으로 부른다)
    push = {}                                       # 공장 -> 뒤따르는 차가 밀리는 초 (delay_pushes_followers)
    out = []
    for r in (plan or []):
        seq = int(r["seq"])
        if seq in delayed:
            out.append((seq, r, delayed[seq]))
            continue
        if seq < (next_seq or 0):
            continue
        off = int(r["plan_off_s"]) + push.get(r["factory"], 0)
        for i, e in enumerate(delays):
            if r["factory"] == e["target"] and off >= e["start_s"] and left[i] > 0:
                off += e["delay_s"]
                left[i] -= 1
                if left[i] == 0 and p["delay_pushes_followers"]:
                    push[r["factory"]] = push.get(r["factory"], 0) + e["delay_s"]
        out.append((seq, r, off))
    return out


def revised_plan(plan, events, next_seq=0, p=None, delayed=None):
    """C-10 바뀐 생산계획. 출고 시각이 바뀐 차만, 원래 값과 새 값을 남긴다 (seq 순서).
    delayed(yard.delayed)의 차도 넣는다. evaluate·planner 와 같은 차를 보게 (2026-12-24 우린 #55 리뷰)"""
    changes = []
    for seq, r, off in planned_off(plan, events, next_seq, p, delayed):
        old = int(r["plan_off_s"])
        if off != old:
            changes.append(dict(seq=seq, vin=r["vin"], factory=r["factory"], ship=r.get("ship") or None,
                                plan_off_s=old, new_plan_off_s=int(off), delay_s=int(off - old)))
    return changes


def job_time(yard, slot, ship, deck_extra, p):
    """로봇 한 조가 칸의 차를 배에 싣고 대기 자리로 돌아오기까지 (MODEL.md 의 t_load 에 돌아오는 길을 더함)."""
    s = yard.slot[slot]
    ex, ey = p["exit"][s["lot"]]
    hx, hy = p["home"][p["hub_of_lot"][s["lot"]]]
    road = p["road"][(s["lot"], ship)]
    out = p["t_fixed"] + p["pitch"] * (s["rows"] + 1) / p["speed_slot"] + (abs(s["x"] - ex) + abs(s["y"] - ey) + road) / p["speed_loaded"] + deck_extra
    back = (road + abs(ex - hx) + abs(ey - hy)) / p["speed_empty"] + deck_extra * 0.8
    return out + back


def reloc_queue(yard, occ, lines, pairs, closes, base, p):
    """재배치 전용 조 pairs 개가 목록 lines [(vin, from, to)] 를 옮기는 차례. Unreal 코어 TwinYard PumpRelocations 를 줄여 옮겼다.
    - 가장 먼저 비는 조가 비기 20초 전에 다음 줄을 정한다. 목록 차례대로 보되, 꺼낼 차나 넣을 칸까지 길이 막힌 줄은 뒤로 미룬다.
    - 옮겨 세우면 같은 열의 더 안쪽에 잡아 둔 칸(남은 줄의 넣을 칸)으로 갈 길이 막히는 줄은 미뤄 안쪽부터 채운다.
      그런 줄만 남아 30분(give_up / 2) 동안 아무것도 못 옮기면 그때 맡긴다 (코어 CutsReserved, 2026-12-22 f4c851a).
    - 꺼내는 열과 넣는 열이 곧(90초 안에) 비는 줄을 먼저 맡기고, 없으면 목록에서 가장 앞선 줄을 맡긴다.
    - 사용 불가가 시작된 칸에서 꺼내거나 그 칸으로 넣는 줄은 지운다(closed). 한 시간 동안 아무것도 못 옮기면 남은 줄을 포기한다(stuck).
    줄임: 길과 로봇끼리 비켜 가기는 보지 않고, 한 대의 시간과 열을 쓰는 시간은 평균(t_reloc_job, t_reloc_col_from, t_reloc_col_to)으로 둔다.
    새로 들어오는 차, 선적으로 칸을 떠나는 차는 보지 않는다. occ 를 고친다.
    반환: (옮긴 줄 [(vin, from, to, 시작 시각)], stuck 수, closed 수, 조가 모두 비는 시각)"""
    lead, soon, give_up, retry = 20.0, 90.0, 3600.0, 15.0     # 코어의 Lead, ColumnSoon, GiveUp, 다시 보는 간격
    free = [float(base)] * pairs
    busy = {}

    def col(s):
        return yard.slot[s]["zone"], yard.slot[s]["column"]

    def reach(s):                                   # 열의 어느 한 끝에서 그 칸까지 비었는가 (코어 Reach). 칸은 남쪽부터
        c = yard.columns[col(s)]
        sl = c["slots"]
        i = sl.index(s)
        return (("N" in c["exits"] and all(x not in occ for x in sl[i + 1:]))
                or ("S" in c["exits"] and all(x not in occ for x in sl[:i])))

    def cuts(b, reserved):                          # b 에 세우면 지금 닿는 같은 열의 잡아 둔 칸에 못 닿게 되는가 (코어 CutsReserved)
        rows = [r for r in yard.columns[col(b)]["slots"] if r != b and r in reserved and reach(r)]
        if not rows:
            return False
        occ[b] = None                               # 잠깐 세워 본다
        try:
            return any(not reach(r) for r in rows)
        finally:
            del occ[b]

    queue = list(lines)
    now = progress = float(base)
    done, stuck, closed = [], 0, 0
    while queue:
        k = min(range(pairs), key=free.__getitem__)
        t = max(now, free[k] - lead)
        shut = closed_at(closes, t)
        if shut:
            left = [ln for ln in queue if ln[1] not in shut and ln[2] not in shut]
            closed += len(queue) - len(left)
            queue = left
            if not queue:
                break
        pick = later = cut = None
        reserved = {ln[2] for ln in queue}
        for i, (vin, a, b) in enumerate(queue):
            if b not in occ and reach(a) and reach(b):
                if p["reloc_inner_first"] and cuts(b, reserved):
                    cut = i if cut is None else cut
                    continue
                if max(busy.get(col(a), -FOREVER), busy.get(col(b), -FOREVER)) <= t + soon:
                    pick = i
                    break
                if later is None:
                    later = i
        if pick is None:
            pick = later
        if pick is None and t - progress > give_up / 2:
            pick = cut
        if pick is None:
            if t - progress > give_up:
                stuck += len(queue)
                break
            now = t + retry
            continue
        vin, a, b = queue.pop(pick)
        wait = max(busy.get(col(a), -FOREVER), busy.get(col(b), -FOREVER)) - p["t_reloc_enter"]
        start = max(t + lead, free[k], wait)
        free[k] = start + p["t_reloc_job"]
        busy[col(a)] = max(busy.get(col(a), -FOREVER), start + p["t_reloc_col_from"])
        busy[col(b)] = max(busy.get(col(b), -FOREVER), start + p["t_reloc_col_to"])
        del occ[a]
        occ[b] = vin
        now = progress = t
        done.append((vin, a, b, start))
    return done, stuck, closed, max(free)


def move_time(yard, a, b, p):
    """칸 a 의 차를 칸 b 로 옮기고 대기 자리로 돌아오기까지 (amr_work_s 와 옮겨 세움 한 번)."""
    sa, sb = yard.slot[a], yard.slot[b]
    hx, hy = p["home"][p["hub_of_lot"][sa["lot"]]]
    go = (abs(hx - sa["x"]) + abs(hy - sa["y"])) / p["speed_empty"]
    carry = (abs(sa["x"] - sb["x"]) + abs(sa["y"] - sb["y"])) / p["speed_loaded"]
    back = (abs(sb["x"] - hx) + abs(sb["y"] - hy)) / p["speed_empty"]
    return p["t_fixed"] + p["pitch"] * (sa["rows"] + sb["rows"] + 2) / p["speed_slot"] + go + carry + back


def _far(x1, y1, x2, y2):
    return abs(x1 - x2) + abs(y1 - y2)              # 통로를 따라가므로 가로 + 세로 (job_time, move_time 과 같다)


def job_dist(yard, slot, ship, p):
    """선적 한 대에 로봇이 움직이는 거리(m). job_time 의 길에 대기 자리에서 칸까지 가는 길을 더한다
    (job_time 은 그 시간을 t_fixed 에 넣어 맞췄지만 거리는 따로 센다). Unreal 은 일의 동선(열쇠 점) 길이를 더한다 (TwinYard Totals)"""
    s = yard.slot[slot]
    ex, ey = p["exit"][s["lot"]]
    hx, hy = p["home"][p["hub_of_lot"][s["lot"]]]
    road = p["road"][(s["lot"], ship)]
    return (_far(hx, hy, s["x"], s["y"]) + p["pitch"] * (s["rows"] + 1) + _far(s["x"], s["y"], ex, ey)
            + 2 * road + _far(ex, ey, hx, hy))


def move_dist(yard, a, b, p):
    """칸 a 의 차를 칸 b 로 옮기고 대기 자리로 돌아오는 거리(m). move_time 과 같은 길"""
    sa, sb = yard.slot[a], yard.slot[b]
    hx, hy = p["home"][p["hub_of_lot"][sa["lot"]]]
    return (_far(hx, hy, sa["x"], sa["y"]) + _far(sa["x"], sa["y"], sb["x"], sb["y"]) + _far(sb["x"], sb["y"], hx, hy)
            + p["pitch"] * (sa["rows"] + sb["rows"] + 2))


def park_dist(yard, slot, p):
    """주차 한 대: 인계 구역에서 차를 받아 칸에 세우고 대기 자리로 돌아오는 거리(m)"""
    s = yard.slot[slot]
    hx, hy = p["home"][p["hub_of_lot"][s["lot"]]]
    return 2 * _far(hx, hy, s["x"], s["y"]) + p["pitch"] * (s["rows"] + 1)


def deck_level(deck, pos):
    """배 안 pos 번째 자리(0부터)가 들어가는 층. 채우는 차례는 주갑판, 위층, 아래 두 층 (simulation.md)."""
    for level in deck:
        if pos < level[1]:
            return level
        pos -= level[1]
    return deck[-1]


# ---------------------------------------------------------------- 옮겨 세움

def relocations_in(yard, occ, rank_of):
    """열마다 지역 차례대로 꺼내며 옮겨 세울 차를 센다. 통로가 양쪽인 열은 더 늦은 차가 덜 막은 쪽으로 꺼낸다(코어의 PlanNext).
    같은 지역 차가 앞을 막으면 그 차를 먼저 싣는다(옮기지 않음). 옮긴 차는 다시 막지 않는 곳으로 간다고 본다.
    결과: [(칸, 그 차를 옮기게 만든 차의 지역 차례)]"""
    out = []
    for col in yard.columns.values():
        line = col["slots"]
        rank = [rank_of(occ[sl]) if sl in occ else None for sl in line]
        if all(r is None for r in rank):
            continue
        gone = [r is None for r in rank]
        for r, i in sorted((r, i) for i, r in enumerate(rank) if r is not None and r != NOT_TARGET):
            if gone[i]:
                continue
            best = None
            for side in sorted(col["exits"]):          # 막은 차 수가 같으면 북쪽(N)을 먼저. 실행마다 같은 답이 나오게
                ahead = [j for j in (range(0, i) if side == "S" else range(i + 1, len(line))) if not gone[j]]
                later = [j for j in ahead if rank[j] > r]
                if best is None or len(later) < len(best[1]):
                    best = (ahead, later)
            ahead, later = best
            for j in ahead:
                if rank[j] > r:
                    out.append((line[j], r))
                gone[j] = True                      # 늦은 차는 옮기고, 같은 지역 차는 먼저 싣는다
            gone[i] = True
    return out


# ---------------------------------------------------------------- 계산

def robot_split(robots, plan):
    """robots_plan({"B": {"park": 8, "relocate": 6}, ...})을 api.md 의 받는 범위로 맞춘다.
    park 1 이상, relocate 0 이상, park + relocate 는 그 구역 조 수 − 1 이하. 넘으면 relocate 를 조 수 − 2 까지, 이어서 park 를 줄인다.
    결과: ({구역: park 또는 None}, {구역: relocate}, 모르는 구역 수)"""
    park, relocate, unknown = {}, {}, 0
    for h, v in (plan or {}).items():
        if h not in robots:
            unknown += 1                            # 모르는 구역 이름은 건너뛰고 blocked 에 1 을 더한다 (api.md)
            continue
        if not v:
            continue
        n = robots[h]
        r = max(0, int(v.get("relocate") or 0))
        k = v.get("park")
        k = None if k is None else max(1, int(k))
        if (k or 0) + r > n - 1:
            r = max(0, min(r, n - 2))
            if k is not None:
                k = max(1, min(k, n - 1 - r))
        park[h] = k
        if r:
            relocate[h] = r
    return park, relocate, unknown


def evaluate(req, plan=None, moves=(), assignments=(), yard=None, params=None, robots_plan=None):
    """robots_plan 은 M4 의 jobs[].robots 와 같은 모양 {"B": {"park": 8, "relocate": 6}, "C": {"park": 8}} (api.md, 2026-12-21).
    없으면 Unreal 기본 규칙(주차 조는 reserve, 재배치는 선적 조가 한다)."""
    p = dict(PARAMS, **(params or {}))
    yard = yard or Yard()
    base = req["base_s"]
    y = req["yard"]
    events = req.get("events", [])
    occ = {s["slot"]: s["vin"] for s in y.get("slots", []) if s.get("state") != "empty"}
    unknown = sorted(s for s in occ if s not in yard.slot)                 # 칸 목록에 없는 칸은 빼고 계산한다
    for s in unknown:
        del occ[s]
    veh = {v["vin"]: dict(v) for v in y.get("vehicles", [])}
    where = {vin: slot for slot, vin in occ.items()}
    closes = closures(yard, events, y.get("closed_slots"))
    fault_list = faults(events)
    robots = dict(y.get("robots", {"B": 40, "C": 16}))   # 없으면 api.md 의 예(Unreal 83fc301 의 조 수)
    # 로봇 배분 (api.md "로봇 배분 jobs[].robots", 2026-12-21). 예전 시험용 reloc_pairs 는 relocate 로 받는다
    split = {h: dict(v or {}) for h, v in (robots_plan or {}).items()}
    for h, n in (p.get("reloc_pairs") or {}).items():
        split.setdefault(h, {}).setdefault("relocate", n)
    park_of, reloc_pairs, unknown_hubs = robot_split(robots, split)
    # 재배치 전용 조는 moves 가 끝날 때까지 주차·선적 조에서 빠지고, 끝나면 선적 조로 돌아간다(아래 reloc_done 에서 기간을 정한다).
    # 줄임: 전용 조는 끝 번호, 주차 조는 앞 번호지만 AMR 고장은 늘 선적 조에서 빠진다고 본다
    ships = {s["ship"]: dict(s) for s in y.get("ships", [])}
    sailing = {r["ship"]: r for r in read_csv(SAILING)} if SAILING.exists() else {}
    for k, r in sailing.items():                    # yard.ships 가 없거나 load_start_s 가 빠졌으면 운항 계획에서 채운다
        s = ships.setdefault(k, dict(ship=k, departure_s=int(float(r["departure_s"])), capacity=int(r["capacity"]), loaded=0))
        s.setdefault("load_start_s", int(float(r["load_start_s"])))
    first_dep, unknown_ships = delay_ships(ships, events)
    # 정시 기준: 늦춰진 출항(기본, Unreal 도 운항 계획의 출항으로 판정, 2026-12-22 재원) 또는 원래 출항
    on_time_dep = {k: (first_dep[k] if p["ship_delay_on_time"] == "original" else s["departure_s"]) for k, s in ships.items()}
    if p.get("measure_next_ship"):                  # 잰 배만, 배 지연을 반영한 출항으로 고른다 (Unreal 실제값과 같은 구간). 다른 배의 차는 싣지 않는 차로 남아 앞을 막으면 옮긴다
        nxt = min((s for s in ships.values() if s["departure_s"] > base), key=lambda s: s["departure_s"], default=None)
        ships = {nxt["ship"]: nxt} if nxt else {}
    detail = {"unknown_slots": unknown, "faults": len(fault_list), "closures": [len(c[0]) for c in closes]}
    if unknown_ships:
        detail["unknown_ships"] = unknown_ships

    # 미리 알린 사용 불가(start_s > base_s)에 무대응이 아닌 단계를 적용하면, 그때부터 막힐 칸에 새 차를 세우지 않는다.
    # 무대응은 사용 불가가 시작될 때까지 그 칸에도 세운다 (api.md "재배치가 지켜야 할 조건")
    # 줄임: 사용 불가가 풀린 뒤에는 다시 세운다
    park_closes = [(slots, min(a, base) if a > base and req.get("level") != "NONE" else a, b) for slots, a, b in closes]

    shut_cache = {}

    def no_parking(t):                              # 차가 들어올 때마다 부르므로, 걸린 폐쇄가 같으면 다시 합치지 않는다
        key = tuple(i for i, (_, a, b) in enumerate(park_closes) if a <= t < b)
        if key not in shut_cache:
            shut_cache[key] = set().union(*(park_closes[i][0] for i in key))
        return shut_cache[key]

    # 3. 재배치 검사 (기준 시각에 바로 한다고 본다). Unreal 이 건너뛰는 조건과 같다 (api.md, backend.md)
    def fillable(slot, t):
        return (slot in yard.slot and slot not in occ and slot not in no_parking(t)
                and all(d in occ for d in yard.deeper(slot)))

    blocked = unknown_hubs
    moved = late_moves = 0
    amr_work = 0.0
    amr_dist = 0.0                                  # 로봇이 base_s 부터 움직인 거리(m). 재배치, 주차, 옮겨 세움, 선적을 더한다
    move_work = {}                                  # 인계 구역 -> 재배치에 로봇이 쓰는 시간. 기준 시각부터 그 구역 로봇의 일로 잡는다
    move_count = {}                                 # 인계 구역 -> 옮긴 대수 (전용 조가 있는 구역)

    def shuts_by(slot, t):
        """칸이 base 뒤, t 까지 사이에 막히기 시작하는가"""
        return not p["closed_retrievable"] and any(slot in slots and base < a <= t for slots, a, b in closes)

    queued = {}                                     # 인계 구역 -> [(vin, from, to)]. reloc_queue 일 때 전용 조가 있는 구역의 줄
    left_late = set()                               # 시간이 모자라 못 옮겨 그대로 남은 차의 칸
    late_dest = set()                               # 그 차가 가려던 칸 (비어 있어 그 바깥 칸을 받을 수 없다)
    taken = set()
    for m in sorted(moves, key=lambda m: m.get("order", 0)):
        a, b, vin = m.get("from_slot"), m.get("to_slot"), m.get("vin")
        if p["reloc_queue"] and a in yard.slot and p["hub_of_lot"][yard.slot[a]["lot"]] in reloc_pairs:
            # 코어가 목록을 받을 때 버리는 줄만 여기서 센다(QueueRelocations). 길과 사용 불가는 옮길 때 본다
            ok = (b in yard.slot and a != b and occ.get(a) == vin and veh.get(vin, {}).get("state") == "PARKED"
                  and yard.slot[a]["lot"] == yard.slot[b]["lot"] and b not in occ and b not in taken
                  and b not in closed_at(closes, base) and (p["closed_retrievable"] or a not in closed_at(closes, base)))
            if not ok:
                blocked += 1
                continue
            taken.add(b)
            queued.setdefault(p["hub_of_lot"][yard.slot[a]["lot"]], []).append((vin, a, b))
            continue
        ok = (a in yard.slot and b in yard.slot and occ.get(a) == vin and veh.get(vin, {}).get("state") == "PARKED"
              and yard.slot[a]["lot"] == yard.slot[b]["lot"] and all(n not in occ for n in yard.nearer(a)) and fillable(b, base)
              and (p["closed_retrievable"] or a not in closed_at(closes, base)))        # 막힌 칸의 차는 꺼낼 수 없다
        if not ok:
            blocked += 1
            # 앞 줄이 시간이 모자라 못 옮겨서 생긴 것이면(앞을 막은 차가 그대로 있거나, 안쪽을 채울 차가 안 왔다) 이 줄도 시간 탓으로 센다
            if (left_late or late_dest) and a in yard.slot and b in yard.slot and occ.get(a) == vin \
                    and veh.get(vin, {}).get("state") == "PARKED" and yard.slot[a]["lot"] == yard.slot[b]["lot"] \
                    and all(n not in occ or n in left_late for n in yard.nearer(a)) \
                    and b not in occ and b not in no_parking(base) and all(d in occ or d in late_dest for d in yard.deeper(b)) \
                    and (p["closed_retrievable"] or a not in closed_at(closes, base)):
                late_moves += 1
                left_late.add(a)
                late_dest.add(b)
            continue
        t_move = move_time(yard, a, b, p)
        hub_m = p["hub_of_lot"][yard.slot[a]["lot"]]
        # 이 차를 다 옮기는 시각. 사용 불가가 시작되기(start_s) 전에 끝나지 않으면 옮기지 못하고 blocked (api.md "재배치가 지켜야 할 조건")
        if hub_m in reloc_pairs:                    # 전용 조가 차례대로 나눠 옮긴다 (한 대 t_reloc_dedicated)
            done_m = base + (move_count.get(hub_m, 0) // reloc_pairs[hub_m] + 1) * p["t_reloc_dedicated"]
        else:                                       # 선적 조가 옮긴다. 줄임: 고장과 주차 조의 변화는 보지 않고 선적 시작 전의 조 수로 나눈다
            n0 = robots.get(hub_m, 1)
            k0 = max(1, n0 - (reserve(n0, 0, hub_m) if park_of.get(hub_m) is None else park_of[hub_m]))
            k0 = min(k0, cap_of(p, hub_m) or k0)
            done_m = base + (move_work.get(hub_m, 0.0) + t_move) / k0
        if shuts_by(a, done_m):
            blocked += 1
            late_moves += 1
            left_late.add(a)
            late_dest.add(b)
            continue
        amr_work += t_move
        amr_dist += move_dist(yard, a, b, p)
        move_work[hub_m] = move_work.get(hub_m, 0.0) + t_move
        move_count[hub_m] = move_count.get(hub_m, 0) + 1
        del occ[a]
        occ[b] = vin
        where[vin] = b
        moved += 1
    queue_done = {}                                 # 인계 구역 -> 전용 조가 모두 비는 시각 (reloc_queue)
    queue_skip = {}
    for h, lines in queued.items():
        done, stuck, shut, end = reloc_queue(yard, occ, lines, reloc_pairs[h], closes, base, p)
        for vin, a, b, _ in done:
            amr_work += p["t_reloc_job"]
            amr_dist += move_dist(yard, a, b, p)
            where[vin] = b
        move_count[h] = move_count.get(h, 0) + len(done)
        moved += len(done)
        blocked += stuck + shut
        late_moves += shut
        queue_done[h] = end
        queue_skip[h] = dict(stuck=stuck, closed=shut)
    if queued:
        detail["reloc_skipped"] = queue_skip                                # 옮기지 못한 줄: 길이 막힘(stuck), 사용 불가가 먼저 시작됨(closed)
    # 칸 배정. 오는 중(reserved)인 차는 기준 시각에 그 칸 대신 배정 칸으로 가는 것으로 본다(backend.md: reserved 는 assignments 로).
    # 줄임: 오는 중인 차는 처음부터 칸에 선 것으로 보므로(parked_at), 바뀐 칸까지의 이동 시간 차이는 셈하지 않는다
    reserved = {s["vin"]: s["slot"] for s in y.get("slots", []) if s.get("state") == "reserved" and occ.get(s["slot"]) == s["vin"]}
    seq_vin = {v.get("seq"): vin for vin, v in veh.items() if v.get("seq") is not None}
    assign = {}
    reassigned = 0
    for a in assignments:
        key = a.get("vin") or a.get("seq")
        vin = key if key in reserved else seq_vin.get(key)
        if vin in reserved:
            old, new = reserved.pop(vin), a["slot"]
            if new == old:
                continue
            if not fillable(new, base):             # 사용 불가, 찬 칸, 안쪽이 빈 칸은 받을 수 없다 (api.md)
                blocked += 1
                continue
            del occ[old]
            occ[new] = vin
            where[vin] = new
            reassigned += 1
            continue
        assign[key] = a["slot"]
    detail["reassigned"] = reassigned

    # 4. 앞으로 나올 차. 출고 시각(지연 반영) + 이동 시간에 칸에 선다
    def ship_start(s):
        return max(base, s.get("load_start_s", base) if p["load_start_s"] is None else p["load_start_s"])

    def ship_cutoff(s):
        return s["departure_s"] - p["load_cutoff_h"] * 3600

    load_start = min((ship_start(s) for s in ships.values()), default=base)
    # 배별 선적이면 마지막 마감까지 들어오는 차를 세운다. 한 번만 싣는 방식이면 선적 시작까지만
    horizon = max((ship_cutoff(s) for s in ships.values()), default=load_start) if p["rolling_loading"] else load_start
    # 이미 칸에 있거나 오는 중(reserved)인 차는 빼고. 공장마다 따로 나와서 next_seq 뒤의 차가 벌써 나왔을 수 있다
    # (yard_1000: seq 3666~3671 가운데 4대가 reserved). 빼지 않으면 한 차가 칸 두 개를 차지한다
    arrivals = [(off + p["t_transit"].get(r["factory"], 400), seq, r)
                for seq, r, off in planned_off(plan, events, y.get("next_seq", 0), p, delayed_off(y)) if r["vin"] not in where]
    arrivals.sort(key=lambda a: a[0])
    parked_at = {v: -FOREVER for v in occ.values()}  # 차가 칸에 선 시각. 기준 시각에 이미 선 차는 처음부터
    pointer = 0
    skip = {}                                       # 걸린 폐쇄(no_parking 의 집합)마다, 그 앞은 찼거나 막힌 칸뿐인 자리
    incoming = 0
    exits = {}                                      # 구역 -> [(공장 출구에 선 시각, 출구에서 칸까지 초)]
    parks = []                                      # (주차를 시작하는 때, 주차 한 대의 거리)
    for t, seq, r in arrivals:
        if t > horizon:
            break
        slot = assign.get(r["vin"]) or assign.get(seq)
        if slot is not None and not fillable(slot, t):
            blocked += 1
            slot = None
        if slot is None:                            # 기본 채움 차례. 막힌 칸은 건너뛰고, 열리면 다시 쓴다
            while pointer < len(yard.order) and yard.order[pointer] in occ:
                pointer += 1                        # 찬 칸은 다시 볼 필요가 없다
            shut = no_parking(t)
            n_order = len(yard.order)
            key = id(shut)
            k = max(pointer, skip.get(key, 0))      # 그 앞은 찼거나 같은 폐쇄로 막힌 칸뿐이라 다시 보지 않는다
            while k < n_order and (yard.order[k] in occ or yard.order[k] in shut):
                k += 1
            skip[key] = k
            while k < n_order and not (yard.order[k] not in occ and yard.order[k] not in shut
                                       and all(d in occ for d in yard.deeper(yard.order[k]))):
                k += 1
            if k == n_order:
                break
            slot = yard.order[k]
        occ[slot] = r["vin"]                        # 줄임: 선적으로 비는 칸은 다시 쓰지 않는다 (야적장이 넉넉하다)
        where[r["vin"]] = slot
        veh[r["vin"]] = dict(vin=r["vin"], seq=seq, region=r["region"], ship=r["ship"], state="PARKED")
        parked_at[r["vin"]] = t
        transit = p["t_transit"].get(r["factory"], 400)
        exits.setdefault(p["hub_of_lot"][yard.slot[slot]["lot"]], []).append((t - transit, transit))
        parks.append((t - transit, park_dist(yard, slot, p)))
        incoming += 1
    # 선적 중에 들어오는 차의 간격 (주차에 남기는 조를 정한다). 줄임: 두 구역에 로봇 수 비율로 나눈다
    later = [t for t, _, _ in arrivals if load_start < t <= load_start + 6 * 3600]
    rate = len(later) / (6 * 3600)
    total = sum(robots.values()) or 1
    every = {h: (1.0 / (rate * n / total) if rate else 0.0) for h, n in robots.items()}
    waits = exit_waits(exits, {h: park_of.get(h) or reserve(n, every[h], h) for h, n in robots.items()}, p)
    detail["exit_wait_by_hub"] = {h: dict(avg_s=round(sum(w) / len(w)), max_s=round(max(w)), cars=len(w)) for h, w in waits.items() if w}
    all_waits = [x for w in waits.values() for x in w]
    detail.update(load_start_s=load_start, incoming=incoming, parked=len(occ),
                  reserve={h: reserve(n, every[h], h) for h, n in robots.items()})

    # 5. 선적 줄. 배마다 선적 시작부터 마감(출항 load_cutoff_h 시간 전)까지 load_batch_s 마다, 그 배로 정해진 차 가운데
    #    칸에 선 차를 용량까지 줄에 넣는다(Unreal 9da9429 의 StartLoadingShip). 배가 비어 있는 차는 다음에 떠나는 배로.
    #    rolling_loading 이 거짓이면 배마다 선적 시작에 한 번만 넣는다(코어 측정 도구와 같은 방식)
    batches = []
    last_in = max([t for t in parked_at.values() if t > -FOREVER] + [load_start])   # 이 뒤로는 새로 서는 차가 없다
    for k, s in ships.items():
        t = ship_start(s)
        while True:
            batches.append((t, k))
            t += p["load_batch_s"]
            if not p["rolling_loading"] or t > ship_cutoff(s) or t > last_in + p["load_batch_s"]:
                break
    batches.sort()
    order_by_dep = sorted(ships, key=lambda k: ships[k]["departure_s"])
    room = {k: s["capacity"] - s.get("loaded", 0) for k, s in ships.items()}
    cars = sorted(occ.values(), key=lambda v: veh.get(v, {}).get("seq", 0))
    target = {}                                     # 차 -> (지역 차례, 배, 줄에 들어간 시각)
    for t, k in batches:
        nxt = next((x for x in order_by_dep if ships[x]["departure_s"] > t), None)
        for v in cars:
            if room[k] <= 0:
                break
            if v in target or parked_at.get(v, FOREVER) > t:
                continue
            info = veh.get(v, {})
            rank = RANK.get(info.get("region"), NOT_TARGET)
            if rank == NOT_TARGET or (info.get("ship") or nxt) != k:
                continue
            room[k] -= 1
            target[v] = (rank, k, t)
    detail["targets"] = len(target)
    detail["targets_by_ship"] = {k: sum(1 for _, s, _ in target.values() if s == k) for k in ships}
    detail["batches"] = len(batches)

    # 6. 옮겨 세움 (선적 대상 전체가 선 모습으로 센다. 줄임: 차가 들어오고 나가는 차례는 보지 않는다)
    moved_out = relocations_in(yard, occ, lambda v: target.get(v, (NOT_TARGET, None, 0))[0])
    # 잰 배(base_s 뒤에 처음 떠나는 배)만 싣는다고 보고 센 옮겨 세움. 다른 배의 차는 앞을 막으면 옮길 차로 본다.
    # 요약의 relocations, amr_distance_m 은 이 구간으로 센다 (Unreal·yardsim 실제값과 같은 구간, 2026-12-23 재원·연창 동의)
    measured = min((k for k in ships if ships[k]["departure_s"] > base), key=lambda k: ships[k]["departure_s"], default=None)
    moved_next = relocations_in(yard, occ, lambda v: (target[v][0] if v in target and target[v][1] == measured else NOT_TARGET))
    pre_dist = amr_dist                             # 기준 시각의 재배치까지 움직인 거리. 어느 구간이든 들어간다
    reloc_time = {}
    reloc_count = {}
    spare = {}                                      # 주차장 -> 옮겨 세울 때 갈 칸 (기본 채움 차례로 처음 비어 있고 안쪽이 찬 칸)
    for k in yard.order:
        lot = yard.slot[k]["lot"]
        if lot not in spare and k not in occ and all(d in occ for d in yard.deeper(k)):
            spare[lot] = k
    for sl, r in moved_out:
        key = (p["hub_of_lot"][yard.slot[sl]["lot"]], r)
        to = spare.get(yard.slot[sl]["lot"], sl)    # 줄임: 옮길 때마다 같은 칸까지의 거리로 본다
        reloc_time[key] = reloc_time.get(key, 0.0) + move_time(yard, sl, to, p)
        amr_dist += move_dist(yard, sl, to, p) * p["k_reloc"]
    reloc_dist_next = sum(move_dist(yard, sl, spare.get(yard.slot[sl]["lot"], sl), p) for sl, _ in moved_next) * p["k_reloc"]
    for v, (r, _, _) in target.items():
        key = (p["hub_of_lot"][yard.slot[where[v]]["lot"]], r)
        reloc_count[key] = reloc_count.get(key, 0) + 1
    shut_now = closed_at(closes, load_start)
    out_of_order = 0                                # 줄임: 옮길 빈 칸이 모자라는 경우만 센다
    for lot in "ABC":
        need = sum(1 for sl, _ in moved_out if yard.slot[sl]["lot"] == lot)
        free = sum(1 for k, s in yard.slot.items() if s["lot"] == lot and k not in occ and k not in shut_now)
        out_of_order += max(0, need - free)

    # 7. 시간. 한 대씩 싣는다. 줄에서 지금 차례인 지역의 차 가운데, 로봇이 먼저 비는 인계 구역의 차를 고른다(코어의 PumpLoading).
    #    인계 구역은 선적 조 수만큼 나눠 일하는 하나의 덩어리로 보고(hub_t), 배는 층마다의 경사로 간격으로 한 대씩 받는다(ship_t)
    def earliest(v, now):
        """차를 꺼낼 수 있는 시각. now 에 막혀 있는 폐쇄(a <= now < b)만 본다. 나중에 막힐 칸의 차는 막히기 전에 꺼낼 수 있다
        (연창의 PR #6 리뷰, 2026-12-21). 줄에 넣을 때와 꺼내기 시작할 때 두 번 본다"""
        if p["closed_retrievable"]:
            return -FOREVER
        sl = where[v]
        return max([b for slots, a, b in closes if sl in slots and a <= now < b] + [-FOREVER])   # 막힌 동안은 꺼낼 수 없다

    pending = sorted((t_in, veh.get(v, {}).get("seq", 0), v) for v, (_, _, t_in) in target.items())
    ready = {}                                      # (지역 차례, 인계 구역) -> 힙 [(seq, 차)]
    held = []                                       # 막힌 칸이라 기다리는 차 [(풀리는 시각, seq, 차)]
    hub_t = {}
    reloc_done = {}
    load_faults = list(fault_list)                  # 선적 조 수를 줄이는 것: AMR 고장과, 일하는 동안의 재배치 전용 조
    for h in robots:                              # 재배치는 기준 시각부터 선적 조가 한다. 선적 시작 전에 끝나면 영향이 없다
        if h in reloc_pairs:                      # 재배치 전용 조가 있으면 그 조가 따로 하고 선적은 기다리지 않는다
            reloc_done[h] = queue_done[h] if h in queue_done else base + math.ceil(move_count.get(h, 0) / reloc_pairs[h]) * p["t_reloc_dedicated"]
            load_faults += [(h, base, reloc_done[h])] * reloc_pairs[h]       # 다 옮기면 선적 조로 돌아간다 (api.md)
            hub_t[h] = load_start
            continue
        busy_until = finish(base, move_work.get(h, 0.0), h, robots, fault_list, every.get(h, 0.0), cap_of(p, h), park_of.get(h)) if move_work.get(h) else base
        reloc_done[h] = busy_until
        hub_t[h] = max(load_start, busy_until)
    detail["robots"] = {h: dict(park=park_of.get(h), relocate=reloc_pairs.get(h, 0)) for h in robots}   # 받는 범위로 맞춘 뒤의 배분
    detail["reloc_pairs"] = reloc_pairs
    detail["reloc_done_s"] = {h: round(t) for h, t in reloc_done.items()}   # 재배치가 끝나는 시각 (구역마다)
    detail["late_moves"] = late_moves                                       # 사용 불가가 시작되기 전에 못 옮겨 blocked 로 센 것(그 탓에 앞이 막힌 줄 포함)
    ship_t = {k: load_start for k in ships}
    deck_pos = {k: s.get("loaded", 0) for k, s in ships.items()}
    deck_total = sum(lv[1] for lv in p["deck"])
    done = {}
    trapped = {}                                    # 끝까지(duration_s null) 막힌 칸에 갇혀 싣지 못하는 차 -> 그렇게 안 시각
    now = load_start
    pi = 0
    queued = 0
    while pi < len(pending) or queued or held:
        while pi < len(pending) and pending[pi][0] <= now:
            _, seq, v = pending[pi]
            pi += 1
            if earliest(v, now) >= FOREVER:            # 끝까지 막힌 칸에 갇혔다. 싣지 못하므로 따로 센다
                trapped[v] = now
                continue
            if earliest(v, now) > now:
                heapq.heappush(held, (earliest(v, now), seq, v))
                continue
            r, _, _ = target[v]
            heapq.heappush(ready.setdefault((r, p["hub_of_lot"][yard.slot[where[v]]["lot"]]), []), (seq, v))
            queued += 1
        while held and held[0][0] <= now:
            _, seq, v = heapq.heappop(held)
            r, _, _ = target[v]
            heapq.heappush(ready.setdefault((r, p["hub_of_lot"][yard.slot[where[v]]["lot"]]), []), (seq, v))
            queued += 1
        if not queued:
            nexts = ([pending[pi][0]] if pi < len(pending) else []) + ([held[0][0]] if held else [])
            if not nexts:
                break
            now = max(now, min(nexts))
            continue
        r = min(k[0] for k, h in ready.items() if h)
        hubs = [k[1] for k, h in ready.items() if h and k[0] == r]
        hub = min(hubs, key=lambda h: hub_t[h])
        seq, v = heapq.heappop(ready[(r, hub)])
        queued -= 1
        t0 = max(hub_t[hub], now)                   # 꺼내기 시작하는 때 막혀 있으면 풀릴 때까지 다시 기다린다
        if earliest(v, t0) >= FOREVER:
            trapped[v] = t0
            continue
        if earliest(v, t0) > t0:
            heapq.heappush(held, (earliest(v, t0), seq, v))
            continue
        _, ship, _ = target[v]
        level = deck_level(p["deck"], deck_pos[ship] % deck_total)        # 갑판이 차면 그 배의 갑판만 비운다 (9da9429)
        deck_pos[ship] += 1
        work = job_time(yard, where[v], ship, level[3], p) * p.get("job_scale", 1.0)
        key = (hub, r)
        if reloc_count.get(key):
            work += reloc_time.get(key, 0.0) * p["k_reloc"] / reloc_count[key]   # 그 지역을 꺼내며 옮겨 세우는 시간을 나눠 얹는다
        hub_t[hub] = finish(max(hub_t[hub], now), work, hub, robots, load_faults, every.get(hub, 0.0), cap_of(p, hub), park_of.get(hub))
        ship_t[ship] = max(ship_t[ship], now) + level[2]
        done[v] = max(hub_t[hub], ship_t[ship])
        busy = [hub_t[k[1]] for k, h in ready.items() if h]
        now = max(now, min(busy) if busy else hub_t[hub])
    done_ship = {}
    for v, d in done.items():
        k = target[v][1]
        done_ship[k] = max(done_ship.get(k, base), d)
    detail["done_s"] = {k: round(t) for k, t in done_ship.items()}       # 배마다 마지막 대상 차가 실린 시각
    detail["hub_busy_until_s"] = {h: round(t) for h, t in hub_t.items()}
    detail["loaded_by_departure"] = {k: sum(1 for v, d in done.items() if target[v][1] == k and d <= ships[k]["departure_s"]) for k in ships}
    not_loaded = {k: sum(1 for v in trapped if target[v][1] == k) for k in ships}
    detail["not_loaded_by_ship"] = not_loaded       # 끝까지 막힌 칸에 갇혀 싣지 못한 대상 차 (배마다)
    end = max(done_ship.values(), default=base)
    # 거리는 base_s 부터 마지막 대상 차가 실릴 때(end)까지. 그 사이에 시작한 주차만 넣는다 (Unreal Totals 는 그 기간에 시작한 일)
    amr_dist += sum(job_dist(yard, where[v], target[v][1], p) for v in done)
    amr_dist += sum(d for t0, d in parks if base <= t0 <= end)
    detail["amr_distance_by_kind_m"] = dict(
        load=round(sum(job_dist(yard, where[v], target[v][1], p) for v in done)),
        park=round(sum(d for t0, d in parks if base <= t0 <= end)))

    # 잰 배의 구간 (2026-12-23 재원·연창 동의). Unreal·yardsim 의 실제값(M6)은 base_s 부터 잰 배가 다 실릴 때까지 잰다.
    # 선적 시간은 그 배의 마지막 차가 실린 때까지, 옮겨 세움과 거리는 그 배의 출항과 선적 완료 가운데 늦은 때까지(Unreal Totals 와 같다).
    # 두 배 모두 끝나는 때는 load_time_all_s 로 따로 준다. 추천과 대응안 고르기는 그 값을 본다.
    # 줄임: 그 구간 안에 실린 다른 배의 차는 거리에 넣지만, 그 차를 꺼내느라 옮겨 세운 것은 넣지 않는다
    if measured is not None:
        m_end = done_ship.get(measured, base)
        win_end = max(m_end, ships[measured]["departure_s"])
        load_time = m_end - base
        relocations = len(moved_next) * p["k_reloc"]
        dist = (pre_dist + reloc_dist_next + sum(job_dist(yard, where[v], target[v][1], p) for v, d in done.items() if d <= win_end)
                + sum(d for t0, d in parks if base <= t0 <= win_end))
        departures = int(measured in done_ship and not not_loaded[measured])
    else:                                           # 기준 시각 뒤에 떠나는 배가 없다. 모든 배로 센다
        load_time, relocations, dist = end - base, len(moved_out) * p["k_reloc"], amr_dist
        departures = sum(1 for k in ships if k in done_ship and not not_loaded[k])
    detail["measured_ship"] = measured

    summary = dict(
        relocations=round(relocations),             # 잰 배를 꺼내며 앞을 막은 차를 옮겨 세운 횟수
        out_of_order=out_of_order,
        blocked=blocked,
        # blocked 가운데 사용 불가가 시작되기 전에 시간이 모자라 못 옮긴 재배치 줄 (제안). Unreal 도 이 줄을 건너뛰고 blocked 에 더한다(api.md).
        # 대응안 생성은 이 줄만 걸린 안을 버리지 않고, 남은 차가 갇히는 만큼은 not_loaded 로 점수에 들어간다 (연창 12-23)
        late_moves=late_moves,
        load_time_s=round(load_time),               # base_s 부터 잰 배의 마지막 대상 차가 실리기까지 (backend.md "다음에 떠나는 배")
        load_time_all_s=round(end - base),          # 제안. base_s 부터 모든 배의 마지막 대상 차가 실리기까지. 추천·대응안 고르기가 본다
        exit_wait_avg_s=round(sum(all_waits) / len(all_waits)) if all_waits else 0,
        exit_wait_max_s=round(max(all_waits)) if all_waits else 0,
        departures=departures,                      # 잰 배가 대상 차를 모두 싣고 떠났으면 1
        moved=moved,
        # 정시: 출항 계획까지 대상 차를 모두 실었다. 갇혀서 못 실은 차가 있으면 시각과 상관없이 정시가 아니다 (팀 확인 전의 제안, 2026-12-21)
        # 배 지연(SHIP_DELAY)이 있으면 planned_s 는 정시 기준(ship_delay_on_time)의 출항, expected_s 는 늦춰진 출항부터 본다
        ships=[dict(ship=k, planned_s=round(on_time_dep[k]), expected_s=round(max(done_ship.get(k, base), s["departure_s"])),
                    on_time=max(done_ship.get(k, base), s["departure_s"]) <= on_time_dep[k] and not not_loaded[k],
                    # 대상 차를 모두 실은 시각(출항으로 자르지 않음). 못 싣는 차가 남거나 실을 차가 없으면 None (제안, 재원 2026-12-22 요청)
                    done_s=round(done_ship[k]) if k in done_ship and not not_loaded[k] else None,
                    not_loaded=not_loaded[k])           # 제안. 그 배의 대상 차 가운데 끝까지 막힌 칸에 갇혀 못 싣는 차 (재원 2026-12-23 요청)
               for k, s in sorted(ships.items())],
        not_loaded=sum(not_loaded.values()),        # 명세에 없는 칸(제안). 끝까지 막힌 칸에 갇혀 싣지 못한 대상 차
        amr_work_s=round(amr_work),
        amr_distance_m=round(dist),                 # 잰 배의 구간에 움직인 거리. 계산값 (MODEL.md)
    )
    return summary, detail


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("request")
    ap.add_argument("--moves", help='{"moves": [...], "assignments": [...]}')
    ap.add_argument("--plan", default=str(DATA / "demo" / "production_plan.csv"))
    args = ap.parse_args()
    req = json.loads(Path(args.request).read_text(encoding="utf-8"))
    act = json.loads(Path(args.moves).read_text(encoding="utf-8")) if args.moves else {}
    plan = read_csv(args.plan) if args.plan and Path(args.plan).exists() else None
    summary, detail = evaluate(req, plan, act.get("moves", []), act.get("assignments", []))
    json.dump(dict(level=req.get("level"), summary=summary, detail=detail), sys.stdout, ensure_ascii=False, indent=1)
    print()


if __name__ == "__main__":
    main()
