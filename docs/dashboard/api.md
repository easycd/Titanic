# Unreal ↔ 서버 API 요청 사항

Unreal 화면을 만드는 데 서버에서 받아야 하는 API는 필수 4개와 선택 1개다. 주소와 필드 이름은 Unreal 쪽 제안이며, 서버 담당과 맞춘 뒤 확정한다. 서버가 준비되기 전에는 Unreal이 스스로 만든 가짜 응답을 쓴다. 서버 담당에게 전할 대응표, 값의 범위, 확인 방법은 [backend.md](backend.md), 예시 JSON 파일은 [examples/](examples/)에 있다.

## 호출 흐름

| 순서 | 화면에서 일어나는 일 | 호출 | 명세 번호 |
| --- | --- | --- | --- |
| 1 | 재생 시작. 생산계획서와 운항 계획을 읽는다 | `GET /api/scenarios/{id}` (선택) | U-01 |
| 2 | 재생을 멈추고 이벤트를 입력한 뒤 계산을 요청한다 | `POST /api/comparisons` | U-03, U-05, S-01 |
| 3 | 계산이 끝날 때까지 결과를 조회한다 | `GET /api/comparisons/{id}` | U-05, U-06, S-05 |
| 4 | 대응안 하나를 골라 이어서 재생한다 | `POST /api/comparisons/{id}/selection` | U-08, S-06 |
| 5 | 재생이 끝나면 실제값을 보낸다 | `POST /api/comparisons/{id}/actuals` | U-09, S-06 |

AMR 상태(위치, 작업, 배터리)와 야적장 점유 현황은 Unreal 시뮬레이션이 직접 계산하므로 서버 API가 필요 없다.

## 공통 규칙

| 항목 | 내용 |
| --- | --- |
| 형식 | JSON, UTF-8. 필드 이름은 snake_case |
| 주소 | 서버 주소는 Unreal 설정 파일에서 바꿀 수 있게 둔다. 기본값 `http://localhost:8080` |
| 시각 | 시뮬레이션 시작부터 흐른 초(`_s`로 끝나는 정수). 예: 둘째 날 14:32:10 = `138730` |
| 차량 | VIN 17자리. 예: `KMTGV9EA7TU004821` |
| 주차면 | `구역-열-면`. 예: `B3-117-5`. 구역은 `A1`~~`A6`, `B1`~~`B6`, `C1`\~`C6` |
| AMR | `AMR-B01`~~`AMR-B28`, `AMR-C01`~~`AMR-C16` |
| 선박 | `S1`, `S2` |
| 수출 지역 | `US`, `EU`, `ME` |
| 오류 | HTTP 상태 코드와 `{"code": "INVALID_EVENT", "message": "...", "field": "event.duration_s"}`. `message`는 화면에 그대로 보여 준다 |
| 응답 시간 | 접수(POST)는 1초 안에 번호만 돌려준다. 계산 결과는 조회로 받는다 |

## API 목록

### 1. 비교 요청 `POST /api/comparisons`

야적장 상태와 이벤트를 보내고 요청 번호를 받는다.

```json
{
  "scenario_id": "SC-03",
  "base_time_s": 138730,
  "event": {
    "type": "ZONE_CLOSED",
    "zones": ["A4"],
    "ratio": 1.0,
    "start_s": 138730,
    "duration_s": 21600
  },
  "yard_state": {
    "slots": [
      {"slot": "A4-012-3", "state": "occupied", "vin": "KMTGV9EA7TU004821"},
      {"slot": "B3-120-7", "state": "reserved", "vin": "KMTGV9EA1TU005530"}
    ],
    "vehicles": [
      {"vin": "KMTGV9EA7TU004821", "factory": "EV", "model": "GV90", "region": "US",
       "ship": "S1", "state": "PARKED", "slot": "A4-012-3", "plan_off_s": 132060}
    ],
    "amrs": [
      {"id": "AMR-B17", "state": "FAULT", "battery": 12, "zone": "B3"}
    ],
    "ships": [
      {"ship": "S1", "capacity": 1452, "loaded": 812, "departure_s": 158400}
    ]
  }
}
```

