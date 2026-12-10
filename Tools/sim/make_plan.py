"""시뮬레이션 모드가 읽는 생산계획서의 본보기를 만든다.

    python Tools/sim/make_plan.py [대수]

결과는 Content/Data/sim/production_plan.csv. 줄 순서가 라인을 나오는 차례다.
실제 계획서가 생기면 같은 제목 줄로 이 파일을 바꿔 넣으면 된다 (형식은 Docs/simulation.md).
"""
import csv
import random
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
OUT = ROOT / "Content" / "Data" / "sim" / "production_plan.csv"

# 지역별 비중과 그 지역으로 가는 배. 값은 가정이다.
REGIONS = [("미국", 0.5, "S1"), ("유럽", 0.3, "S2"), ("중동", 0.2, "S2")]
COLORS = ["세이셸 베이지", "소노란 네이비", "우유니 화이트", "바에나 그린", "세빌 실버", "벨라 버건디", "타우포 그레이",
          "카프리 블루", "자이푸르 로즈", "비크 블랙", "코모 블루", "마칼루 그레이", "카디프 그린"]


def main():
    count = int(sys.argv[1]) if len(sys.argv) > 1 else 480           # 택트 60 초로 8 시간
    rng = random.Random(90)
    rows = []
    while len(rows) < count:
        # 같은 지역 차는 몇 대씩 이어서 나온다
        region, _, ship = rng.choices(REGIONS, weights=[r[1] for r in REGIONS])[0]
        for _ in range(rng.randint(2, 9)):
            if len(rows) == count:
                break
            rows.append([len(rows) + 1, "", "GV90", rng.choice(COLORS), region, ship])
    OUT.parent.mkdir(parents=True, exist_ok=True)
    with open(OUT, "w", encoding="utf-8-sig", newline="") as f:
        w = csv.writer(f)
        w.writerow(["seq", "vin", "model", "color", "region", "ship"])
        w.writerows(rows)
    share = {r[0]: sum(1 for row in rows if row[4] == r[0]) for r in REGIONS}
    print(f"생산계획서 {len(rows)}대 -> {OUT.relative_to(ROOT)}  " + "  ".join(f"{k} {v}" for k, v in share.items()))


if __name__ == "__main__":
    main()
