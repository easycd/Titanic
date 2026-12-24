# Unreal ↔ 서버 API

주고받는 형식은 팀 명세 `docs/specs/02-interface.md`(브랜치 `docs/specs`)가 기준이다. 이 문서는 대시보드가 그 가운데 무엇을 어떻게 쓰는지와, 명세에 없어 Unreal 쪽이 덧붙이자고 제안하는 것(**제안** 표시)을 적는다. 둘이 다르면 명세가 맞다. 이벤트 종류만은 대시보드의 시뮬레이션 주제에 맞춰 이 문서의 세 가지를 쓰고, 명세에 반영해 달라고 제안한다. 서버 담당에게 전할 값의 범위와 확인 방법은 [backend.md](backend.md), 예시 JSON 은 [examples/](examples/)에 있다.

## 호출 흐름

| 순서 | 화면에서 일어나는 일 | 호출 | 명세의 메시지 |
| --- | --- | --- | --- |
| 1 | 재생을 멈추고 이벤트를 입력한 뒤 계산을 요청한다 | `POST /api/orders` | M1 → 202, M2 |
| 2 | 네 단계의 계산이 끝날 때까지 조회한다 | `GET /api/orders/{order_id}` | M5 |
| 3 | 실패한 단계 카드의 `다시 계산` | `POST /api/orders/{order_id}/jobs/{job_id}/attempts` | 202 |
| 4 | 단계 하나를 골라 이어서 재생하고, 끝나면 실제값을 보낸다 | `POST /api/orders/{order_id}/actual` | M6 → 200 |
| 5 | 계산 중 `취소` | `POST /api/orders/{order_id}/cancel`, 본문 없음 | 200 `{"order_id", "status"}`. 남은 단계만 `CANCELLED`. 이미 끝난 요청은 `DONE` |

AMR 상태(위치, 작업, 배터리)와 야적장 점유 현황은 Unreal 시뮬레이션이 직접 계산하므로 서버 API 가 필요 없다. 고른 단계는 따로 보내지 않고 M6 의 `level` 로 남는다.

## 공통 규칙

명세 2장 그대로다. 대시보드가 쓰는 것만 다시 적는다.

| 항목 | 내용 |
| --- | --- |
| 형식 | JSON, UTF-8. 칸 이름은 소문자와 밑줄 |
| 주소 | Unreal 설정 `unreal/Config/DefaultGame.ini` 의 `ServerUrl`. 기본값 `http://localhost:8080` |
| 시각 | 시뮬레이션 시각, 초. 이름 끝에 `_s`. 예: 첫날 10:00 = `36000` |
| 차 | `vin` 17자리, 계획서 순번은 `seq` |
| 칸 | `구역-열-칸`. 예: `B3-117-5`. 구역은 `A1`~`A6`, `B1`~`B6`, `C1`~`C6` |
| 배 | `S1`, `S2` |
| 지역 | `미국`, `유럽`, `중동` |
| 단계 | `NONE` 무대응, `SMALL` 덜 바꿈, `MEDIUM` 중간, `LARGE` 많이 바꿈 |
| 번호 | `order_id`, `job_id` 는 UUID |
| 같은 요청 | `POST /api/orders` 에 머리말 `Idempotency-Key` 를 붙인다. 이벤트 입력 창을 열 때 한 번 만든다 |
| 오류 | 명세의 `{"code", "message", "field"}`. `field` 가 이벤트 칸을 가리키면 입력 창의 그 칸 옆에 `message` 를 보인다 |

## M1 비교 요청 `POST /api/orders`

[예시](examples/order_request.json). 명세의 `base_s`, `yard`, `events` 를 그대로 쓴다.

