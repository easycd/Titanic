"""make_demo.py 가 만든 시연용 데이터를 검사한다. 어긋난 것이 하나라도 있으면 1 로 끝난다.

    python backend/scorer/demo/check_demo.py

보는 것
  - 공장 표가 unreal/Tools/layout/yard.py, plant.py 와 같은가
  - 생산계획서: Unreal 양식의 열, seq 와 시각의 순서, VIN 규칙, 공장마다 간격, 차종·색·지역·배
  - 시작 상태: 칸이 있는 칸인가, 겹치지 않는가, 한 열이 안쪽부터 찼는가, 차와 칸이 서로 가리키는가
  - 이벤트: docs/dashboard/backend.md 의 입력 범위, 출고 지연에 늦출 차가 남아 있는가
"""
import csv
import json
import re
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import make_demo as M  # noqa: E402

ROOT = M.ROOT
DEMO = M.OUT
problems = []


def bad(message):
    problems.append(message)


def read_csv(path):
    with open(path, encoding="utf-8-sig", newline="") as f:
        return list(csv.DictReader(f))


def check_factories():
    text = (ROOT / "unreal" / "Tools" / "layout" / "yard.py").read_text(encoding="utf-8")
    found = {m["id"]: (m["model"], m["wmi"] + m["vds"], float(m["takt"])) for m in re.finditer(
        r'dict\(id="(?P<id>F\d)", name="[^"]*", model="(?P<model>[^"]*)", wmi="(?P<wmi>\w+)", vds="(?P<vds>\w+)", plant="U", takt=(?P<takt>[\d.]+)', text)}
    plant = (ROOT / "unreal" / "Tools" / "layout" / "plant.py").read_text(encoding="utf-8")
    takt, rate = (float(re.search(rf"^{k} = ([\d.]+)", plant, re.M).group(1)) for k in ("TAKT", "RATE"))
    found["EV"] = ("GV90", "KMTGV9EA", takt / rate)
    for factory, model, takt, head in M.FACTORIES:
        if found.get(factory) != (model, head, takt):
            bad(f"공장 표가 Unreal 과 다르다: {factory} 여기 {(model, head, takt)}, Unreal {found.get(factory)}")


def valid_vin(vin):
    if len(vin) != 17 or any(c not in M.VIN_VALUE for c in vin):
        return False
    rest = sum(M.VIN_VALUE[c] * w for c, w in zip(vin, M.VIN_WEIGHT)) % 11
    return vin[8] == ("X" if rest == 10 else str(rest))


def check_plan(plan, parked_vins, next_seq):
    header = list(plan[0].keys()) if plan else []
    if header != ["seq", "factory", "vin", "model", "color", "region", "ship", "plan_off_s"]:
        bad(f"생산계획서 열이 다르다: {header}")
    colors = M.read_colors()
    takt = {f[0]: f[2] for f in M.FACTORIES}
    model = {f[0]: f[1] for f in M.FACTORIES}
    ships = {r[0]: r[2] for r in M.REGIONS}
    seen, last, per_factory = set(parked_vins), None, {}
    for i, r in enumerate(plan):
        seq, off = int(r["seq"]), int(r["plan_off_s"])
        if seq != next_seq + i:
            bad(f"seq 가 이어지지 않는다: {i + 2}번째 줄 {seq}")
            break
        if last is not None and off < last:
            bad(f"seq 순서와 plan_off_s 순서가 다르다: seq {seq}")
        last = off
        if r["vin"] in seen or not valid_vin(r["vin"]):
            bad(f"VIN 이 겹치거나 규칙에 맞지 않는다: {r['vin']}")
        seen.add(r["vin"])
        f = r["factory"]
        if f not in takt or r["model"] != model[f] or r["color"] not in colors.get(r["model"], M.GV90_COLORS):
            bad(f"공장·차종·색이 맞지 않는다: seq {seq}")
        if ships.get(r["region"]) != r["ship"]:
            bad(f"지역과 배가 맞지 않는다: seq {seq} {r['region']} {r['ship']}")
        per_factory.setdefault(f, []).append(off)
    for f, offs in per_factory.items():
        want = [round(k * takt[f]) for k in range(len(offs))]
        if offs != want:
            bad(f"{f} 의 plan_off_s 가 0 부터 {takt[f]}초 간격이 아니다")
    if not plan or int(plan[0]["plan_off_s"]) != 0:
        bad("생산계획서가 0초에서 시작하지 않는다")


