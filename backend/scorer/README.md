# backend/scorer

계산 서버 자리다. 이벤트가 났을 때 무대응과 대응안 세 단계의 예상치를 간이 모형으로 계산하고 하나를 추천한다. 담당은 우린, 연창이다. 서버와 주고받는 형식은 `docs/specs/02-interface.md`(PR #4, 아직 develop 에 없음)와 `docs/dashboard/api.md`를 따른다.

지금 있는 것은 시연용 데이터(Jira TTN-20, C-06)를 만드는 도구와 간이 모형(TTN-16, C-02)의 설계와 시제품이다. 계산 서버의 언어는 파이썬으로 정했다(2026-12-18 연창과). 도구는 파이썬 표준 라이브러리와, 계산 코어를 돌릴 때만 MSVC 를 쓴다.

## 폴더

| 자리 | 내용 |
| --- | --- |
| `tools/export_yard.bat` | 칸 목록(`data/yard_slots.csv`)과 칸마다 들어가는 쪽(`data/yard_access.csv`)을 Unreal 계산 코어로 뽑는다. `layout.json`이 바뀔 때만 다시 돌린다 |
| `tools/check_plan.bat` | 생산계획서를 Unreal 과 같은 파서(`FProductionPlan`)로 읽어 본다 |
| `tools/measure_core.bat` | 간이 모형의 매개변수(공장에서 칸까지 시간, 배 안 층마다 싣는 시간과 간격)를 계산 코어로 잰다. 결과는 `data/measure/`, 읽은 값은 `MODEL.md` |
| `tools/to_yardsim.py` | 단계마다 계산 서버의 대응안(moves, assignments, robots)과 이벤트를 yardsim 입력 폴더로 바꾼다(C-11). `plan.csv`(출고 지연 반영), `assignment.csv`(Core 배치 결과 읽기 모양 `vin,seq,slot`), `moves.csv`(`order,vin,seq,from_slot,to_slot`), `scenario.json`(로봇 배분, 사용 불가 칸 이름, 고장 조), `expected.json`(간이 모형 요약). `python -m tools.to_yardsim data/demo/yard_1000.json <폴더> --events <이벤트.json>` |
| `MODEL.md` | 간이 모형(C-02) 설계 초안과 코어와 견준 결과 |
| `model/simple_model.py` | 간이 모형 시제품. M3 요청과 대응안을 받아 summary 를 낸다 |
| `model/calibrate.py` | 시제품을 코어로 잰 값(`data/measure/`)과 견준다 |
| `app/` | 계산 서버(C-05, FastAPI). `main.py` 주소, `planner.py` 대응안 생성(C-01, 연창)이 들어갈 자리, `recommend.py` 추천(C-09, 임시 규칙), `models.py` M3·M4·M7·M8 (도현의 가짜 계산 서버에서 가져옴) |
| `tests/` | 계산 서버 API 테스트 (`pytest`) |
| `experiments/` | 조건별 실험(C-07). `run_grid.py`가 조건을 바꿔 네 단계를 돌려 `data/experiments/grid.csv`에 쓴다. 결과와 한계는 `experiments/README.md` |
| `demo/make_demo.py` | 시연용 생산계획서, 시작할 때의 야적장 상태, 이벤트 본보기를 `data/demo/`에 만든다 |
| `demo/check_demo.py` | 위 결과를 검사한다. 어긋나면 1 로 끝난다 |
| `data/` | 만든 결과. 다른 사람이 도구를 돌리지 않고 쓸 수 있게 올려 둔다 |

`unreal/` 아래 파일(계산 코어, `layout.json`, `sailing_plan.csv`, `car_models.json`, `yard.py`)은 읽기만 하고 고치지 않는다.

## 돌리는 법

```
backend\scorer\tools\export_yard.bat                 :: layout.json 이 바뀌었을 때만
python backend/scorer/demo/make_demo.py
python backend/scorer/demo/check_demo.py
backend\scorer\tools\check_plan.bat                  :: Unreal 이 계획서를 읽는지
```

`.bat` 을 돌리면 `'vswhere.exe' is not recognized` 가 한 줄 나오는데 vcvars 가 내는 것이고 빌드에는 영향이 없다.

`make_demo.py` 인자: `--initial`(t=0 에 서 있는 차, 기본 2000), `--hours`(계획서에 넣을 시간, 기본 16), `--seed`(기본 90), `--base-s`(이벤트 본보기의 시각, 기본 36000). 같은 인자면 같은 결과가 나온다.

## 계산 서버 띄우기 (C-05)

명세 `docs/specs/02-interface.md` 4절의 계산 서버 API(`POST /evaluate` M3 → M4, `POST /recommend` M7 → M8, `GET /health`)다. 주소, 메시지, 토큰(`SCORER_TOKEN`, `X-Scorer-Token`), 오류 모양은 도현의 가짜 계산 서버(`backend/fake-scorer`, PR #8)와 같아서 서버는 주소만 바꿔 끼우면 된다.

```
cd backend/scorer
python -m venv .venv
.venv\Scripts\activate
pip install -r requirements-dev.txt
pytest                                   :: 테스트 30개
uvicorn app.main:app --port 8001
```

- `/evaluate`는 `app/planner.py`의 `propose()`로 단계의 재배치 목록을 받아 간이 모형으로 요약 숫자를 낸다. `propose()`는 연창의 대응안 생성(C-01)이 들어갈 자리이고, 지금은 모든 단계가 빈 목록이라 네 단계의 숫자가 같다
- 앞으로 나올 차는 `yard.plan_ref`의 파일 이름으로 `PLAN_DIR`(없으면 `data/demo/`)에서 찾는다
- `exit_wait_avg_s`, `exit_wait_max_s`는 주차 조가 공장 출구의 차를 차례대로 칸에 세우는 줄로 셈한다(C-04, MODEL.md). `amr_distance_m`은 재배치, 주차, 옮겨 세움, 선적에서 로봇이 움직인 거리를 `base_s`부터 마지막 대상 차가 실릴 때까지 더한다(C-04, MODEL.md). 세 칸 모두 계산값이고 Unreal 측정과 아직 맞춰 보지 않았다
- 요청의 `yard.layout`(칸 수와 `yard_slots.csv`의 FNV-1a 64 hash)이 `data/yard_slots.csv`와 다르면 400 `LAYOUT_MISMATCH`로 거절한다(backend.md). 지금 값 `54e623adc5deb644`
- `yard.closed_slots`는 `{zone, columns: [처음, 끝], until_s}` 모양을 받는다(api.md 확정). 예전 칸 이름 글자도 받는다
- 추천은 기준이 정해지기 전까지 도현의 가짜 계산 서버와 같은 차례로 고른다: 배가 모두 정시인 단계 가운데 `moved`가 가장 적은 것, 없으면 늦는 배가 가장 적은 것, 같으면 못 싣는 차(`not_loaded`)가 적은 것, 그다음 선적이 빨리 끝나는 것
- 칸 목록에 없는 칸이 오면 빼고 계산한다

### `POST /plan` 바뀐 생산계획 (C-10)

명세 밖의 주소다. 결과를 어디로 낼지는 2026-12-21 그룹 DM 에서 "계산 서버에 따로 주소"(2번)로 먼저 하기로 했다(재원 확인). 대시보드에 보여 줄지는 나중에 정한다. 서버와 Unreal 은 바뀌지 않는다.

- 받는 것: `{plan_ref, next_seq, events}`. M1·M3 본문을 그대로 보내도 된다(`yard.plan_ref`, `yard.next_seq`에서 찾는다)
- 내는 것: 출고 시각이 바뀐 차만 `{plan_ref, changed, changes: [{seq, vin, factory, ship, plan_off_s, new_plan_off_s, delay_s}]}`. `?format=csv`면 같은 칸의 CSV 를 내려받는다
- 규칙은 `/evaluate`와 같은 `simple_model.planned_off()`다: `DELIVERY_DELAY`의 공장에서 `start_s` 이후에 나올 앞 `count`대가 `delay_s`만큼 늦고, 뒤따르는 차는 밀리지 않는다(2026-12-18 재원). `next_seq` 앞의 차는 이미 나왔으므로 뺀다
- 구역 폐쇄와 AMR 고장은 생산계획을 바꾸지 않아 빈 목록이다. 품질 보류는 이벤트 종류에 없어 다루지 않는다
- 운항계획은 바꾸지 않는다. 늦어진 차가 배에 못 타는지는 `/evaluate`의 `ships`, `not_loaded`로 본다

```
curl -X POST "localhost:8000/plan?format=csv" -H "Content-Type: application/json" ^
  -d "{\"plan_ref\": \"production_plan.csv\", \"events\": [{\"type\": \"DELIVERY_DELAY\", \"target\": \"F2\", \"count\": 38, \"delay_s\": 7200, \"start_s\": 36000}]}"
```

## 만드는 것

### `data/demo/production_plan.csv` 생산계획서

`docs/simulation.md`의 양식(`seq, factory, vin, model, color, region, ship`)에 **`plan_off_s` 열을 더했다**(2026-12-18 재원과 정함). 공장을 나오기로 한 시각(초)이고 t=0 부터 센다. Unreal 은 열을 이름으로 찾기 때문에 더한 열은 무시한다(`check_plan.bat`으로 확인함). 닫힌 PR #3 과 같은 방식이다.

- t=0 뒤 16시간 동안 나올 차만 넣는다(2026-12-18 재원과 정함). 기본값으로 2,667대 (EV 960, F1 384, F2 339, F3 304, F4 360, F5 320)
- `seq`는 `plan_off_s` 순서이고, 시작 상태의 차 뒤에 이어진다(기본 2001 부터)
- `vin`은 Unreal 의 `MakeVin`과 같은 규칙(검증 숫자 포함). 일련번호는 공장마다 1000 부터, 시작 상태의 차부터 센다

### `data/demo/initial_yard.json` 시작할 때의 야적장 상태

`docs/dashboard/api.md` M1 의 `yard` 모양이다(`plan_ref, next_seq, slots, vehicles, robots`, 제안 칸인 `closed_slots, ships` 포함). `base_s`는 0 이다. 기본값으로 2,000대가 서 있다.

지금 Unreal 시뮬레이션 모드는 켤 때 야적장을 비운다. 이 파일을 그대로 읽어 2,000대가 선 채로 시작하는 기능은 재원이 넣기로 했다(2026-12-18). 계산 서버를 시험할 때도 입력으로 쓴다.

### `data/demo/events.json` 이벤트 본보기

`ZONE_CLOSED`, `AMR_FAULT`, `DELIVERY_DELAY` 하나씩. 값은 `docs/dashboard/backend.md`의 입력 범위 안이고 api.md 의 예를 따랐다. 최종 시연 이벤트(2026-12-21)다: B1 전체 사용 불가 16:00부터 끝까지, AMR B05·B17·C03 6시간, F2 38대 2시간. 접수 시각은 36000(첫날 10:00)이라 `initial_yard.json`(0초)이 아니라 아래 `yard_1000.json`과 함께 써야 한다. 0초 상태와 섞으면 이벤트가 없어도 S1 이 13시간쯤 늦게 나온다(#19 리뷰).

### `data/demo/yard_1000.json` 첫날 10:00 의 야적장 상태

Unreal 이 시연 데이터로 10:00 까지 돌린 뒤 서버에 보낸 요청(M1)의 `yard`를 그대로 옮겼다(측정, 2026-12-21 로컬 통합 시험). `base_s`는 Unreal 이 실제로 보낸 36002 다. 차 2,848대, S1 에 820대 실림, 로봇 B 40조·C 16조. 단계 비교와 시연 숫자는 이 상태로 낸다. 칸 구조(`layout.json`)가 바뀌면 hash 가 달라져 `LAYOUT_MISMATCH`가 나니 Unreal 에서 다시 받아야 한다.

출고 지연 "F2 38대"는 이벤트가 51,170초(첫날 14:13) 전이어야 한다. 그 뒤로는 계획서에 F2 에서 나올 차가 38대보다 적다. `check_demo.py`가 이 조건을 본다.

## 값의 근거

| 값 | 근거 |
| --- | --- |
| 공장 여섯 곳의 차종, 간격, VIN 앞 여덟 자리 | `unreal/Tools/layout/yard.py`의 `FACTORIES`, `plant.py`의 `TAKT / RATE`(EV 60초). `check_demo.py`가 같은지 본다 |
| 칸 12,150개와 들어가는 쪽, 기본 채움 차례 | Unreal 계산 코어(`FYardFlow::AccessCsv`)로 뽑음 |
| 로봇 B 28조, C 16조, AMR 이름 `AMR-B01`~ | `docs/simulation.md`, `FYardFlow::PairName` |
| 배 두 척, 선적·출항 시각, 한 척 1,452대 | `unreal/Content/Data/sim/sailing_plan.csv` |
| 시작 상태 2,000대 | 5차 회의(2026-12-17) "야드에 하루치 차량이 쌓여 있음 (2,000대)" |
| 지역 비중 미국 0.5, 유럽 0.3, 중동 0.2, 같은 지역이 2~9대씩 이어 나옴, 미국은 `S1` 나머지는 `S2` | **가정.** `unreal/Tools/sim/make_plan.py`와 같은 값 |
| `plan_off_s`가 공장마다 정확히 간격대로 | **가정.** 실제로는 택트를 바꾸거나 출구에서 기다리면 달라진다 |
| 시작 상태의 차를 기본 채움 차례대로 세움 | **가정.** 가까운 열부터, 한 열은 안쪽부터. Unreal 의 기본 규칙은 인계 구역과 로봇이 먼저 비는 쪽을 고르므로 실제로 돌린 배치와는 다르다 |

## 2026-12-18 재원과 정한 것

- 생산계획서에 `plan_off_s` 열을 넣는다. api.md 의 차량 정보에도 재원이 넣는다
- 계획서는 16시간 분량. 시연 이벤트 시각은 첫날 안으로 당긴다
- 시작할 때의 야적장 상태(`initial_yard.json`)를 Unreal 이 읽는다
- AMR 고장 기간 예시는 3시간

## 정해지지 않은 것

- 배 용량. 시작 상태 2,000대와 계획서 2,667대를 합치면 `S1`로 잡힌 차가 2,289대, `S2`가 2,378대로 한 척(1,452대)의 1.6배다. 시작 상태 대수를 줄일지, 넘치는 차는 다음 항차로 보고 "선적 대상"을 배마다 용량까지로 정할지(PR #4 6.4 검토에 제안함) 재원과 정한다
- 시연 이벤트 시각 (재원)
- Unreal 이 읽는 생산계획서(`unreal/Content/Data/sim/production_plan.csv`)를 이 계획서로 바꿀지. 요청의 `yard.plan_ref`가 파일 이름으로 계획서를 가리키므로 Unreal 과 계산 서버가 같은 파일을 가져야 한다 (재원)
- "생산계획서 6장"(5차, 6차 회의)을 공장 여섯 곳으로 읽었다. Unreal 은 여섯 곳을 한 파일로 읽는다