응답 `202`

```json
{"comparison_id": "R-0147", "status": "QUEUED"}
```

### 2. 결과 조회 `GET /api/comparisons/{id}`

Unreal은 1초 간격으로 조회한다. `status`는 `QUEUED`, `RUNNING`, `DONE`, `FAILED` 중 하나다. `DONE`일 때만 `baseline`, `options`, `recommendation`이 들어 있다.

```json
{
  "comparison_id": "R-0147",
  "status": "DONE",
  "elapsed_ms": 3200,
  "baseline": {
    "metrics": {
      "load_complete_s": 186000, "moved_count": 0, "amr_work_s": 0,
      "rehandle_count": 285, "amr_distance_m": 412000,
      "ships": [
        {"ship": "S1", "planned_s": 158400, "expected_s": 166200, "on_time": false},
        {"ship": "S2", "planned_s": 194400, "expected_s": 194400, "on_time": true}
      ]
    }
  },
  "options": [
    {
      "level": 2,
      "name": "부분 재배치",
      "summary": "A4 차량과 입고 예정 차량을 A5·A6로 이동",
      "metrics": {
        "saved_s": 8640, "load_complete_s": 177360, "moved_count": 214, "amr_work_s": 11400,
        "rehandle_count": 44, "amr_distance_m": 325000,
        "ships": [
          {"ship": "S1", "planned_s": 158400, "expected_s": 157920, "on_time": true},
          {"ship": "S2", "planned_s": 194400, "expected_s": 194400, "on_time": true}
        ]
      },
      "moves": [
        {"order": 1, "vin": "KMTGV9EA7TU004821", "from": "A4-012-3", "to": "A5-031-1"},
        {"order": 2, "vin": "KMTGV9EA1TU005530", "from": null, "to": "B3-120-7"}
      ]
    }
  ],
  "recommendation": {
    "level": 2,
    "reason": "두 선박 모두 정시 출항이 가능한 대응안 중 재배치 차량이 가장 적습니다."
  }
}
```

`options`에는 1, 2, 3단계가 모두 들어간다(예시는 2단계만 표시). 실패하면 `{"status": "FAILED", "error": {"code": "TIMEOUT", "message": "..."}}`를 준다.

### 3. 선택 기록 `POST /api/comparisons/{id}/selection`

```json
{"level": 2, "selected_at_s": 138790}
```

미대응을 고르면 `level`은 `0`이다. 응답은 `204`.

### 4. 실제값 기록 `POST /api/comparisons/{id}/actuals`

재생이 끝났을 때 Unreal이 측정한 값을 보낸다. `metrics`의 필드는 결과 조회의 `metrics`와 같다(`saved_s` 제외).

```json
{
  "level": 2,
  "finished_at_s": 177520,
  "metrics": {
    "load_complete_s": 177480, "moved_count": 214, "amr_work_s": 12060,
    "rehandle_count": 41, "amr_distance_m": 318000,
    "ships": [
      {"ship": "S1", "planned_s": 158400, "expected_s": 158100, "on_time": true},
      {"ship": "S2", "planned_s": 194400, "expected_s": 194400, "on_time": true}
    ]
  }
}
```

응답은 `204`. 결과 요약 화면의 "서버 저장 완료" 표시는 이 응답을 받은 뒤에 뜬다.

### 5. 시나리오 조회 `GET /api/scenarios/{id}` (선택)

지금은 생산계획서를 `Content/Data/sim/production_plan.csv` 파일로 읽는다. 서버에서 내려 줄 계획이면 생산계획서 6장과 운항 계획(선박별 출항 시각, 적재 대수)을 이 주소로 받는다. 파일로 유지하면 이 API는 필요 없다.

## 데이터 항목