def check_yard(state, plan):
    yard = state.get("yard", {})
    for key in ("plan_ref", "next_seq", "slots", "vehicles", "robots"):
        if key not in yard:
            bad(f"시작 상태에 {key} 가 없다 (api.md M1 yard)")
    slots = {r["slot"]: r for r in read_csv(M.SCORER_DATA / "yard_slots.csv")}
    access = {r["slot"]: r for r in read_csv(M.SCORER_DATA / "yard_access.csv")}
    taken = {}
    for s in yard.get("slots", []):
        if s["slot"] not in access:
            bad(f"없는 칸이거나 로봇이 닿지 않는 칸: {s['slot']}")
        elif s["slot"] in taken:
            bad(f"한 칸에 두 대: {s['slot']}")
        if s.get("state") not in ("occupied", "reserved"):
            bad(f"칸 상태가 이상하다: {s}")
        taken[s["slot"]] = s["vin"]
    vehicles = {v["vin"]: v for v in yard.get("vehicles", [])}
    if set(taken.values()) != set(vehicles) or len(taken) != len(vehicles):
        bad(f"칸의 차({len(taken)})와 차 목록({len(vehicles)})이 서로 맞지 않는다")
    for v in vehicles.values():
        if not valid_vin(v["vin"]) or v["seq"] >= yard.get("next_seq", 0) or v.get("state") != "PARKED":
            bad(f"서 있는 차가 이상하다: {v}")
    if plan and int(plan[0]["seq"]) != yard.get("next_seq"):
        bad(f"next_seq({yard.get('next_seq')})가 생산계획서의 첫 seq({plan[0]['seq']})와 다르다")
    # 한 열은 통로에서 먼 안쪽부터 찬다: 같은 열, 같은 통로 쪽에서 더 안쪽(rows_to_pass 가 큰) 칸이 비어 있으면 안 된다
    deepest_empty = {}
    for slot, a in access.items():
        if slot not in taken:
            key = (slots[slot]["zone"], slots[slot]["column"], a["aisle_side"])
            deepest_empty[key] = max(deepest_empty.get(key, -1), int(a["rows_to_pass"]))
    for slot in taken:
        a = access.get(slot)
        if a and int(a["rows_to_pass"]) < deepest_empty.get((slots[slot]["zone"], slots[slot]["column"], a["aisle_side"]), -1):
            bad(f"안쪽이 빈 채로 통로 쪽에 섰다: {slot}")
    if yard.get("robots") != M.ROBOTS:
        bad(f"로봇 조 수가 다르다: {yard.get('robots')}")


def check_events(events, plan):
    zones = {r["zone"] for r in read_csv(M.SCORER_DATA / "yard_slots.csv")}
    amrs = {f"AMR-{hub}{i:02d}" for hub, n in M.ROBOTS.items() for i in range(1, n + 1)}
    hours = {1, 3, 6, 12}
    for e in events.get("events", []):
        t = e.get("type")
        if t != "DELIVERY_DELAY" and not (e.get("duration_s") is None or e["duration_s"] in {h * 3600 for h in hours}):
            bad(f"{t} 의 duration_s 가 범위 밖: {e.get('duration_s')}")
        if t == "ZONE_CLOSED":
            if e.get("target") not in zones or e.get("amount") not in (0.25, 0.5, 0.75, 1):
                bad(f"ZONE_CLOSED 값이 범위 밖: {e}")
        elif t == "AMR_FAULT":
            ts = e.get("targets", [])
            if not 1 <= len(ts) <= 3 or any(x not in amrs for x in ts) or len(set(ts)) != len(ts):
                bad(f"AMR_FAULT 값이 범위 밖: {e}")
        elif t == "DELIVERY_DELAY":
            if e.get("target") not in {f"F{i}" for i in range(1, 6)} or not 1 <= e.get("count", 0) <= 100 \
                    or e.get("delay_s") not in {h * 3600 for h in (1, 2, 3, 6)} or "duration_s" in e:
                bad(f"DELIVERY_DELAY 값이 범위 밖: {e}")
            left = sum(1 for r in plan if r["factory"] == e.get("target") and int(r["plan_off_s"]) >= e["start_s"])
            if left < e.get("count", 0):
                bad(f"출고 지연: {e.get('target')} 에서 {e['start_s']}초 뒤에 나올 차가 {left}대뿐이라 {e['count']}대를 늦출 수 없다")
        else:
            bad(f"모르는 이벤트 종류: {t}")


def main():
    plan = read_csv(DEMO / "production_plan.csv")
    state = json.loads((DEMO / "initial_yard.json").read_text(encoding="utf-8"))
    events = json.loads((DEMO / "events.json").read_text(encoding="utf-8"))
    check_factories()
    check_plan(plan, {v["vin"] for v in state["yard"]["vehicles"]}, state["yard"]["next_seq"])
    check_yard(state, plan)
    check_events(events, plan)
    for p in problems[:30]:
        print("어긋남:", p)
    print(f"생산계획서 {len(plan)}대, 시작 상태 {len(state['yard']['slots'])}대, 이벤트 {len(events['events'])}개: 어긋남 {len(problems)}건")
    return 1 if problems else 0


if __name__ == "__main__":
    sys.exit(main())