| 칸 | Unreal 이 넣는 값 |
| --- | --- |
| `base_s` | 이벤트 입력 창을 연 순간의 시뮬레이션 시각. 이때 재생이 멈춘다 |
| `yard.plan_ref` | 읽은 생산계획서 파일 이름 (`production_plan.csv`). 계산 서버는 저장소 `backend/scorer/data/demo/production_plan.csv` 를 쓴다(Unreal 의 `unreal/Content/Data/sim/production_plan.csv` 와 같은 파일, [backend.md](backend.md)) |
| `yard.layout` | 칸 구조 판 `{"slots": 12150, "hash": "54e623adc5deb644"}`. 칸 구조 파일은 요청에 싣지 않고 계산 서버가 저장소의 `yard_slots.csv`, `yard_access.csv` 를 쓴다. `hash` 가 다르면 계산 서버는 400 으로 거절한다. 셈하는 법은 [backend.md](backend.md) |
| `yard.next_seq` | 아직 공장을 나오지 않은 첫 차의 `seq`. 앞서 적용한 출고 지연으로 늦은 차는 이보다 앞 번호여도 아직 공장에 있을 수 있다(`yard.delayed`) |
| `yard.delayed[]` **(제안)** | 앞서 적용한 출고 지연으로 늦춰졌고 `base_s` 에 아직 공장을 나오지 않은 차. `{"seq": 3701, "off_s": 50400}`. `off_s` 는 늦춰진 출고 시각. `next_seq` 앞뒤의 차가 모두 들어가며, 여기 있는 차는 생산계획서의 `plan_off_s` 대신 `off_s` 에 나온다(두 번 세지 않는다). 없으면 빈 목록. 이번 요청의 `events` 로 늦어질 차는 넣지 않는다 |
| `yard.slots[]` | 빈칸이 아닌 칸만. `slot`, `state`(`occupied`, `reserved`), `vin` |
| `yard.vehicles[]` | 공장을 나왔고 아직 실리지 않은 차. `vin`, `seq`, `region`, `ship`, `plan_off_s`(생산계획서의 공장 출고 계획 시각, 없으면 실제로 나온 시각), `state` |
| `yard.robots` | 인계 구역별 조 수 `{"B": 40, "C": 16}`. 고장 난 조는 뺀 수 |
| `yard.closed_slots` | `base_s` 에 이미 사용 불가인 칸. 열 단위로 막으므로 `{"zone": "B5", "columns": [1, 56], "until_s": 43200}` 처럼 구역과 이어진 열 범위(양 끝 포함), 풀리는 시각으로 묶는다. 끝까지 막혀 있으면 `until_s` 가 `null`. 칸 하나하나를 적으면 구역 전체를 막을 때 2,000칸이 넘어서 묶었다 |
| `yard.ships[]` | 운항 계획. `ship`, `load_start_s`(선적을 시작하는 시각), `departure_s`(출항 시각. 이때까지 실리지 않은 그 배의 차가 있으면 지연), `capacity`(실을 수 있는 대수, 10,800), `loaded`(이미 실린 대수). 시연 데이터의 운항 계획은 S1 0~133200(D+1 13:00 출항), S2 133200~280800(D+3 06:00 출항). S2 는 S1 이 떠난 때부터 싣는다 |
| `events[]` | 아래 이벤트. 입력 창에서 한 종류를 만든다. 대상이 여러 개면 `events` 에 하나씩 넣는다 |

전체 12,150칸 가운데 70% 가 차 있으면 `slots` 가 8,500건쯤이고 본문은 1~2 MB 다. AMR 별 배터리는 계산 서버가 쓰지 않으므로 싣지 않는다.

### 이벤트 `events[]`

명세의 공통 칸 `type`, `start_s`, `duration_s` 를 쓰고, 종류마다 대상 칸이 다르다.

| `type` | 대상 칸 | 세기 칸 | 예 |
| --- | --- | --- | --- |
| `ZONE_CLOSED` 야적장 사용 불가 | `target`: 구역 (`B1`) | `amount`: 막는 열의 비율 0.25, 0.5, 0.75, 1 | B1 구역 50%, 12시간 |
| `AMR_FAULT` AMR 고장 | `targets`: AMR 목록 (`AMR-B17`) | 없음 | AMR-B17 외 2대, 3시간 |
| `DELIVERY_DELAY` 출고 지연 | `target`: 공장 (`F2`), `count`: 대수 | `delay_s`: 늦어지는 초 | F2 38대, 2시간 지연 |
| `SHIP_DELAY` 배 지연 **(제안)** | `target`: 배 (`S1`, `yard.ships` 의 `ship`) | `delay_s`: 늦어지는 초 | S1 6시간 지연 |

`duration_s` 는 끝까지 이어지면 비운다(`null`). 출고 지연과 배 지연은 한 번에 끝나는 종류라 `duration_s` 를 쓰지 않는다.

