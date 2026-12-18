# 백엔드 전달 사항

대시보드(Unreal 화면)가 서버에 바라는 것을 서버 담당이 바로 작업할 수 있게 모은 문서다. 요청과 응답의 필드 정의는 [api.md](api.md)가 기준이고, 여기에는 만드는 순서, 값의 범위와 대응표, Unreal 쪽 제약, 확인 방법을 적는다. 예시 JSON 은 [`examples/`](examples/)에 있다.

## 만들 것

| 순서 | API | 할 일 | 응답 |
| --- | --- | --- | --- |
| 1 | `POST /api/comparisons` | 요청을 저장하고 번호를 준다. 계산은 뒤에서 돌린다 | `202` `{"comparison_id", "status": "QUEUED"}` |
| 2 | `GET /api/comparisons/{id}` | 상태와, 끝났으면 미대응·대응안 1~3단계·추천 | `200` |
| 3 | `POST /api/comparisons/{id}/selection` | 고른 단계 기록 | `204` |
| 4 | `POST /api/comparisons/{id}/actuals` | Unreal 이 잰 실제값 기록 | `204` |
| 5 | `GET /api/scenarios/{id}` | 선택. 생산계획서와 운항 계획을 서버에서 줄 때만 | `200` |

1, 2 만 있으면 화면의 대응안 비교가 돈다. 계산이 아직 없으면 2 의 `options` 를 고정 값으로 돌려줘도 Unreal 은 그대로 그린다. 3, 4 는 저장만 하면 된다.

- 주소: Unreal 은 `unreal/Config/DefaultGame.ini` 의 `[/Script/Titanic.TwinDashboardSettings] ServerUrl` 로 부른다. 기본 `http://localhost:8080` (infra 의 서버 포트와 같다).
- 본문: `Content-Type: application/json; charset=utf-8`. 요청 본문이 1~2 MB 이므로 Spring 의 요청 크기 제한을 4 MB 이상으로 둔다.
- 조회: Unreal 은 1초마다 `GET` 하고 30초가 지나면 실패로 표시한다.
- 오류: 4xx/5xx 에 `{"code", "message", "field"}`. `message` 는 화면에 그대로 나오므로 한국어 한 문장으로 쓴다.
- 서버가 꺼져 있거나 응답이 오지 않으면 Unreal 은 스스로 만든 가짜 응답을 쓰고 화면 구석에 `가짜 응답` 이라고 표시한다(규칙은 아래).

## 값과 대응표

### 식별자

| 항목 | 형식 | 값 |
| --- | --- | --- |
| 시각 | 시뮬레이션 시작부터 흐른 초, 정수 | `138730` = D+1 14:32:10 (일 = 초 ÷ 86400, 나머지가 하루 안 시각) |
| 주차장 | 한 글자 | `A`(2,156면), `B`(8,226면), `C`(1,768면). 합계 12,150면 |
| 구역 | 주차장 + 번호 | `A1`~`A6`, `B1`~`B6`, `C1`~`C6` |
| 주차면 | `구역-열-면` | `B3-117-5`. 열은 세 자리, 면은 1~8 (열마다 면 수가 다르다) |
| VIN | 17자리 | `KMTGV9EA7TU004821`. 9번째 자리는 검증 숫자 |
| 공장 | | `EV`(GV90), `F1`(아이오닉 5), `F2`(GV80), `F3`(투싼), `F4`(팰리세이드), `F5`(G80) |
| AMR | `AMR-` + 인계 구역 + 두 자리 | `AMR-B01`~`AMR-B28` (B 입구, A·B 주차장 담당), `AMR-C01`~`AMR-C16` (C 주차장 담당) |
| 선박 | | `S1`, `S2` |
| 수출 지역 | | `US`, `EU`, `ME`. Unreal 안에서는 미국·유럽·중동으로 적고 보낼 때 바꾼다 |

구역별 면 수: A1 363, A2 359, A3 356, A4 363, A5 359, A6 356, B1 1,144, B2 1,153, B3 1,113, B4 1,618, B5 1,596, B6 1,602, C1 300, C2 296, C3 288, C4 296, C5 296, C6 292.

### 상태 값

| 필드 | 값 | 뜻 |
| --- | --- | --- |
| `slots[].state` | `occupied` | 차가 서 있다 |
| | `reserved` | 그 면에 설 차가 오는 중이다 |
| `vehicles[].state` | `ON_LINE` | 조립 라인 위 (EV 공장만) |
| | `FINISHED` | 라인을 나와 출구에서 기다린다 |
| | `IN_TRANSIT` | 구내 도로나 로봇 위에서 주차면으로 가는 중 |
| | `PARKED` | 주차면에 서 있다 |
| | `LOADING` | 로봇이 들고 배로 가는 중 |
| `amrs[].state` | `WORKING`, `IDLE`, `CHARGING`, `FAULT` | 작업 중, 대기, 충전 중, 이상 |
| `event.type` | `ZONE_CLOSED`, `AMR_FAULT`, `DELIVERY_DELAY` | 야적장 사용 불가, AMR 고장, 출고 지연 |

배에 이미 실린 차(Unreal 의 `LOADED`)는 `vehicles` 에 넣지 않는다.

### 이벤트 입력 범위 (Unreal 화면이 받는 값)

| 항목 | 범위 |
| --- | --- |
| `zones` | 한 번에 한 구역 |
| `ratio` | 0.25, 0.5, 0.75, 1.0. 구역의 열을 열 번호 순서로 그 비율만큼 막는다 |
| `amr_ids` | 1~3대 |
| `factory`, `count` | F1~F5 가운데 하나, 1~100대 |
| `delay_s` | 1, 2, 3, 6시간 |
| `duration_s` | 1, 3, 6, 12시간 또는 `null`(끝까지) |

