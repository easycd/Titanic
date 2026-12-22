"""시연용 데이터(C-06)를 만든다: 생산계획서, 시작할 때의 야적장 상태, 이벤트 본보기.

    python backend/scorer/demo/make_demo.py [--initial 2000] [--hours 16] [--seed 90] [--base-s 36000]

결과는 backend/scorer/data/demo/ 에 쓴다. unreal/ 아래 파일은 읽기만 한다.

  production_plan.csv  t=0 뒤에 공장을 나올 차. Unreal 의 생산계획서 양식(docs/simulation.md)에 plan_off_s 열을 더했다(제안)
  initial_yard.json    t=0 에 이미 칸에 서 있는 차. docs/dashboard/api.md 의 M1 `yard` 모양
  events.json          이벤트 세 종류의 본보기. docs/dashboard/backend.md 의 입력 범위 안의 값

값과 가정은 backend/scorer/README.md 에 적었다. 같은 인자로 돌리면 같은 결과가 나온다.
"""
import argparse
import csv
import json
import random
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[3]
UNREAL_DATA = ROOT / "unreal" / "Content" / "Data"
SCORER_DATA = ROOT / "backend" / "scorer" / "data"
OUT = SCORER_DATA / "demo"

# 공장, 차종, 한 대가 나오는 간격(초), VIN 앞 여덟 자리.
# EV 는 unreal/Tools/layout/plant.py 의 RATE(60초)와 TwinVehicleLog.h 의 FVinRule(KMT + GV9EA),
# 나머지는 unreal/Tools/layout/yard.py 의 FACTORIES(wmi + vds, takt)와 같은 값이다. check_demo.py 가 맞는지 본다.
FACTORIES = [("EV", "GV90", 60.0, "KMTGV9EA"), ("F1", "아이오닉 5", 150.0, "KMHKM81A"), ("F2", "GV80", 170.0, "KMUHB81B"),
             ("F3", "투싼", 190.0, "KMHJB81A"), ("F4", "팰리세이드", 160.0, "KMHR381A"), ("F5", "G80", 180.0, "KMTGB41B")]
# 지역별 비중과 그 지역의 배. unreal/Tools/sim/make_plan.py 와 같은 가정이다.
REGIONS = [("미국", 0.5, "S1"), ("유럽", 0.3, "S2"), ("중동", 0.2, "S2")]
# 같은 지역 차가 이어서 나오는 대수. make_plan.py 와 같은 가정이다.
RUN = (2, 9)
# 색 이름이 정해지지 않은 차종(GV90)이 돌려 쓰는 13종. make_plan.py 와 같다.
GV90_COLORS = ["세이셸 베이지", "소노란 네이비", "우유니 화이트", "바에나 그린", "세빌 실버", "벨라 버건디", "타우포 그레이",
               "카프리 블루", "자이푸르 로즈", "비크 블랙", "코모 블루", "마칼루 그레이", "카디프 그린"]
FIRST_SERIAL = 1000                                   # 공장마다 첫 차의 일련번호 (FVinRule::FirstSerial)
ROBOTS = {"B": 40, "C": 16}                           # 인계 구역별 로봇 조 (docs/dashboard/api.md yard.robots, Unreal 83fc301 에서 B 28 → 40)

VIN_VALUE = dict(zip("ABCDEFGHJKLMNPRSTUVWXYZ", [1, 2, 3, 4, 5, 6, 7, 8, 1, 2, 3, 4, 5, 7, 9, 2, 3, 4, 5, 6, 7, 8, 9])) | {str(d): d for d in range(10)}
VIN_WEIGHT = [8, 7, 6, 5, 4, 3, 2, 10, 0, 9, 8, 7, 6, 5, 4, 3, 2]


def make_vin(head, serial):
    """앞 여덟 자리 + 검증 숫자 + 연식 T + 공장 U + 일련번호 여섯 자리. TwinVehicleLog.cpp 의 MakeVin 과 같은 규칙."""
    text = f"{head}0TU{serial % 1000000:06d}"
    rest = sum(VIN_VALUE[c] * w for c, w in zip(text, VIN_WEIGHT)) % 11
    return text[:8] + ("X" if rest == 10 else str(rest)) + text[9:]