- 대상이 여러 개면 `events` 에 하나씩 넣는다. 구역 B1, B2 를 막으면 `target` 만 다른 `ZONE_CLOSED` 가 둘이고, `amount`, `start_s`, `duration_s` 는 같다. 출고 지연도 공장마다 하나씩이고 `count` 는 공장마다의 대수다(F1, F2 에 38이면 모두 76대). AMR 고장은 지금처럼 하나의 `targets` 에 모두 넣는다.
- `start_s` 는 입력 창의 `시작` 으로 고른다: 지금(`base_s`) 또는 1, 2, 3, 6, 12시간 뒤. `duration_s` 는 `start_s` 부터 잰다.
- 야적장 사용 불가: 막힌 칸에는 새로 세울 수 없고, 서 있던 차도 꺼내 싣지 못한다. 풀리는 시각 뒤에 다시 쓴다. 그래서 막힌 칸의 차를 미리 옮기는 재배치는 `start_s` 전에 끝나야 뜻이 있다.
- 출고 지연: `start_s` 뒤 그 공장에서 나오는 첫 `count` 대만 `delay_s` 만큼 늦게 나오고, 그 뒤 차는 계획대로 나온다. 시연 값은 첫날 10:00(`36000`), F2 38대, 2시간이다. F2 는 첫날 14:13(`51170`) 뒤로는 남은 차가 38대가 안 된다.
- 배 지연 **(제안)**: 그 배의 출항(`departure_s`)이 `delay_s` 만큼 늦어진다. 선적 시작(`load_start_s`)은 `start_s` 에 아직 시작 전이면 같이 늦어지고, 이미 싣고 있으면 그대로 두고 계속 싣는다. `yard.ships` 에 없는 배면 아무것도 바꾸지 않고 계산 서버 `detail.unknown_ships` 에 적는다. 결과의 `ships[]` 에서 `expected_s` 는 늦춰진 출항부터 보고, `planned_s` 와 `on_time` 은 늦춰진 출항을 기준으로 한다(Unreal 도 운항 계획의 출항으로 정시를 판정, 2026-12-22 재원). 이번 시연에는 넣지 않고 확장으로 둔다(Unreal 은 아직 이 이벤트를 받지 않음).

### 429 `QUEUE_FULL`

계산 서버의 대기 줄이 차면 `POST /api/orders` 가 429 와 [오류 본문](examples/error_queue_full.json) `{"code": "QUEUE_FULL", ...}` 을 준다. Unreal 은 입력 창에 `서버가 바쁩니다. 잠시 후 다시 보냅니다 (n/5)` 를 보이고, 5초 뒤(머리말 `Retry-After` 가 있으면 그 초, 1~30초) 같은 `Idempotency-Key` 로 다시 보낸다. 다섯 번 다시 보내도 429 면 그 `message` 를 보이고 그만둔다.

## M2 접수 응답

명세 그대로 `order_id`, `status`(`QUEUED`), `jobs[]`(`job_id`, `level`)다. [예시](examples/order_accepted.json)

## M5 결과 조회 `GET /api/orders/{order_id}`

[예시](examples/order_result.json). Unreal 은 1초마다 조회하고, 단계마다 카드를 따로 채운다. 끝나지 않은 단계는 카드에 진행 중으로, `FAILED` 인 단계는 그 카드만 실패와 `다시 계산` 버튼으로 그린다. 30초 안에 네 단계가 모두 끝나지 않으면 남은 카드를 실패로 보인다.

| 칸 | 화면 |
| --- | --- |
| `status` | `RUNNING` 이면 계산 중 표시, `DONE` 이면 비교 화면, `CANCELLED` 이면 취소된 요청(다시 계산할 수 없음) |
| `actual` | M6 으로 실제값을 받기 전에는 `null`, 받은 뒤에는 M6 본문 그대로 `{level, summary}` |
| `jobs[].level`, `status` | 카드 넷: 무대응, 덜 바꿈, 중간, 많이 바꿈. 취소된 단계는 `CANCELLED` |
| `jobs[].summary` | 카드의 숫자 (아래 요약 숫자) |
| `jobs[].moves` | 재배치 미리 보기의 실선(서 있는 차)과 재배치 차량 목록 |
| `jobs[].assignments` | 재배치 미리 보기의 점선(아직 주차하지 않은 차가 갈 칸) |
| `jobs[].robots` | **선택.** 카드의 `로봇 배분`. 그 단계에서 로봇 조를 주차, 재배치 전용, 선적으로 나누는 수 (아래 로봇 배분) |
| `jobs[].failure_reason` | 실패한 카드의 이유 (`TIMEOUT`, `SCORER_UNREACHABLE`, `SCORER_ERROR`, `INTERRUPTED`) |
| `recommendation.level`, `reason` | `추천` 표시와 이유 한 줄 |