### 이벤트 `event`

화면에서 종류, 대상, 범위, 기간을 입력받는다. 종류마다 대상 필드가 다르다.

| `type` | 대상 필드 | 범위 필드 | 예 |
| --- | --- | --- | --- |
| `ZONE_CLOSED` 야적장 사용 불가 | `zones`: 구역 목록 | `ratio`: 0.25, 0.5, 0.75, 1.0 | A4 구역 전체, 6시간 |
| `AMR_FAULT` AMR 고장 | `amr_ids`: AMR 목록 | 없음 | AMR-B17 외 2대, 2시간 |
| `DELIVERY_DELAY` 출고 지연 | `factory`: 공장, `count`: 대수 (또는 `vins`) | `delay_s`: 지연 시간 | F2 38대, 2시간 지연 |

공통 필드는 `start_s`(시작 시각)와 `duration_s`(지속 시간)다. 끝까지 지속되면 `duration_s`는 `null`이다.

### 야적장 상태 `yard_state`

기준 시각의 상태다. Unreal이 지금 CSV로 내보내는 `yard_slots.csv`, `vehicles.csv`와 같은 내용이다.

| 필드 | 내용 |
| --- | --- |
| `slots[]` | 비어 있지 않은 주차면만 보낸다. `state`는 `occupied`(주차됨), `reserved`(배정된 차량이 오는 중) |
| `vehicles[]` | 아직 선적되지 않은 차량 전부. `state`는 `ON_LINE`, `FINISHED`, `IN_TRANSIT`, `PARKED`, `LOADING`. `plan_off_s`는 계획 출고 시각 |
| `amrs[]` | `state`는 `WORKING`, `IDLE`, `CHARGING`, `FAULT`. `battery`는 0\~100. `zone`은 현재 위치한 구역 |
| `ships[]` | 선박별 적재 가능 대수, 현재 적재 대수, 출항 예정 시각 |

전체 12,150면 중 70%가 차 있으면 `slots`가 약 8,500건, 요청 본문이 1\~2 MB다.

### 재배치 목록 `moves`

| 필드 | 내용 |
| --- | --- |
| `order` | 실행 순서. Unreal은 이 순서대로 AMR에 작업을 배정한다 |
| `vin` | 옮길 차량 |
| `from` | 현재 주차면. 아직 입고되지 않은 차량의 배정만 바꾸는 경우 `null` |
| `to` | 옮겨 갈 주차면 |

어느 AMR이 옮길지, 어느 경로로 갈지는 Unreal이 정한다.

### 지표 `metrics`

| 필드 | 내용 | 화면 표시 |
| --- | --- | --- |
| `saved_s` | 미대응 대비 단축 시간. 기준은 선적 완료 시각 | 단축 시간 |
| `load_complete_s` | 선적 완료 시각 | 선적 완료 시각 |
| `moved_count` | 재배치 차량 수 | 재배치 차량 |
| `amr_work_s` | 재배치에 드는 AMR 작업 시간 | AMR 작업 시간 |
| `rehandle_count` | 선적 중 앞 차량을 치우느라 다시 옮긴 횟수 | 재이동 횟수 |
| `amr_distance_m` | AMR 총 이동 거리 | AMR 이동 거리 |
| `ships[].expected_s` | 선박별 예상 출항 시각 | 출항 시각 |
| `ships[].on_time` | 계획 시각 안에 출항하는지 | 정시, 지연 |

## 화면 항목과 필드