## 재배치 목록의 조건

[api.md](api.md) 의 조건에 더해, Unreal 의 로봇 동선 때문에 아래를 지켜야 그대로 실행된다. 지키지 않은 항목은 Unreal 이 건너뛰고 실행 결과에 건너뛴 수를 남긴다.

- `to` 는 `from` 과 같은 주차장이어야 한다. 로봇이 주차장 사이(A↔B, B↔C)를 차를 들고 옮기는 길은 아직 없다. 다른 주차장으로 보내야 하면 `from: null` 인 배정 변경(아직 입고되지 않은 차)으로 준다.
- `from` 의 차는 그 순간 주차면에 서 있어야 한다. 오는 중(`reserved`)인 차는 `from: null` 로 준다.
- 한 열은 통로에서 먼 안쪽부터 채운다. 안쪽이 빈 열의 통로 쪽 면을 `to` 로 주면 그 뒤로 안쪽 면을 쓸 수 없다.
- 앞이 막힌 차는 꺼낼 수 없다. 앞 차를 먼저 옮기는 항목이 `order` 상 앞에 있어야 한다.
- 사용 불가 구역의 면, 이미 차가 있거나 배정된 면은 `to` 가 될 수 없다.
- `FAULT` 인 AMR 은 새 작업을 받지 않는다. 그 수만큼 그 인계 구역의 처리 속도가 준다.

주차면마다 들어가는 통로와 앞에 지나야 하는 면 수, 기본 채움 순서는 Unreal 이 내보내는 `yard_access.csv` 에 있다.

```
slot,aisle_side,aisle_y_m,rows_to_pass,default_order
B1-037-5,N,-132.00,3,0
B1-073-4,S,-132.00,3,1
```

`aisle_side` 는 들어가는 통로(N 북쪽, S 남쪽), `rows_to_pass` 는 통로에서 그 면까지 지나는 면 수, `default_order` 는 Unreal 의 기본 규칙이 채우는 순서다. 같은 폴더의 `yard_slots.csv`(면마다 주차장, 구역, 열, 면, 좌표)와 함께 Unreal 을 한 번 실행하면 `unreal/Saved/VehicleLog/` 에 생긴다.

## 지표 계산 기준 (Unreal 이 실제값을 재는 방법)

예측값과 실제값을 같은 기준으로 비교하려면 서버도 이 정의로 계산한다.

| 필드 | Unreal 의 측정 |
| --- | --- |
| `load_complete_s` | 선적 대상 차가 모두 배 갑판에 내려진 시각 |
| `ships[].expected_s` | 그 배에 실을 차가 모두 실린 시각과 계획 출항 시각 가운데 늦은 쪽 |
| `ships[].on_time` | 실을 차가 계획 출항 시각까지 모두 실렸는가 |
| `moved_count` | 재배치 목록에서 실제로 옮긴 차의 수 |
| `amr_work_s` | 재배치 작업에 AMR 이 쓴 시간의 합 (출발부터 대기 자리로 돌아오기까지) |
| `rehandle_count` | 선적 중 앞을 막은 차를 다른 면으로 옮긴 횟수. 재배치 목록의 이동은 넣지 않는다 |
| `amr_distance_m` | 모든 AMR 이 비교 요청 시각부터 움직인 거리의 합 |
| `saved_s` | 미대응의 `load_complete_s` 에서 그 대응안의 `load_complete_s` 를 뺀 값 |

## 서버가 없을 때 Unreal 의 가짜 응답

서버 응답을 기다리지 않고 화면을 확인할 수 있게 Unreal 이 만든다. 서버가 같은 입력에 대해 이보다 나은 답을 주면 된다.

| 단계 | 이름 | 옮기는 차 |
| --- | --- | --- |
| 1 | 최소 이동 | 사용 불가 구역의 차 가운데 가장 먼저 출항하는 선박에 실을 차 |
| 2 | 부분 재배치 | 그 구역의 모든 차와 그 구역에 배정된 입고 예정 차 |
| 3 | 전면 재배치 | 2 에 더해 같은 주차장 다른 구역의 차를 선적 순서대로 |

옮겨 갈 면은 같은 주차장에서 Unreal 의 기본 채움 순서로 고른다. 지표는 대수에 평균 작업 시간을 곱한 어림값이다. AMR 고장과 출고 지연에는 옮기는 차가 없고, 미대응과 같은 지표의 카드 세 장을 준다.

## 확인 방법

- 실제 요청 본문: Unreal 에서 `Titanic.Dashboard dump` 를 실행하면 그 순간의 `POST /api/comparisons` 본문이 `unreal/Saved/Dashboard/comparison_request.json` 에 저장된다. 이 파일을 서버 테스트 입력으로 쓴다.
- 서버만 띄워 볼 때:

```
curl -s -X POST http://localhost:8080/api/comparisons -H "Content-Type: application/json" --data-binary @docs/dashboard/examples/comparison_request.json
curl -s http://localhost:8080/api/comparisons/R-0147
curl -s -X POST http://localhost:8080/api/comparisons/R-0147/selection -H "Content-Type: application/json" -d "{\"level\": 2, \"selected_at_s\": 138790}"
```

## 정해야 할 것

[api.md](api.md) 의 "팀에서 정할 것" 표에 더해:

| 항목 | Unreal 쪽 임시 값 |
| --- | --- |
| 다른 주차장으로 옮기는 재배치를 허용할지 | 허용하지 않음 (위 조건) |
| 요청 번호 형식 | `R-` + 네 자리, 서버가 정함 |
| 같은 요청을 다시 보낼 때 | 새 번호로 새로 계산 |
| `actuals` 를 두 번 받으면 | 나중 것으로 덮어씀 |