### 재배치 `moves[]` 와 칸 배정 `assignments[]`

| 칸 | 뜻 |
| --- | --- |
| `moves[].order` | 몇 번째로 옮기나. Unreal 은 이 차례로 보되, 열이 바쁘거나 안쪽 칸 길을 막는 줄은 뒤로 미룰 수 있다 |
| `moves[].vin`, `from_slot`, `to_slot` | 서 있는 차와 지금 칸, 옮길 칸 |
| `assignments[].vin` 또는 `seq`, `slot` | 아직 주차하지 않은 차가 설 칸 |

어느 로봇 조가 어느 차를 옮길지, 어느 길로 갈지는 Unreal 이 정한다. 조를 일마다 몇 조씩 둘지는 아래 `robots` 로 정할 수 있다. 지켜야 할 조건은 아래에 있다.

### 로봇 배분 `jobs[].robots` (선택)

대응안이 그 단계에서 로봇 조를 어떻게 나눌지 정한다. 계산 서버 응답(M4)의 단계 결과에 `summary`, `moves`, `assignments` 와 나란히 넣으면 서버는 그대로 M5 의 `jobs[]` 에 넘긴다. 인계 구역마다 하나씩이고 구역 이름은 요청의 `yard.robots` 와 같다(`B`, `C`).

```json
"robots": {"B": {"park": 8, "relocate": 6}, "C": {"park": 8}}
```

| 칸 | 필수 | 뜻 |
| --- | --- | --- |
| `robots` | 선택 | 없거나 `null` 이면 모든 구역이 Unreal 기본 규칙이다. 구역 하나를 빼면 그 구역만 기본 규칙이다 |
| `robots.<구역>.park` | 선택 | 선적하는 동안 공장에서 온 차를 칸에 세우는 조 수. 없거나 `null` 이면 기본 규칙 |
| `robots.<구역>.relocate` | 선택 | 재배치 전용 조 수. 없으면 0 |

- 그 구역의 나머지 조(`yard.robots.<구역>` − `park` − `relocate`)가 선적과 옮겨 세움을 맡는다.
- 재배치 전용 조는 `moves` 만 옮기고 주차와 선적 일을 받지 않는다. 그 구역의 `moves` 가 다 끝나면(옮겼거나 건너뛰었으면) 선적 조로 돌아간다. `relocate` 가 0 이면 지금까지처럼 선적 조가 선적 사이에 `moves` 를 옮긴다(재배치가 선적 시간을 먹는다).
- A 주차장의 `moves` 는 B 구역의 조가 맡는다.
- 기본 규칙의 주차 조 수는 `max(min(8, 조 수 ÷ 2), 올림(주차 한 대 평균 시간 ÷ 차가 들어오는 간격 × 1.5))` 이다. 시연 데이터에서는 B 40조 가운데 15조, C 16조 가운데 8조다.
- 받는 범위: `park` 1 이상, `relocate` 0 이상, `park` + `relocate` 는 그 구역 조 수 − 1 이하(선적에 한 조는 남긴다). 넘으면 Unreal 이 `relocate` 를 조 수 − 2 까지, 이어서 `park` 를 줄여 받고 `blocked` 에는 더하지 않는다. 모르는 구역 이름은 건너뛰고 `blocked` 에 1 을 더한다.
- 주차 조는 그 구역의 앞 번호부터(`AMR-B01`~), 전용 조는 끝 번호부터(`relocate` 6 이면 `AMR-B35`~`AMR-B40`)다. 그 안에 고장 난 AMR 이 있으면 고장이 끝날 때까지 그만큼 적게 일한다.
- 적용한 때부터 잰 배(다음에 출항하는 배)의 측정이 끝날 때까지 쓴다. 그 뒤에는 기본 규칙으로 돌아간다.
- `park` 만 줄여도 효과가 있다. 선적은 로봇 조 수에 묶여 있어서(시연 데이터의 S1 은 출항 31분 전에 다 실린다) 주차 조를 한두 조 선적으로 돌리면 선적이 빨라진다. 너무 줄이면 공장에서 온 차가 인계 자리에서 기다린다(`exit_wait_avg_s`, `exit_wait_max_s`). 시연 데이터에서 B 15→10조, C 8→6조로 줄였을 때 평균 대기가 3초에서 229초로 늘었다.
- 무대응(`NONE`)은 `robots` 를 주지 않는다. 준다 해도 Unreal 은 받은 대로 적용하므로 무대응과 견줄 수 없게 된다.