| 화면 | 항목 | 쓰는 값 |
| --- | --- | --- |
| 대응안 비교 | 카드 제목과 설명 | `options[].level`, `name`, `summary` |
| 대응안 비교 | 단축 시간, 재배치 차량, AMR 작업 시간 | `options[].metrics` |
| 대응안 비교 | 선박별 정시, 지연 | `metrics.ships[]`의 `planned_s`, `expected_s`, `on_time` |
| 대응안 비교 | 미대응 카드 | `baseline.metrics` |
| 대응안 비교 | 추천 표시와 이유 | `recommendation.level`, `reason` |
| 재배치 미리 보기 | 3D 이동 경로, 차량 목록 | `options[].moves` |
| 입력 이벤트 | 요청 번호, 계산 시간 | `comparison_id`, `elapsed_ms` |
| 결과 요약 | 미대응 열 | `baseline.metrics` |
| 결과 요약 | 예측값 열 | 선택한 대응안의 `metrics` |
| 결과 요약 | 실제값 열 | Unreal 측정값 (서버로 전송) |
| 결과 요약 | 서버 저장 완료 | `actuals` 응답 |

## 재배치 목록이 지켜야 할 조건

Unreal 시뮬레이션의 주차 규칙이다. 지키지 않은 항목은 Unreal이 기본 규칙으로 다른 주차면에 세우므로 예측값과 실제값이 어긋난다.

- `to`는 `from`과 같은 주차장(A, B, C)이어야 한다. 주차장 사이를 차를 들고 옮기는 로봇 길이 없다. 다른 주차장으로 보낼 차는 입고 전에 `from: null`로 배정만 바꾼다.
- 한 열은 8면이고 통로에서 먼 안쪽부터 채운다. 안쪽이 비어 있는데 통로 쪽 면을 지정하면 안쪽 면은 그 뒤로 쓸 수 없다.
- 앞이 막힌 차량은 꺼낼 수 없다. 앞 차량을 먼저 옮기는 항목이 `order`상 앞에 있어야 한다.
- 같은 열에 연속으로 배정하면 앞 AMR이 나올 때까지 다음 AMR이 기다린다. 연속된 순서는 다른 열로 나누는 편이 빠르다.
- 사용 불가 구역의 주차면은 `to`로 지정할 수 없다. 이미 주차된 차량이나 배정된 주차면도 마찬가지다.
- C 주차장은 AMR이 16대뿐이고, A 주차장은 B 쪽 AMR이 도로를 건너가므로 왕복 6\~8분이 걸린다.
- 고장 난 AMR은 작업에서 빠진다. `amrs[].state`가 `FAULT`인 장비 수만큼 처리 속도가 줄어든다.

열의 진입 방향과 주차면별 기본 채움 순서는 Unreal이 내보내는 `yard_access.csv`(`slot, aisle_side, aisle_y_m, rows_to_pass, default_order`)에 있다. 저장소 `docs/simulation.md`, `docs/yard.md`에 자세한 규칙이 있다.

## 팀에서 정할 것

| 항목 | 누구와 | Unreal 쪽 임시 값 |
| --- | --- | --- |
| 주소와 필드 이름 | 지우 | 이 문서의 제안 |
| 결과를 조회(폴링)로 받을지, 서버가 알려 줄지 | 지우 | 1초 간격 조회 |
| 계산 제한 시간 | 지우, 연창 | 30초가 지나면 화면에 실패로 표시 |
| 야적장 상태를 요청마다 전부 보낼지 | 지우, 우린 | 전부 보냄 (1\~2 MB) |
| 대응안 3단계의 이름과 기준 | 연창 | 최소 이동, 부분 재배치, 전면 재배치 |
| 지표 정의, 특히 단축 시간의 기준 | 우린 | 선적 완료 시각의 차이 |
| 이벤트 값의 범위 (기간, 비율, 대수) | 우린, 지우 | 기간 1\~12시간, 비율 25% 단위 |
| 추천 이유 문장을 서버가 만들지 | 연창, 우린 | 서버가 한국어 문장으로 줌 |
| 운항 계획 형식 (선박별 출항 시각, 적재 대수) | 우린 | 선박 2척, 1,452대씩 |
| 생산계획서를 파일로 둘지 API로 받을지 | 우린, 지우 | CSV 파일 |
| 시뮬레이션 시각의 기준점 | 전원 | 시뮬레이션 시작 = 0초 |
