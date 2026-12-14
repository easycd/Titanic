# 야적장과 차량 기록

라인을 나온 GV90을 수출 선적부두 야적장에 세웠다가 자동차 운반선에 싣는 과정을 다루기 위한 바탕이다. 어떻게 세워야 싣기 좋은지를 비교하는 것이 목표다. 이 문서는 칸 배치와 차량 기록을, [야적장 물류와 시뮬레이션 모드](simulation.md)는 공장에서 칸까지의 움직임과 배치 계산을 붙이는 자리를 다룬다.

## 선적부두

위치와 윤곽은 위성 사진에서 읽었다. 좌표는 [배치와 동작](layout.md)의 공장 좌표(m)다.

- 부두는 EV 공장에서 태화강 하류로 3.0~3.9 km 떨어진 북쪽 강변에 있다. 의장 공장의 완성차 출구에서 야적장 입구까지 구내 도로로 3,608 m 다(`layout.json`의 `yard.route`). 왕복 2차로이고, 지도의 구내 도로를 따라가되 출구와 야적장 입구 쪽은 새로 이었다.
- 야적 구역은 세 곳이다.

| 구역 | 자리 | 칸 수 |
| --- | --- | --- |
| A 부두 안벽 | 안벽을 따라 길이 약 870 m | 2,347 |
| B 부두 뒤 대형 야적장 | 아산로 고가 안쪽, 약 16만 ㎡ | 8,253 |
| C 강변 구역 | 부두 서쪽 강변 띠 | 1,838 |

- 자동차 운반선은 위성 사진에 접안해 있던 두 자리에 한 척씩 둔다(`S1`, `S2`. 길이 200 m, 폭 32.3 m). 모양은 이 부두에서 현대차를 싣는 배의 사진을 보고 만들었다(`Tools/modeling/siteship.py`): 뱃머리를 상류로 두고 우현을 안벽에 대며, 선미 판 한가운데에 낸 문에서 램프를 곧게 뒤로 내리고 측면 램프는 접어 올린 상태다. 배 안에는 차를 싣는 갑판 10층과 층 사이 경사로 9개, 기둥, 조명이 있다(층 높이와 경사로 배치는 이 급 운반선의 공개 자료를 따른 일반적인 값이다). `S1`은 흰 선체에 파란 아랫단, `S2`는 크림색 선체에 파란 아랫단이다. 길이·폭·갑판 높이(수면 위 28 m)는 이 급 배의 일반적인 값으로 정했다.
- B 구역의 띠 1~3(2,335칸)을 EV 공장 차량용으로 비워 두고(`use` 가 `sim`) 바깥 둘레에 초록 테두리를 그렸다. 나머지 칸에는 다른 공장 차량이 서 있는 것으로 했다. 이 구분은 가정이다. `Tools/layout/yard.py`의 `SIM_BANDS`에서 바꾼다.
- 칸 크기(2.75 × 5.6 m), 한 열 8대, 통로 7 m 도 정한 값이다. 실제 야적장의 칸 치수는 공개된 자료가 없다.
- 야적장 입구의 인계 자리 3곳과 로봇 대기 자리 10곳에도 초록 테두리를 그렸다.
- 선적 도로(왕복 2차로, 폭 6.8 m)는 야적장 입구 통로의 남쪽 끝에서 내려가 아산로를 건너고, A 구역의 둘째와 셋째 띠 사이 통로를 따라가다 운반선 선미 앞에서 안벽으로 내려간다. 도로가 띠를 가로지르는 곳은 세 열씩 비웠다. 안벽 윗면이 야적장 바닥보다 높아 마지막 20 m 는 비탈이다. 자리는 `yard.py`의 `LOAD_START`, `LOAD_CROSS`, `load_road()`가 정하고, 층마다 세우는 줄과 층 사이를 오가는 길은 `DECK`과 `deck_levels()`가 정한다(추정). 경사로의 자리는 `siteship.py`가 만드는 모델과 같아야 한다. 선적하는 순서는 [야적장 물류와 시뮬레이션 모드](simulation.md)에 적었다.

## 주차 칸

실제 야적장처럼 통로 없이 앞뒤로 붙여 세우는 블록 주차다.

- 띠(band): 통로와 통로 사이의 블록. 구역마다 강 쪽에서부터 1, 2, 3 … 으로 센다.
- 열(column): 띠 안에서 한 줄로 서는 최대 8대. 한 열의 차는 앞차가 빠져야 뒤차가 나올 수 있다.
- 칸 번호: `구역+띠-열-순번`. 예를 들어 `B03-112-5`는 B 구역 3번 띠, 112번 열, 통로에서 다섯 번째 칸이다.