def read_sailing():
    with open(UNREAL_DATA / "sim" / "sailing_plan.csv", encoding="utf-8-sig", newline="") as f:
        return [dict(ship=r["ship"], departure_s=int(float(r["departure_s"])), load_start_s=int(float(r["load_start_s"])),
                     capacity=int(r["capacity"])) for r in csv.DictReader(f)]


def read_colors():
    models = json.loads((UNREAL_DATA / "car_models.json").read_text(encoding="utf-8"))["models"]
    return {m["model"]: [c["name"] for c in m["colors"]] for m in models if m["colors"]}


def read_default_order():
    """로봇이 닿는 칸을 Unreal 기본 규칙의 채움 차례대로. tools/export_yard.bat 이 만든 파일이다."""
    path = SCORER_DATA / "yard_access.csv"
    if not path.exists():
        sys.exit(f"{path.relative_to(ROOT)} 가 없다. backend/scorer/tools/export_yard.bat 을 먼저 돌린다")
    with open(path, encoding="utf-8", newline="") as f:
        rows = sorted(csv.DictReader(f), key=lambda r: int(r["default_order"]))
    return [r["slot"] for r in rows]


def make_cars(initial, horizon_s, rng, colors):
    """공장마다 t<0 에 나온 차(initial 대를 생산 속도대로 나눔)와 0 <= t < horizon_s 에 나올 차를 만든다."""
    # t=0 전에 이미 나온 대수를 생산 속도대로 나눈다. 반올림 때문에 합이 어긋나지 않게 나머지가 큰 공장부터 한 대씩 더한다
    rate = sum(1.0 / f[2] for f in FACTORIES)
    share = [initial * (1.0 / f[2]) / rate for f in FACTORIES]
    befores = [int(s) for s in share]
    for i in sorted(range(len(FACTORIES)), key=lambda i: share[i] - befores[i], reverse=True)[:initial - sum(befores)]:
        befores[i] += 1
    cars = []
    for (factory, model, takt, head), before in zip(FACTORIES, befores):
        after = int((horizon_s - 1) // takt) + 1 if horizon_s > 0 else 0
        palette = colors.get(model, GV90_COLORS)
        region, left = None, 0
        for k in range(-before, after):
            if left == 0:
                region, _, ship = rng.choices(REGIONS, weights=[r[1] for r in REGIONS])[0]
                left = rng.randint(*RUN)
            left -= 1
            cars.append(dict(factory=factory, vin=make_vin(head, FIRST_SERIAL + before + k), model=model,
                             color=rng.choice(palette), region=region, ship=ship, plan_off_s=round(k * takt)))
    # 공장을 나오는 시각 순서로 seq 를 매긴다. 같은 공장 안의 차례는 그대로다
    order = {f[0]: i for i, f in enumerate(FACTORIES)}
    cars.sort(key=lambda c: (c["plan_off_s"], order[c["factory"]]))
    for i, c in enumerate(cars):
        c["seq"] = i + 1
    return cars


def make_events(base_s):
    """종류마다 하나씩. 재원이 Unreal 에서 잰 시연 이벤트(docs/dashboard/backend.md "가짜 응답으로 잰 값", 2026-12-21)와 같다.
    야적장 사용 불가는 최종 시연 이벤트: base_s(첫날 10:00)에 알리고 6시간 뒤(16:00)부터 B1 전체를 끝까지(duration_s null) 막는다."""
    return [
        dict(type="ZONE_CLOSED", target="B1", amount=1, start_s=base_s + 6 * 3600, duration_s=None),
        dict(type="AMR_FAULT", targets=["AMR-B05", "AMR-B17", "AMR-C03"], start_s=base_s, duration_s=6 * 3600),
        dict(type="DELIVERY_DELAY", target="F2", count=38, delay_s=2 * 3600, start_s=base_s),   # 한 번에 끝나는 종류라 duration_s 를 쓰지 않는다
    ]


def dump_json(value, level=0):
    """덩어리는 펼치고, 칸·차처럼 숫자와 글자만 든 작은 덩어리는 한 줄에 쓴다. 사람이 읽기 쉽고 파일도 작다."""
    pad = " " * level
    if isinstance(value, dict) and any(isinstance(v, (dict, list)) for v in value.values()):
        items = [f'{pad} {json.dumps(k, ensure_ascii=False)}: {dump_json(v, level + 1).lstrip()}' for k, v in value.items()]
        return pad + "{\n" + ",\n".join(items) + "\n" + pad + "}"
    if isinstance(value, list) and value and all(isinstance(v, dict) for v in value):
        return pad + "[\n" + ",\n".join(pad + " " + json.dumps(v, ensure_ascii=False) for v in value) + "\n" + pad + "]"
    return pad + json.dumps(value, ensure_ascii=False)


def main():
    sailing = read_sailing()
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--initial", type=int, default=2000, help="t=0 에 이미 서 있는 차 (기본 2000, 5차 회의 '하루치 2,000대')")
    ap.add_argument("--hours", type=float, default=16.0, help="t=0 부터 생산계획서에 넣을 시간 (기본 16, 2026-12-18 재원과 정함)")
    ap.add_argument("--seed", type=int, default=90)
    ap.add_argument("--base-s", type=int, default=36000,
                    help="이벤트 본보기의 시각 (기본 36000 = 첫날 10:00. 임시 값이고 재원이 시연 시각을 정하면 바꾼다)")
    args = ap.parse_args()

    rng = random.Random(args.seed)
    cars = make_cars(args.initial, round(args.hours * 3600), rng, read_colors())
    parked = [c for c in cars if c["plan_off_s"] < 0]
    plan = [c for c in cars if c["plan_off_s"] >= 0]

    order = read_default_order()
    if len(parked) > len(order):
        sys.exit(f"t=0 에 세울 차 {len(parked)}대가 칸 {len(order)}개보다 많다")
    # 먼저 나온 차부터 기본 규칙의 채움 차례대로 세운다 (가정). 한 열은 안쪽부터 차고, 가까운 열부터 찬다
    slots = [dict(slot=order[i], state="occupied", vin=c["vin"]) for i, c in enumerate(parked)]
    yard = dict(
        plan_ref="production_plan.csv",
        next_seq=plan[0]["seq"] if plan else len(cars) + 1,
        slots=slots,
        vehicles=[dict(vin=c["vin"], seq=c["seq"], region=c["region"], ship=c["ship"], state="PARKED") for c in parked],
        robots=dict(ROBOTS),
        closed_slots=[],
        ships=[dict(ship=s["ship"], departure_s=s["departure_s"], load_start_s=s["load_start_s"], capacity=s["capacity"], loaded=0)
               for s in sailing],
    )

    OUT.mkdir(parents=True, exist_ok=True)
    with open(OUT / "production_plan.csv", "w", encoding="utf-8-sig", newline="") as f:
        w = csv.writer(f, lineterminator="\n")
        w.writerow(["seq", "factory", "vin", "model", "color", "region", "ship", "plan_off_s"])
        w.writerows([c["seq"], c["factory"], c["vin"], c["model"], c["color"], c["region"], c["ship"], c["plan_off_s"]] for c in plan)
    (OUT / "initial_yard.json").write_text(dump_json(dict(base_s=0, yard=yard)) + "\n", encoding="utf-8")
    (OUT / "events.json").write_text(dump_json(dict(base_s=args.base_s, events=make_events(args.base_s))) + "\n", encoding="utf-8")

    def count(rows, key):
        out = {}
        for r in rows:
            out[r[key]] = out.get(r[key], 0) + 1
        return out

    print(f"t=0 에 서 있는 차 {len(parked)}대 (plan_off_s {parked[0]['plan_off_s'] if parked else '-'} ~ -1), "
          f"생산계획서 {len(plan)}대 (0 ~ {plan[-1]['plan_off_s'] if plan else '-'}초) -> {OUT.relative_to(ROOT)}")
    print("  공장별 계획서", count(plan, "factory"))
    print("  지역별 전체", count(cars, "region"), " 배별 전체", count(cars, "ship"))
    for s in sailing:
        print(f"  {s['ship']}: 한 척 {s['capacity']}대, 이 배로 잡힌 차 {count(cars, 'ship').get(s['ship'], 0)}대, 선적 {s['load_start_s']}초, 출항 {s['departure_s']}초")


if __name__ == "__main__":
    main()
