# backend/yardsim

대응안을 적용했을 때의 실제값을 Unreal 을 켜지 않고 재는 콘솔 프로그램이다 (Jira TTN-25, C-11). Unreal 의 계산 코어(`unreal/Source/Titanic/Core`)를 그대로 가져다 빌드하고, 결과도 Unreal 이 서버로 보내는 M6 본문과 같은 모양(`{level, summary}`)으로 쓴다.

## 돌리는 법

MSVC 와 파이썬이 있어야 한다. `backend\scorer` 에서:

```
python -m tools.to_yardsim <요청.json> <폴더> [--events <이벤트.json>]     :: 단계마다 입력을 만든다
..\yardsim\yardsim.bat <폴더> [요청.json]                                  :: 빌드하고 단계마다 잰다. 네 단계에 1분쯤
python -m tools.compare_actual <폴더> [--csv <파일>]                       :: 예측과 실제의 비교표
```

요청 파일을 같이 주면 yardsim 이 `base_s` 까지 돌린 야적장이 요청에 적힌 야적장과 칸마다 같은지 먼저 본다. 다르면 멈춘다.

| 단계 폴더의 파일 | 내용 |
| --- | --- |
| `actual.json` | 잰 값. M6 본문과 같다 |
| `detail.json` | 건너뛴 재배치 줄의 이유, 배마다 실은 수와 닫힌 칸에 남은 수. 두 번째 배까지 이어서 돌린 값이다 |
| `unreal.json` | (있으면) 같은 대응안을 Unreal 에서 잰 M6 본문. yardsim 의 결과가 이것과 한 글자라도 다르면 1 로 끝난다 |

재는 배는 `base_s` 뒤에 먼저 떠나는 배 하나이고, 다 싣거나 출항 뒤 6시간이 지나면 끝낸다. Unreal 의 결과 요약과 같은 규칙이다.

## Unreal 과 같은지 확인한 결과 (2026-12-22)

같은 요청(`base_s` 36000, 야적장 2814대)을 Unreal 과 yardsim 에 넣고 M6 본문을 견줬다. 견준 여섯 경우 모두 같았다.

| 이벤트 | Unreal 과 견준 단계 |
| --- | --- |
| B1 전체 폐쇄, 57600 s 부터 | NONE, SMALL, MEDIUM, LARGE |
| 로봇 3조 고장, 6시간 | MEDIUM |
| F2 의 38대 출고 2시간 지연 | MEDIUM |

고장과 지연의 NONE, SMALL, LARGE 는 코어를 고친 뒤에 Unreal 로 쟀다(맨 아래).

`results/` 에 요청, 이벤트, 결과, 비교표가 있다. 코어나 아래 표의 코드를 고친 뒤에는 이렇게 다시 견준다. 일부러 바꾼 것이면 Unreal 에서 다시 재서 `unreal.json` 을 바꾼다.

```
python -m tools.to_yardsim ..\yardsim\results\request.json ..\yardsim\results\b1 --events ..\yardsim\results\b1\events.json
..\yardsim\yardsim.bat ..\yardsim\results\b1
```

계산 서버의 `planner.py` 가 바뀌면 대응안이 달라지므로 `unreal.json` 과도 달라진다.

## Unreal 코드에서 옮겨 온 부분

코어 밖에 있어서 yardsim 이 따로 갖고 있는 순서다. 왼쪽을 고치면 `yardsim.cpp` 도 같이 고쳐야 한다.

| Unreal | yardsim |
| --- | --- |
| `TwinFactory.cpp` 의 BeginRecording, PreloadYard, UpdateVehicleLog, RunOps, StartLoadingShip | `FSim` |
| `Dashboard/DashResult.cpp` 의 Begin, Tick, Seek, Measure, ActualJson | `FRun` |

## 결과를 읽을 때 주의할 점

- `compare_actual` 의 예측은 배 두 척을 합친 값이고 실제는 S1 하나만 잰 값이다. `load_time_s`, `relocations`, `departures`, `amr_distance_m` 의 차이는 대부분 여기서 나오므로 모형의 오차로 읽으면 안 된다. 바로 견줄 수 있는 것은 `S1.expected_s`, `S1.on_time`, `moved`, `blocked`, `amr_work_s` 이다.
- S1 이 다 못 실린 경우의 `expected_s` 149200 과 `load_time_s` 113200 은 실제로 끝난 시각이 아니라 측정을 끊은 값(출항 뒤 6시간)이다.

