# 백엔드 전달 사항

대시보드(Unreal 화면)가 서버에 바라는 것을 서버 담당이 바로 작업할 수 있게 모은 문서다. 주소와 메시지는 팀 명세 `docs/specs/02-interface.md` 가 기준이고, 대시보드가 쓰는 방식은 [api.md](api.md)에 있다. 여기에는 만드는 순서, 값의 범위와 대응표, Unreal 쪽 제약, 확인 방법을 적는다. 예시 JSON 은 [`examples/`](examples/)에 있다.

## 만들 것

| 순서 | API | 할 일 | 응답 |
| --- | --- | --- | --- |
| 1 | `POST /api/orders` | 요청을 저장하고 네 단계(`NONE`, `SMALL`, `MEDIUM`, `LARGE`)의 작업을 만든다. 계산은 뒤에서 돌린다 | `202`, M2 |
| 2 | `GET /api/orders/{order_id}` | 단계마다 상태와, 끝났으면 요약 숫자·재배치·칸 배정, 추천 | `200`, M5 |
| 3 | `POST /api/orders/{order_id}/actual` | Unreal 이 잰 실제값 기록 | `200` |
| 4 | `POST /api/orders/{order_id}/jobs/{job_id}/attempts` | 실패한 단계를 다시 계산 | `202` |

1, 2 만 있으면 화면의 대응안 비교가 돈다. 계산 서버가 아직 없으면 2 의 `jobs` 를 고정 값으로 채워 줘도 Unreal 은 그대로 그린다. 3 은 저장만 하면 된다.

