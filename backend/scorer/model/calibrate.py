"""간이 모형을 계산 코어로 잰 값과 견준다 (MODEL.md "코어와 맞추기").

    python backend/scorer/model/calibrate.py [core_cars.csv] [선적을 시작한 EV 순번=300] [코어의 옮겨 세움 횟수=289] [코어의 B 조 수=40]

measure_core.bat 의 기본 실행(EV 400대, 택트 60초, 18,000초에 선적 시작)에서 선적을 시작한 순간 칸에 선 차로
모형의 요청을 만들고, 모형이 낸 숫자를 코어가 실제로 낸 숫자와 나란히 찍는다. 지역과 배는 measure_core.cpp 와 같은 규칙이다.
t_fixed 는 주갑판에 실린 차의 "칸에서 들려 내려지기까지"에서 이동 시간을 뺀 값의 중앙값으로 어림해 보여 준다.
"""
import statistics
import sys
import time
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import simple_model as M  # noqa: E402

REGION = ["미국", "유럽", "중동"]


def main():
    path = Path(sys.argv[1]) if len(sys.argv) > 1 else M.DATA / "measure" / "dev_8131a23" / "core_cars_base.csv"
    load_after = int(sys.argv[2]) if len(sys.argv) > 2 else 300
    core_reloc = int(sys.argv[3]) if len(sys.argv) > 3 else 289
    robots_b = int(sys.argv[4]) if len(sys.argv) > 4 else 40     # 코어의 B 조 수. 8131a23 은 40, 9da9429 까지는 28
    rows = M.read_csv(path)
    base = next(float(r["t_out"]) for r in rows if r["seq"] == str(load_after))     # 그 EV 차가 공장을 나온 순간 선적을 시작했다
    parked = [r for r in rows if 0 <= float(r["t_parked"]) <= base and r["slot_parked"] and float(r["t_loaded"]) > 0]
    keep_s, keep_v = [], []
    for r in parked:
        rank = int(r["seq"]) % 3
        vin = r["seq"]
        # 선적 시작 때 서 있던 칸 = 처음 주차한 칸 (선적 전에는 옮겨 세우지 않는다)
        keep_s.append(dict(slot=r["slot_parked"], state="occupied", vin=vin))
        keep_v.append(dict(vin=vin, seq=int(r["seq"]), region=REGION[rank], ship="S1" if rank == 0 else "S2", state="PARKED"))
    # 선적 시작 뒤에 나온 차는 대상이 아니지만, 주차에 남기는 조를 정하므로 계획서로 넘긴다
    plan = [dict(seq=r["seq"], factory=r["factory"], vin=r["seq"], region=REGION[int(r["seq"]) % 3],
                 ship="S1" if int(r["seq"]) % 3 == 0 else "S2", plan_off_s=str(int(float(r["t_out"]))))
            for r in sorted(rows, key=lambda r: float(r["t_out"])) if float(r["t_out"]) > base]
    req = dict(base_s=base, level="NONE", events=[], yard=dict(
        plan_ref="", next_seq=0, slots=keep_s, vehicles=keep_v, robots={"B": robots_b, "C": 16},
        ships=[dict(ship="S1", departure_s=10 ** 9, load_start_s=base, capacity=1452, loaded=0),
               dict(ship="S2", departure_s=10 ** 9, load_start_s=base, capacity=1452, loaded=0)]))

    yard = M.Yard()
    # t_fixed 어림: 주갑판 차의 (들려서 내려지기까지) - (칸 안 + 칸에서 배까지 이동)
    p = M.PARAMS
    resid = []
    for r in parked:
        if abs(float(r["deck_z"]) - 1.7) < 0.1 and r["slot"] in yard.slot and r["slot"] == r["slot_parked"]:
            s = yard.slot[r["slot"]]
            ex, ey = p["exit"][s["lot"]]
            travel = p["pitch"] * (s["rows"] + 1) / p["speed_slot"] + (abs(s["x"] - ex) + abs(s["y"] - ey) + p["road"][(s["lot"], r["ship"])]) / p["speed_loaded"]
            resid.append(float(r["t_loaded"]) - float(r["t_load_start"]) - travel)
    t_fixed = statistics.median(resid) if resid else p["t_fixed"]

    start = time.perf_counter()
    summary, detail = M.evaluate(req, plan, yard=yard, params=dict(t_fixed=t_fixed, rolling_loading=False))   # 코어 측정 도구는 한 번만 싣는다
    took = time.perf_counter() - start

    loaded = [r for r in rows if float(r["t_loaded"]) > 0]
    core_done = {s: max(float(r["t_loaded"]) for r in loaded if r["ship"] == s) for s in ("S1", "S2")}
    core_end = max(core_done.values())
    model_done = detail["done_s"]
    print(f"입력: 선적 시작 {base:.0f} s 에 서 있던 차 {len(keep_s)}대 (코어가 실은 차 {len(loaded)}대)")
    print(f"t_fixed 어림: {t_fixed:.0f} s (주갑판 {len(resid)}대의 중앙값)")
    print(f"{'':16}{'코어':>12}{'모형':>12}{'차이':>8}")
    def line(name, core, model):
        print(f"{name:16}{core:12.0f}{model:12.0f}{(model - core) / core * 100 if core else 0:7.0f}%")
    line("옮겨 세움", core_reloc, summary["relocations"])
    line("S1 마지막 (s)", core_done["S1"], model_done.get("S1", 0))
    line("S2 마지막 (s)", core_done["S2"], model_done.get("S2", 0))
    line("선적 시간 (s)", core_end - base, summary["load_time_s"])
    print(f"모형 계산 {took * 1000:.0f} ms. 남긴 조 {detail['reserve']}. 배별 대상 {detail['targets_by_ship']}")


if __name__ == "__main__":
    main()