### 요약 숫자 `summary`

명세 6.4 의 이름을 쓴다.

**구간.** `load_time_s`, `relocations`, `departures`, `amr_distance_m` 은 잰 배(`base_s` 뒤에 처음 떠나는 배, 시연 데이터의 S1)의 구간으로 센다. M6 실제값(Unreal, yardsim)과 같은 구간이다. 배마다의 숫자는 `ships[]` 에 모든 배를 준다. 두 배가 모두 끝나는 때는 `load_time_all_s` 로 따로 준다(2026-12-23 재원·연창 동의. 그 전에는 M4 가 모든 배를 셌다).

| 칸 | 뜻 | 화면 |
| --- | --- | --- |
| `relocations` | 잰 배의 차를 실을 때 앞을 막은 차를 옮겨 세운 횟수 | 옮겨 세움 |
| `out_of_order` | 차례를 어기고 실은 차 | 선적 순서 위반 |
| `blocked` | 배정한 칸에 세울 수 없어 기본 규칙으로 넘긴 차 | - |
| `load_time_s` | `base_s` 부터 잰 배의 마지막 대상 차가 배에 실린 시각까지 | 선적 소요 시간 |
| `load_time_all_s` | **제안, M4 와 M5 에만(M6 에는 없음).** `base_s` 부터 모든 배의 마지막 대상 차가 실린 시각까지. 추천이 본다 | - |
| `exit_wait_avg_s`, `exit_wait_max_s` | 공장 출구에서 기다린 시간 | - |
| `departures` | 잰 배가 대상 차를 모두 싣고 떠났으면 1, 아니면 0 | - |
| `moved` | 대응안이 재배치한 차 | 재배치 차량 |
| `ships[]` | **제안.** 배마다 `ship`, `planned_s`, `expected_s`, `on_time`. M4·M5 에는 `done_s`(그 배의 대상 차를 모두 실은 시각, 출항으로 자르지 않음. 미선적 차량이 남거나 실을 차가 없으면 `null`)와 `not_loaded`(그 배의 대상 차 가운데 끝까지 막힌 칸에 갇혀 못 싣는 차)도 준다 | 선박 출항, 정시·지연, 배별 선적 완료 |
| `amr_work_s` | **제안.** 재배치에 로봇이 쓴 시간의 합 | AMR 작업 시간 |
| `amr_distance_m` | **제안.** 모든 로봇이 `base_s` 부터 잰 배의 출항과 선적 완료 가운데 늦은 때까지 움직인 거리의 합 | AMR 이동 거리 |
| `not_loaded` | **제안, M4 와 M5 에만(M6 에는 없음).** 끝까지 막힌 칸에 갇혀 배에 싣지 못하는 대상 차 | 미선적 차량 |
| `late_moves` | **제안, M4 와 M5 에만(M6 에는 없음).** `blocked` 가운데 사용 불가가 시작되기 전에 시간이 모자라 못 옮길 재배치 줄(그 줄의 차가 남아 앞이 막힌 줄 포함). `blocked` 에 이미 들어 있다 | - |

계산 서버가 셈하지 못하면 `exit_wait_avg_s`, `exit_wait_max_s`, `amr_distance_m` 은 `null` 로 줘도 된다. Unreal 은 결과 요약 표와 CSV 에 `-` 로 적고, 그 값이 들어간 오차도 `-` 로 적는다. `not_loaded` 는 칸이 없어도 된다. 다른 칸은 숫자여야 한다. M6 실제값은 Unreal 이 재므로 늘 숫자다.