칸은 `Content/Data/layout.json`의 `yard.zones[].bands[].cols[]`에 `[첫 칸 x, y, 칸 수]`로 들어 있고, 다음 칸은 띠를 가로지르는 방향으로 5.6 m 씩 간다. 파이썬(`yard.slots`)과 C++(`FVehicleLog::LoadYard`)가 같은 규칙으로 푼다.

## 차량 기록

`Source/Titanic/Core/TwinVehicleLog.h`의 `Twin::FVehicleLog`가 맡는다. 엔진 없이도 컴파일되는 코드다.

- 차량은 택트(기본 60초)마다 한 대씩 라인에 들어오고, 들어온 차례가 순번이다. 플레이를 시작할 때 라인 위의 59대와, 이미 나간 것으로 치는 150대를 기록한다.
- 차마다 수출 지역(미국, 유럽, 중동)과 실을 배를 갖는다.
- VIN 은 17자리이고 9번째 자리는 규격대로 계산한 검증 숫자다: `KMT` + `GV9EA` + 검증 숫자 + 연식 `T` + 공장 `U` + 일련번호 6자리. 실제 GV90의 VIN 체계는 공개되지 않아 자리 구성만 규격을 따른 가상의 값이다. `FVinRule`에서 바꾼다.
- 차량 상태는 `ON_LINE → FINISHED → IN_TRANSIT → PARKED → LOADING → LOADED` 순서로 바뀐다.
- 사건은 `LINE_IN`, `LINE_OFF`, `TRANSIT_START`, `HANDOVER`(인계 자리 도착), `PARKED`, `UNPARKED`, `LOAD_START`, `LOADED` 여덟 가지이고 시각 순서로 쌓인다. 시각은 시뮬레이션 시각(초)이다.
- 라인 투입부터 주차까지는 공장과 야적장 물류가 스스로 적는다. 선적은 아직 움직임이 없어 아래 함수로 적는다. 주차를 손으로 바꿀 때도 같은 함수를 쓴다.

| 함수 (`ATwinFactory`, 블루프린트에서도 호출) | 하는 일 |
| --- | --- |
| `ParkVehicle(Vin, SlotId)` | 칸에 세운다. 칸이 차 있거나 차가 이미 서 있으면 false |
| `UnparkVehicle(Vin)` | 칸에서 뺀다 |
| `LoadVehicle(Vin, Ship)` | 배에 싣는다. 서 있던 칸은 비운다 |
| `ExportVehicleLog(Folder)` | CSV 로 내보낸다 |

C++ 에서는 `GetVehicleLog()`로 차량, 사건, 칸 목록을 직접 읽을 수 있다.

### 내보내는 파일

플레이를 끝낼 때 자동으로, 또는 콘솔에서 `Titanic.Vehicles export [폴더]`로 `Saved/VehicleLog/`에 쓴다. UTF-8 CSV 라 엑셀에서 바로 열린다.

| 파일 | 한 줄 | 열 |
| --- | --- | --- |
| `vehicles.csv` | 차량 한 대 | `vin, serial, model, color, color_hex, region, plan_ship, state, line_in_s, line_off_s, parked_s, loaded_s, slot, slot_x_m, slot_y_m, slot_yaw_deg, slot_lat, slot_lon, ship` |
| `vehicle_events.csv` | 사건 하나 | `seq, time_s, vin, event, place, x_m, y_m, yaw_deg` |
| `yard_slots.csv` | 칸 하나 | `slot, zone, band, column, row, x_m, y_m, yaw_deg, lat, lon, use, vin` |
| `yard_access.csv` | 쓸 수 있는 칸 하나 | `slot, aisle_side, aisle_y_m, rows_to_pass, default_order` |

`slot`은 마지막으로 섰던 칸이라 선적한 뒤에도 남는다. 위도·경도는 공장 좌표를 실제 위치로 되돌린 값이다.

### 콘솔 명령

```
Titanic.Vehicles status                 지금 기록된 수
Titanic.Vehicles export [폴더]          CSV 내보내기
Titanic.Vehicles park VIN 칸번호        주차 기록
Titanic.Vehicles unpark VIN
Titanic.Vehicles load VIN 배이름        선적 기록
Titanic.Vehicles test [초] [quit]       자체 점검
```

`Titanic.Vehicles test`는 시각을 건너뛰어 차들이 야적장에 서게 한 뒤(기본 4시간) 주차된 차 10대를 배에 실어 보고, VIN 중복과 검증 숫자, 칸과 차량이 서로 가리키는지, 사건 시각의 순서를 확인해 로그에 `차량 기록 점검: … 어긋남 0건`을 남긴다.
