"""시뮬레이션 모드가 읽는 생산계획서의 본보기를 만든다.

    python Tools/sim/make_plan.py [대수]

결과는 Content/Data/sim/production_plan.csv. 대수는 EV 공장 기준이고 나머지 다섯 공장은 같은 시간 동안 나오는 만큼 넣는다.
같은 공장 안에서는 줄 순서가 그 공장을 나오는 차례다.
실제 계획서가 생기면 같은 제목 줄로 이 파일을 바꿔 넣으면 된다 (형식은 docs/simulation.md).
"""
import csv
import json
import random
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
OUT = ROOT / "Content" / "Data" / "sim" / "production_plan.csv"

# 지역별 비중과 그 지역으로 가는 배. 값은 가정이다.
REGIONS = [("미국", 0.5, "S1"), ("유럽", 0.3, "S2"), ("중동", 0.2, "S2")]
# 공장과 차종, 차 한 대가 나오는 간격(초). Tools/layout/yard.py 의 FACTORIES 와 같은 값이다.
FACTORIES = [("EV", "GV90", 60.0), ("F1", "아이오닉 5", 150.0), ("F2", "GV80", 170.0), ("F3", "투싼", 190.0), ("F4", "팰리세이드", 160.0), ("F5", "G80", 180.0)]
# 대표 색이 정해진 차종은 그 색만 쓴다 (Content/Data/car_models.json). 나머지는 GV90 의 색 13종
MODEL_COLORS = {m["model"]: [c["name"] for c in m["colors"]]
                for m in json.loads((ROOT / "Content" / "Data" / "car_models.json").read_text(encoding="utf-8"))["models"] if m["colors"]}
COLORS = ["세이셸 베이지", "소노란 네이비", "우유니 화이트", "바에나 그린", "세빌 실버", "벨라 버건디", "타우포 그레이",
          "카프리 블루", "자이푸르 로즈", "비크 블랙", "코모 블루", "마칼루 그레이", "카디프 그린"]


def main():
    count = int(sys.argv[1]) if len(sys.argv) > 1 else 480           # 택트 60 초로 8 시간
    rng = random.Random(90)
    rows = []
    for factory, model, takt in FACTORIES:
        want, made = max(1, round(count * FACTORIES[0][2] / takt)), 0
        while made < want:
            # 같은 지역 차는 몇 대씩 이어서 나온다
            region, _, ship = rng.choices(REGIONS, weights=[r[1] for r in REGIONS])[0]
            for _ in range(rng.randint(2, 9)):
                if made == want:
                    break
                rows.append([len(rows) + 1, factory, "", model, rng.choice(MODEL_COLORS.get(model, COLORS)), region, ship])
                made += 1
    OUT.parent.mkdir(parents=True, exist_ok=True)
    with open(OUT, "w", encoding="utf-8-sig", newline="") as f:
        w = csv.writer(f)
        w.writerow(["seq", "factory", "vin", "model", "color", "region", "ship"])
        w.writerows(rows)
    share = {r[0]: sum(1 for row in rows if row[5] == r[0]) for r in REGIONS}
    print(f"생산계획서 {len(rows)}대 -> {OUT.relative_to(ROOT)}  " + "  ".join(f"{k} {v}" for k, v in share.items()))


if __name__ == "__main__":
    main()