`not_loaded` 는 계산 서버의 예측에만 있다. 서버는 M4 의 `summary` 를 M5 의 `jobs[].summary` 로 그대로 넘긴다(`robots` 와 같다). `0` 은 미선적 차량이 없다는 뜻이고, 칸이 없거나 `null` 이면 계산하지 않은 것이다(가짜 계산 서버는 이 칸을 주지 않는다). 끝까지 막힌 칸의 차만 세므로 사용 불가가 끝나는 이벤트(`duration_s` 가 있음)에서는 0 이다. M6 실제값에는 넣지 않아도 되고 서버도 검사하지 않는다(Unreal 은 직접 세어 결과 요약과 CSV 에만 적고 보내지 않는다). 구역 폐쇄를 끝까지 두면 무대응은 갇힌 차를 못 싣고 일찍 끝나서 `load_time_s`, `load_time_all_s` 가 대응안보다 짧게 나온다. 그래서 카드에서 단축 시간만 보면 무대응이 나아 보일 수 있어 이 숫자를 같이 보인다(시연 이벤트 B1 끝까지, 계산: 무대응 924대, 중간 46대). 추천도 늦는 배 다음으로 이 숫자를 보고, 그다음 `load_time_all_s` 를 본다(없으면 `load_time_s`). 다만 이유 문장의 "선적이 ○ 일찍 끝납니다"는 카드의 단축 시간과 맞게 `load_time_s`(잰 배)로 쓴다(2026-12-24).

단축 시간은 `NONE` 의 `load_time_s` 에서 그 단계의 `load_time_s` 를 뺀 값으로 Unreal 이 계산한다(명세의 제안과 같다).

## M6 실제값 `POST /api/orders/{order_id}/actual`

고른 단계를 끝까지 돌린 뒤 `level` 과 `summary` 를 보낸다. [예시](examples/actual.json). 로봇 배분이 생겨도 M6 의 칸은 그대로다(`summary` 에 새 칸 없음, 필수 칸도 그대로). 전용 조가 옮긴 시간은 지금의 `amr_work_s`, 옮긴 대수는 `moved` 에 들어간다. 결과 요약 화면의 `실제값 CSV 내보내기` 는 표(`result_<order>.csv`)와 함께 적용한 단계의 재배치 목록을 `moves` 모양(`order, vin, from_slot, to_slot`)으로 `moves_<order>.csv` 에 남긴다. 200 이 오면 결과 요약에 `서버 저장 완료` 를 보인다. 409(이미 기록됨)도 저장된 것으로 본다.

## 화면 항목과 칸

| 화면 | 항목 | 쓰는 값 |
| --- | --- | --- |
| 대응안 비교 | 카드 제목 | `jobs[].level` (무대응, 덜 바꿈, 중간, 많이 바꿈) |
| 대응안 비교 | 단축 시간, 재배치 차량, AMR 작업 시간 | `summary` 의 `load_time_s`(차이), `moved`, `amr_work_s` |
| 대응안 비교 | 선박별 정시, 지연 | `summary.ships[]` |
| 대응안 비교 | 미선적 차량 | `summary.not_loaded` (`0` 은 없음, 칸이 없거나 `null` 이면 계산하지 않음) |
| 대응안 비교 | 로봇 배분 | `jobs[].robots` (`B 주차 8 전용 6`, 없으면 `기본`) |
| 대응안 비교 | 추천 표시와 이유 | `recommendation` |
| 재배치 미리 보기 | 3D 이동 경로, 차량 목록 | `moves`, `assignments` |
| 결과 요약 | 무대응 열 | `NONE` 의 `summary` |
| 결과 요약 | 예측값 열 | 고른 단계의 `summary` |
| 결과 요약 | 실제값 열 | Unreal 측정값 (M6 으로 보냄) |
| 결과 요약 | 서버 저장 완료 | M6 응답 |

## 재배치가 지켜야 할 조건

Unreal 시뮬레이션의 주차 규칙이다. 지키지 않은 항목은 Unreal 이 건너뛰고 건너뛴 수를 `blocked` 에 더한다.