## B1 폐쇄에서 S1 과 S2 가 떠나지 못하는 까닭

| 단계 | 옮김 / 요청 | S1 실림 / 전체 | 닫힌 칸에 남은 S1 | S2 실림 |
| --- | --- | --- | --- | --- |
| NONE | 0 / 0 | 1955 / 2289 | 334 | 0 |
| SMALL | 68 / 90 | 2005 / 2289 | 284 | 0 |
| MEDIUM, LARGE | 558 / 757 | 2118 / 2289 | 171 | 0 |

MEDIUM 과 LARGE 는 계산 서버가 같은 재배치 목록을 줘서 값이 같다. Unreal 에서도 MEDIUM 의 S1 2118대, S2 0대를 확인했다.

- 대응안이 S1 차를 다 옮기지 않는다. B1 에 S1 차가 336대 있는데 재배치 목록에는 159대만 들어 있고 S2 차가 598대 들어 있다. 먼저 떠나는 배의 차를 먼저 넣어야 한다 (`scorer/app/planner.py`).
- 재배치 201건이 빠진다. 195건은 길이 막혀 버린 것이고, 4건은 차가 이미 칸을 떠났고, 2건은 이미 공장을 나온 차의 칸 배정이다. 195건 가운데 148건은 코어가 목록의 순서를 건너뛰어 같은 열의 통로 쪽 칸을 먼저 채우는 바람에 안쪽 칸으로 갈 길이 막힌 것이다 (`TwinYard.cpp` 의 `PumpRelocations`).
- S2 가 한 대도 안 실리는 것은 코어가 선적 줄 맨 앞 차례의 차만 고르기 때문이다. 닫힌 칸에 남은 S1 차가 줄 맨 앞을 차지해서 S2 차례가 오지 않는다 (`TwinYard.cpp` 의 `PlanNext`).

## 코어를 고친 뒤 (작업 브랜치 `feat/TTN-25-core-b1`)

위의 둘째와 셋째를 코어에서 고쳤다. 대응안은 그대로다.

- `PumpRelocations`: 옮겨 세우면 같은 열의 더 안쪽에 잡아 둔 칸이 막히는 줄은 미루고 안쪽부터 채운다. 그런 줄만 남아 30분 동안 멈추면 그때 옮긴다.
- `PlanNext`, `CountWaiting`: 사용 불가 칸에 갇힌 차는 실을 차례를 정할 때 건너뛴다.

| B1 폐쇄 | 옮김 (전, 후) | 건너뜀 (전, 후) | S1 실림 (전, 후) | S2 실림 (전, 후) |
| --- | --- | --- | --- | --- |
| NONE | 0, 0 | 0, 0 | 1955, 1955 | 0, 1777 |
| SMALL | 68, 78 | 22, 12 | 2005, 2008 | 0, 1821 |
| MEDIUM, LARGE | 558, 671 | 201, 88 | 2118, 2137 | 0, 2303 |

로봇 고장과 출고 지연은 네 단계 모두 고치기 전과 값이 같다. 고친 코어로 Unreal 을 빌드해 세 이벤트의 네 단계씩 열두 경우를 다시 쟀고, 모두 yardsim 과 같다(2026-12-22). `results/b1/` 의 `unreal.json` 은 고치기 전 값이고, 이 브랜치에서 `results/b1` 을 돌리면 다르다고 나온다. 고친 값은 `results/b1_core_fix/` 에 있다.

S1 은 여전히 다 싣지 못한다. 첫째 원인(대응안)은 [`B1_PLANNER.md`](B1_PLANNER.md) 에 정리했다.

## 선적 줄에서 빠지던 차

출고 지연의 SMALL 과 LARGE 에서 S2 차가 각각 2대, 16대 실리지 않은 채 남던 것을 고쳤다. `StartLoadingShip` 이 옮겨 세우는 중이라 선적 줄에 못 들어간 차까지 넣은 것으로 세어 다시 부르지 않았다. 이제 줄에 들어간 차만 세고 나머지는 30분 뒤 차례에 다시 넣는다. 네 단계 모두 S2 2378대가 실린다. M6 값은 LARGE 의 `amr_distance_m` 만 4101425 에서 4101564 로 바뀌었고, 로봇 고장과 B1 폐쇄는 그대로다. Unreal 의 열두 경우도 yardsim 과 같다(2026-12-22).