- 주소: Unreal 은 `unreal/Config/DefaultGame.ini` 의 `[/Script/Titanic.TwinDashboardSettings] ServerUrl` 로 부른다. 기본 `http://localhost:8080` (infra 의 서버 포트와 같다).
- 주소를 실행 인자로 바꾸기: `Titanic.exe -ServerUrl=http://<주소>:8080`. 있으면 설정값보다 먼저 쓴다. `-ini:` 인자를 받지 않는 Shipping 빌드에서도 쓰려고 둔 것이다.
- 본문: `Content-Type: application/json; charset=utf-8`. 요청 본문이 1~2 MB 이므로 Spring 의 요청 크기 제한을 4 MB 이상으로 둔다.
- 같은 요청: Unreal 은 이벤트 입력 창마다 `Idempotency-Key` 를 하나 만들어 붙인다. 다시 보내면 같은 키다.
- 조회: Unreal 은 1초마다 `GET` 하고 30초가 지나면 끝나지 않은 카드를 실패로 표시한다.
- 오류: 명세의 `{"code", "message", "field"}`. `message` 는 화면에 그대로 나오므로 한국어 한 문장으로 쓴다.
- 서버에 연결되지 않으면(꺼져 있거나 응답이 오지 않으면) 비교 화면에 `서버에 연결할 수 없습니다`, 카드마다 `계산 실패 · 서버 연결 안 됨` 과 `다시 계산` 을 보이고 숫자는 보이지 않는다. `다시 계산` 은 같은 본문과 `Idempotency-Key` 로 `POST /api/orders` 를 다시 보낸다. `bFakeWhenOffline` 을 켰을 때만 스스로 만든 가짜 응답을 쓰고 `서버 연결 안 됨 · 가짜 응답` 이라고 표시한다(켜는 법과 규칙은 [아래](#서버가-없을-때-unreal-의-가짜-응답)). 서버가 응답한 오류(400, 404, 409, 429 다섯 번, 500 이상)는 가짜 응답으로 바꾸지 않고 대응안 카드에 `요청 실패 · 계산하지 않음` 과 오류 내용(500 이상은 `서버 오류 (코드)`)으로 보인다. 상태를 묻다 500 이상을 받으면 `서버 오류 (코드). 다시 묻는 중` 을 보이고 계속 묻는다.

## 값과 대응표

### 식별자

| 항목 | 형식 | 값 |
| --- | --- | --- |
| 시각 | 시뮬레이션 시각, 초 | `36000` = D+0 10:00, `57600` = D+0 16:00 (일 = 초 ÷ 86400, 나머지가 하루 안 시각) |
| 주차장 | 한 글자 | `A`(2,156칸), `B`(8,226칸), `C`(1,768칸). 합계 12,150칸 |
| 구역 | 주차장 + 번호 | `A1`~`A6`, `B1`~`B6`, `C1`~`C6` |
| 칸 | `구역-열-칸` | `B3-117-5`. 열은 세 자리, 칸은 1~8 (열마다 칸 수가 다르다) |
| VIN | 17자리 | `KMTGV9EA7TU004821`. 9번째 자리는 검증 숫자 |
| 공장 | | `EV`(GV90), `F1`(아이오닉 5), `F2`(GV80), `F3`(투싼), `F4`(팰리세이드), `F5`(G80) |
| AMR | `AMR-` + 인계 구역 + 두 자리 | `AMR-B01`~`AMR-B40` (B 입구, A·B 주차장 담당), `AMR-C01`~`AMR-C16` (C 주차장 담당). AMR 번호 하나가 시뮬레이션의 로봇 한 조이고, 한 조는 로봇 2대(앞바퀴용·뒷바퀴용)다 |
| 배 | | `S1`, `S2` |
| 지역 | | `미국`, `유럽`, `중동` |
| 단계 | | `NONE` 무대응, `SMALL` 덜 바꿈, `MEDIUM` 중간, `LARGE` 많이 바꿈 |

구역별 칸 수: A1 363, A2 359, A3 356, A4 363, A5 359, A6 356, B1 1,144, B2 1,153, B3 1,113, B4 1,618, B5 1,596, B6 1,602, C1 300, C2 296, C3 288, C4 296, C5 296, C6 292.

### 상태 값

| 칸 | 값 | 뜻 |
| --- | --- | --- |
| `yard.slots[].state` | `occupied` | 차가 서 있다 |
| | `reserved` | 그 칸에 설 차가 오는 중이다 |
| `yard.vehicles[].state` | `ON_LINE` | 조립 라인 위 (EV 공장만) |
| | `FINISHED` | 라인을 나와 출구에서 기다린다 |
| | `IN_TRANSIT` | 구내 도로나 로봇 위에서 칸으로 가는 중 |
| | `PARKED` | 칸에 서 있다 |
| | `LOADING` | 로봇이 들고 배로 가는 중 |
| `events[].type` | `ZONE_CLOSED`, `AMR_FAULT`, `DELIVERY_DELAY` | 야적장 사용 불가, AMR 고장, 출고 지연 |

배에 이미 실린 차(`LOADED`)는 `vehicles` 에 넣지 않는다.

### 이벤트 입력 범위 (Unreal 화면이 받는 값)

| 종류 | 칸 | 범위 |
| --- | --- | --- |
| `ZONE_CLOSED` | `target` | 구역. 여러 개면 `events` 에 구역마다 하나씩 |
| | `amount` | 0.25, 0.5, 0.75, 1. 구역의 열을 열 번호 차례로 그 비율만큼 막는다 |
| `AMR_FAULT` | `targets` | 1~3대 |
| `DELIVERY_DELAY` | `target`, `count` | `F1`~`F5`. 여러 개면 `events` 에 공장마다 하나씩. 대수는 공장마다 1~100대 |
| | `delay_s` | 1, 2, 3, 6시간 |
| 공통 | `start_s` | `base_s` 그대로(지금) 또는 `base_s` 에 1, 2, 3, 6, 12시간을 더한 값. 입력 창의 `시작` |
| | `duration_s` | 1, 3, 6, 12시간 또는 `null`(끝까지). `start_s` 부터 잰다. 출고 지연은 쓰지 않는다 |

## 재배치의 조건

[api.md](api.md) 의 조건에 더해, Unreal 의 로봇 동선 때문에 아래를 지켜야 그대로 실행된다. 지키지 않은 항목은 Unreal 이 건너뛰고 `blocked` 에 더한다.

- `to_slot` 은 `from_slot` 과 같은 주차장이어야 한다. 로봇이 주차장 사이(A↔B, B↔C)를 차를 들고 옮기는 길은 아직 없다. 다른 주차장으로 보내야 하면 아직 주차하지 않은 차의 `assignments` 로 준다.
- `moves` 의 차는 그 순간 칸에 서 있어야 한다. 오는 중(`reserved`)인 차는 `assignments` 로 준다.
- 한 열은 통로에서 먼 안쪽부터 채운다. 안쪽이 빈 열의 통로 쪽 칸을 `to_slot` 으로 주면 그 뒤로 안쪽 칸을 쓸 수 없다.
- 앞이 막힌 차는 꺼낼 수 없다. 앞 차를 먼저 옮기는 항목이 `order` 상 앞에 있어야 한다.
- 사용 불가인 칸(`yard.closed_slots`), 이미 차가 있거나 배정된 칸은 `to_slot` 이 될 수 없다.
- 고장 난 AMR 은 새 일을 받지 않는다. `yard.robots` 가 그만큼 줄어든다.

칸마다 들어가는 통로와 앞에 지나야 하는 칸 수, 기본 채움 순서는 Unreal 이 내보내는 `yard_access.csv` 에 있다.

```
slot,aisle_side,aisle_y_m,rows_to_pass,default_order
B1-037-5,N,-132.00,3,0
B1-073-4,S,-132.00,3,1
```

`aisle_side` 는 들어가는 통로(N 북쪽, S 남쪽), `rows_to_pass` 는 통로에서 그 칸까지 지나는 칸 수, `default_order` 는 Unreal 의 기본 규칙이 채우는 순서다. 같은 폴더의 `yard_slots.csv`(칸마다 주차장, 구역, 열, 칸, 좌표)와 함께 Unreal 을 한 번 실행하면 `unreal/Saved/VehicleLog/` 에 생긴다.

## 요약 숫자를 재는 방법 (Unreal 의 실제값)

예상치와 실제값을 같은 기준으로 비교하려면 계산 서버도 이 정의로 계산한다.

| 칸 | Unreal 의 측정 |
| --- | --- |
| `relocations` | 선적 중 앞을 막은 차를 다른 칸으로 옮겨 세운 횟수. 재배치(`moves`)는 넣지 않는다 |
| `out_of_order` | 옮길 칸이 없어 지역 차례를 어기고 실은 차 |
| `blocked` | 배정한 칸이나 `to_slot` 에 세울 수 없어 기본 규칙으로 넘기거나 건너뛴 차. 사용 불가가 시작될 때까지 옮기지 못한 막힌 칸의 재배치 줄도 여기 넣고, 결과 요약에 그 수를 따로 적는다 |
| `load_time_s` | `base_s` 부터 마지막 대상 차(다음에 떠나는 배에 실을 차)가 배 갑판에 내려진 시각까지 |
| `exit_wait_avg_s`, `exit_wait_max_s` | 차가 공장 출구에 선 때부터 출발한 때까지 |
| `departures` | 잰 배(다음에 떠나는 배)에 실을 차를 모두 실었으면 1, 아니면 0 |
| `moved` | `moves` 에서 실제로 옮긴 차의 수 |
| `ships[].expected_s` (제안) | 그 배에 실을 차가 모두 실린 시각과 계획 출항 시각 가운데 늦은 쪽 |
| `ships[].on_time` (제안) | 실을 차가 계획 출항 시각까지 모두 실렸는가 |
| `amr_work_s` (제안) | 재배치에 로봇이 쓴 시간의 합 (출발부터 대기 자리로 돌아오기까지) |
| `amr_distance_m` (제안) | 모든 로봇이 `base_s` 부터 잰 배의 출항과 선적 완료 가운데 늦은 때까지 움직인 거리의 합 |

잴 때까지의 구간은 잰 배의 출항과 선적 완료 가운데 늦은 때까지다(늦어도 출항 6시간 뒤). `relocations` 의 실제값은 그 사이 다른 배의 차를 꺼내며 옮겨 세운 것도 센다.

단축 시간은 `NONE` 의 `load_time_all_s` 에서 그 단계의 `load_time_all_s` 를 뺀 값이다. 네 단계가 모두 같거나 그 칸이 없으면 `load_time_s` 의 차이다([README.md](README.md#선적-시간의-구간)).

## 서버가 없을 때 Unreal 의 가짜 응답

설정 `bFakeWhenOffline` 이 켜져 있고 서버에 연결되지 않을 때만 쓴다(서버가 보낸 오류 응답에는 쓰지 않는다). 기본값은 꺼짐이다. 켜는 방법:

- 실행 인자: `-ini:Game:[/Script/Titanic.TwinDashboardSettings]:bFakeWhenOffline=True` (Shipping 빌드는 받지 않는다)
- 콘솔: `Titanic.Dashboard fake on`, 끄기는 `fake off`. 이번 실행에만 쓴다

서버 응답을 기다리지 않고 화면을 확인할 수 있게 Unreal 이 만든다. 서버가 같은 입력에 대해 이보다 나은 답을 주면 된다.

| 단계 | 옮기는 차 |
| --- | --- |
| `NONE` | 없음 |
| `SMALL` | 사용 불가 칸에 선 차 가운데 다음에 출항하는 배에 실을 차 (배가 정해지지 않은 차는 먼저 싣는 지역의 차) |
| `MEDIUM` | 사용 불가 칸에 선 차 모두, 그리고 그 칸으로 오던 차에게 새 칸 (`assignments`) |
| `LARGE` | `MEDIUM` 에 더해 같은 주차장 다른 구역에서 앞이 막힌 다음 배의 차를 선적 차례대로 `MEDIUM` 대수만큼 |

야적장 사용 불가의 막힌 칸 차는 `start_s` 전에 옮길 수 있는 만큼만 넣는다: (`start_s` − `base_s`) × 재배치 전용 조 수 ÷ 재배치 한 대 8분, 먼저 실을 차부터. 앞이 막힌 차는 꺼낼 수 없어서 차마다 앞을 막은 차(덜 막힌 쪽 통로 기준)를 먼저 넣는다. 재배치 전용 조 수(`robots.<구역>.relocate`)는 앞을 막은 차까지 다 옮기는 데 드는 조 수에 여유 15% 를 둔 값이고, 2조 이상, 그 구역에서 주차 조를 뺀 조의 3분의 2 이하다. 전용 조를 두는 단계는 그 구역의 주차 조(`park`)를 기본보다 두 조 줄인다. `LARGE` 의 다른 구역 차는 이 제한 없이 `MEDIUM` 의 막힌 칸 차 대수(제한 전)까지다. 지금이면(`start_s` = `base_s`) 막힌 칸의 차는 하나도 넣지 않는다.

옮겨 갈 칸은 같은 주차장에서 Unreal 의 기본 채움 순서(`FYardFlow::FillOrder`)로, 비어 있고 통로에서 막히지 않은 칸을 고른다. 요약 숫자는 대수에 평균 작업 시간(재배치 한 대 6분, 선적 한 대 7분)을 곱한 어림값이다. 재배치 한 대 8분은 전용 조가 대기 자리에서 나가 옮기고 돌아오는 시간에 열이 비기를 기다린 시간을 더한 실측값이다. AMR 고장과 출고 지연에는 옮기는 차가 없고 `robots` 로 주차 조만 줄인다: AMR 고장은 구역마다 고장 난 조 수 × 단계(1, 2, 3)만큼, 출고 지연은 두 구역 모두 단계 + 1 조만큼 줄이고, 기본 주차 조의 절반 아래로는 줄이지 않는다. 이때 이벤트로 늘어나는 선적 시간의 어림값은 무대응의 20% 로 둔다. 추천은 두 배가 모두 정시인 단계 가운데 `moved` 가 가장 적은 것이다.

### 가짜 응답으로 잰 값 (2026-12-21)

시연 시작 상태(2,000대), 기준 첫날 10:00(`36000`), S1 출항 계획은 그때 값 `127600`(지금은 `133200`). 표의 정시와 늦음도 그때 출항 계획으로 적은 것이다. 이벤트가 없으면 S1 의 마지막 차는 `125734`(31분 전)에 실린다. 같은 조건을 되풀이하면 같은 값이 나온다.

| 이벤트 | 단계 | `robots` | S1 마지막 차 | 그 밖 |
| --- | --- | --- | --- | --- |
| B1 전체 사용 불가, 6시간 뒤(`57600`)부터 끝까지 | `NONE` | 없음 | 2,289대 가운데 329대를 싣지 못함 | |
| | `SMALL` | B 주차 13, 전용 15 | 14분 전 (정시) | 옮김 568대 |
| | `MEDIUM` | B 주차 13, 전용 16 | 28분 늦음 | 옮김 677대 |
| | `LARGE` | B 주차 13, 전용 16 | 47분 늦음 | 옮김 961대 |
| 같은 이벤트, 3시간 뒤(`46800`)부터 | `SMALL` (전용 12조) | | 174대를 싣지 못함 | 시간이 모자라 258대만 옮김 |
| AMR-B05, AMR-B17, AMR-C03 고장 6시간 | `NONE` | 없음 | 59분 늦음 | |
| | `SMALL` | B 주차 13, C 주차 7 | 22분 전 (정시) | 출구 대기 최대 166초 |
| | `MEDIUM` | B 11, C 6 | 42분 전 | 출구 대기 평균 42초 |
| | `LARGE` | B 9, C 5 | 86분 전 | 출구 대기 평균 22분, 최대 63분 |
| F2 38대 2시간 출고 지연 | `NONE` | 없음 | 31분 늦음 | |
| | `SMALL` | B 13, C 6 | 9분 늦음 | |
| | `MEDIUM` | B 12, C 5 | 58분 전 (정시) | 출구 대기 평균 16초 |
| | `LARGE` | B 11, C 4 | 10분 전 | 출구 대기 평균 117초 |

## 생산계획서와 시작 상태

- 생산계획서 `unreal/Content/Data/sim/production_plan.csv` 의 제목은 `seq, factory, vin, model, color, region, ship, plan_off_s` 다. `plan_off_s` 는 그 차가 공장을 나올 계획 시각(초, t=0 부터)이고, 시뮬레이션 모드에서 EV 를 뺀 공장(F1~F5)의 차는 이 시각에 출구에 나온다. EV 공장은 조립 라인의 택트가 나오는 시각을 정하므로 `plan_off_s` 를 따르지 않는다. 같은 공장 안에서 앞 줄보다 이른 값은 앞 줄 시각으로 맞춘다. 열이 없으면 지금처럼 공장마다 택트 간격으로 나온다.
- 요청 본문의 `seq` 는 생산계획서의 `seq` 이고 `next_seq` 는 공장마다 다음에 나올 줄 가운데 가장 작은 `seq` 다 (시뮬레이션 모드). 실시간 모드에는 계획서가 없어서 `seq`와 `ship`을 채울 수 없으므로 계산 요청을 보내지 않는다.
- 시작 상태: `unreal/Config/DefaultGame.ini` 의 `[/Script/Titanic.TwinDashboardSettings] StartState` 에 파일을 주면, 기록을 새로 시작할 때마다(처음 실행, 처음으로, 다시 실행) 그 파일의 차를 칸에 세워 둔 채 시작한다. 상대 경로는 `unreal/Content/Data` 기준이다. 콘솔에서는 `Titanic.StartState <경로>`(경로가 `Saved/` 로 시작하면 `unreal/Saved` 기준) 로 바꾸고 바로 처음부터 다시 시작한다. `Titanic.StartState off` 면 빈 야적장으로 시작한다. 파일이 없거나 읽지 못하면 빈 야적장으로 시작하고 로그에 남긴다.
- 시작 상태 파일의 모양은 `POST /api/orders` 요청 본문의 `yard` 와 같다. 요청 본문 전체를 줘도 되고 `yard` 안의 내용만 줘도 된다. 읽는 칸:

| 칸 | 쓰는 방법 |
| --- | --- |
| `slots[]` 의 `slot`, `vin`, `state` | `state` 가 `occupied` 인 칸에 그 `vin` 의 차를 세운다. `reserved` 는 세우지 않는다. 모르는 칸, 겹친 칸은 건너뛴다 |
| `vehicles[]` 의 `vin`, `seq`, `region`, `ship`, `plan_off_s` | 그 차의 수출 지역과 배, 출고 계획 시각. `seq` 가 생산계획서에 있으면 차종과 색, 만든 공장을 그 줄에서 가져온다 (시뮬레이션 모드). 없으면 EV 공장 GV90 으로 세우고 `seq` 는 파일 값을 그대로 쓴다 |
| `next_seq` | 시작 상태에 세운 차가 없는 공장은 이 `seq` 앞의 줄을 이미 나온 것으로 친다. 세운 차가 있는 공장은 세운 차 가운데 가장 뒤의 줄 다음부터 낸다 |

| `closed_slots` | 그 칸을 사용 불가로 두고 `until_s`(파일의 `base_s` 기준으로 옮김)에 푼다 |

다른 칸(`robots`, `ships`)은 읽지 않는다. 시작 시각은 늘 처음(0초)이다. `Titanic.Dashboard dump` 로 뽑은 파일을 다시 읽으면 같은 칸에 같은 VIN 의 차가 선다(6,119대, 사용 불가 568칸으로 확인). DefaultGame.ini 의 `StartState` 는 시뮬레이션 모드(기본값, `bSimulation`)에서만 쓰고, 지금 값은 우린님 PR 6 의 `sim/initial_yard.json`(2,000대)이다.

### 계획서와 칸 구조는 계산 서버가 같은 파일을 쓴다

- 생산계획서: 계산 서버는 `backend/scorer/data/demo/production_plan.csv`, Unreal 은 같은 내용의 사본 `unreal/Content/Data/sim/production_plan.csv` 를 읽는다. 요청의 `plan_ref` 는 파일 이름이다. 두 파일이 같은지는 `git rev-parse HEAD:backend/scorer/data/demo/production_plan.csv HEAD:unreal/Content/Data/sim/production_plan.csv` 의 두 값이 같은지로 본다. 계획서를 바꾸면 두 곳을 같은 커밋에서 바꾼다.
- 칸 구조: `yard_slots.csv`, `yard_access.csv` 는 요청에 싣지 않는다. 12,150칸은 실행 중 바뀌지 않고 요청이 이미 1~2 MB 이기 때문이다. 계산 서버는 `backend/scorer/data/` 의 두 파일을 쓰고(`layout.json` 이 바뀔 때 `tools/export_yard.bat` 으로 다시 뽑는다), 요청의 `yard.layout` 으로 같은 판인지 확인한다. `hash` 는 `yard_slots.csv` 를 파일 차례대로 읽어 줄마다 `slot,x_m,y_m` 과 줄바꿈(`\n`)을 이은 바이트(좌표는 파일에 적힌 소수 둘째 자리 글자 그대로)의 FNV-1a 64비트 값을 16자리 소문자 16진수로 쓴 것이다. 지금 값은 `54e623adc5deb644` 이고, PR 6 의 `yard_slots.csv` 로 셈한 값과 같다. 다르면 400 `LAYOUT_MISMATCH` 로 거절한다.

### 운항 계획과 선적 (임시)

- `unreal/Content/Data/sim/sailing_plan.csv`: `ship, departure_s, load_start_s, capacity`. 시뮬레이션은 `load_start_s` 에 그 배에 정해진 차를 선적 줄에 넣기 시작하고(빈칸 5% 규칙이나 버튼과 상관없이), 30분마다 새로 세운 그 배의 차를 더 넣는다. 출항 2시간 전(선적 마감) 뒤에 세운 차는 이번 항차에 싣지 않는다. 배는 용량을 다 채우지 않아도 정해진 차를 다 실으면 정시다.
- 배 용량 `capacity` 는 10,800대다. 현대글로비스가 2026년에 들인 세계 최대급 자동차 운반선이 10,800 CEU 급이다. CEU 는 소형차 기준 환산이라 GV90 같은 대형 SUV 는 실제로 덜 실린다. 3D 배의 갑판 자리는 배마다 1,452자리라, 갑판이 차면 그 배의 갑판만 비우고 계속 싣는다(실린 대수는 누적).
- 선적 속도(시뮬레이션 값): 배 안 경사로는 오르는 줄과 내려오는 줄이 따로 있고, 덜 찬 층 가운데 앞의 세 층을 같이 채운다. 주차 로봇은 B 40조, C 16조. 시연 데이터(시작 2,000대 + 계획서 2,667대, 계획서의 마지막 차가 나오면 생산을 멈춤)로 잰 값: S1(2,289대)은 0초부터 실어 125,734초(34.9시간)에 다 실렸다(처음 16시간 1,171대, 시간당 73대, 그 뒤 시간당 약 50대). S2(2,378대)는 127,600초부터 실어 273,558초에 다 실렸다(146,000초, 시간당 약 59대). 이 값은 운항 계획이 S1 0~127600, S2 127600~275400 일 때 쟀다. 지금 운항 계획(sailing_plan.csv)은 S1 0~133200(D+1 13:00 출항), S2 133200~280800(D+3 06:00 출항)이다. S2 의 `load_start_s` 는 전처럼 S1 의 출항 시각이다. 선적 마감(출항 2시간 전)은 계획서의 차가 16시간에 다 나와 영향이 없다. 뒤로 갈수록 느린 것은 남은 차가 열 안쪽에 있어 앞차를 옮겨 세우는 일이 늘기 때문이다(S2 까지 1,278회).

## 확인 방법

- 실제 요청 본문: Unreal 에서 `Titanic.Dashboard dump` 를 실행하면 그 순간의 `POST /api/orders` 본문이 `unreal/Saved/Dashboard/order_request.json` 에 저장된다. 이벤트는 입력 창의 값이다(`Titanic.Dashboard event zone B1 0.5 6` 으로 정한 뒤 `dump`). 이 파일을 서버 테스트 입력으로 쓴다.
- 서버만 띄워 볼 때:

```
curl -s -X POST http://localhost:8080/api/orders -H "Content-Type: application/json" -H "Idempotency-Key: test-1" --data-binary @docs/dashboard/examples/order_request.json
curl -s http://localhost:8080/api/orders/{order_id}
curl -s -X POST http://localhost:8080/api/orders/{order_id}/actual -H "Content-Type: application/json" --data-binary @docs/dashboard/examples/actual.json
```

## 정해야 할 것

| 항목 | Unreal 쪽 임시 값 |
| --- | --- |
| 이벤트 세 종류(`ZONE_CLOSED`, `AMR_FAULT`, `DELIVERY_DELAY`)를 명세에 넣을지 | 넣자고 제안 ([api.md](api.md) 의 "명세와 다른 것") |
| `yard.ships`, `yard.closed_slots`, `yard.layout` | 확정 (api.md) |
| 요약 숫자의 `ships`, `amr_work_s`, `amr_distance_m` | 넣자고 제안 |
| 다른 주차장으로 옮기는 재배치를 허용할지 | 허용하지 않음 (위 조건) |
| 계산 제한 시간 | 30초가 지나면 화면에 실패로 표시 |
| 처음부터 야적장에 있던 차의 `seq` | 시작 상태 파일의 값을 그대로 쓴다. 계획서에 없는 차는 음수로 주기를 권한다 |
| 아직 선박이 정해지지 않은 차의 `ship` | 빈 글자 `""` |
| 서버 주소 | `Config/DefaultGame.ini` 의 `ServerUrl="http://localhost:8080"` (따옴표가 없으면 `//` 뒤가 잘린다) |