- `to_slot` 은 `from_slot` 과 같은 주차장(A, B, C)이어야 한다. 주차장 사이를 차를 들고 옮기는 로봇 길이 없다. 다른 주차장으로 보낼 차는 주차하기 전에 `assignments` 로 칸만 바꾼다.
- 한 열은 통로에서 먼 안쪽부터 채운다. 안쪽이 비어 있는데 통로 쪽 칸을 지정하면 안쪽 칸은 그 뒤로 쓸 수 없다.
- 앞이 막힌 차는 꺼낼 수 없다. 앞 차를 먼저 옮기는 항목이 `order` 상 앞에 있어야 한다.
- 같은 열에 연속으로 배정하면 앞 로봇이 나올 때까지 다음 로봇이 기다린다. 연속된 차례는 다른 열로 나누는 편이 빠르다.
- 사용 불가인 칸, 이미 차가 있거나 배정된 칸은 `to_slot` 이나 `assignments[].slot` 이 될 수 없다.
- C 주차장은 로봇이 16조뿐이고, A 주차장은 B 쪽 로봇이 도로를 건너가므로 왕복 6~8분이 걸린다.
- 고장 난 AMR 은 새 일을 받지 않는다. `yard.robots` 가 그만큼 줄어든다.
- 사용 불가가 시작되기(`start_s`) 전에 막힐 칸의 차를 다 빼려면 `relocate` 조 수 × (`start_s` − `base_s`) ÷ 재배치 한 대 약 8분이 `moves` 대수보다 커야 한다(실측: 전용 10조가 6시간에 460대, 15조가 5시간 16분에 570대). 그때까지 옮기지 못한 줄은 `blocked` 가 된다(계산 서버는 이 수를 `summary.late_moves` 로도 따로 준다. 대응안 생성은 이 줄만 걸린 안을 버리지 않고, 남은 차가 갇히는 만큼 `not_loaded` 로 견준다). 앞이 막힌 차는 꺼낼 수 없으므로 앞을 막은 차도 `moves` 에 먼저 넣어야 한다. 시연 데이터의 B1 에서는 S1 차 329대를 빼려고 앞을 막은 차 255대를 함께 옮긴다.
- 야적장 사용 불가를 미리 알렸을 때(`start_s` > `base_s`) 무대응이 아닌 단계를 적용하면, Unreal 은 그때부터 막힐 칸에 새 차를 세우지 않는다. 무대응은 사용 불가가 시작될 때까지 그 칸에도 세운다(시연 데이터에서 6시간 동안 다음 배의 차 90여 대가 더 들어간다).

열의 진입 방향과 칸별 기본 채움 순서는 Unreal 이 내보내는 `yard_access.csv`(`slot, aisle_side, aisle_y_m, rows_to_pass, default_order`)에 있다. 저장소 `docs/simulation.md`, `docs/yard.md` 에 자세한 규칙이 있다.

## 명세와 다른 것

| 항목 | 명세 | 대시보드 | 처리 |
| --- | --- | --- | --- |
| 이벤트 종류 | `PRODUCTION_DELAY`, `QUALITY_HOLD`, `SHIP_DELAY`, `ROBOT_DOWN` | `ZONE_CLOSED`, `AMR_FAULT`, `DELIVERY_DELAY`, `SHIP_DELAY`(제안) | 명세에 넣자고 제안. `SHIP_DELAY` 는 명세의 이름 그대로 |
| 이벤트 대상 | `target` 글자 하나와 `amount` 수 하나 | AMR 고장은 `targets` 목록, 출고 지연은 `count` 와 `delay_s` 를 더 쓴다 | 명세에 제안 |
| 운항 계획, 사용 불가 칸, 칸 구조 판 | 없음 | `yard.ships`, `yard.closed_slots`, `yard.layout` | 명세에 넣을 것 (확정) |
| 요약 숫자 | 6.4 의 여덟 가지 | `ships`, `amr_work_s`, `amr_distance_m`, `not_loaded`(M4 와 M5 에만) 를 더 쓴다 | 명세에 제안 |
| 로봇 배분 | 없음 | 단계 결과의 `robots` (선택). M4 와 M5 의 `jobs[]` 에만 있고 M6 에는 없다 | 명세에 제안 |
