# 언리얼 프로젝트

## 처음 여는 순서

1. `git lfs install` 후 저장소를 받는다. `SourceArt/Models/*.glb`가 몇 KB 이상인지 확인한다 (130바이트쯤이면 LFS 포인터만 받은 것이니 `git lfs pull`).
2. `Titanic.uproject`를 우클릭해 Visual Studio 프로젝트를 만들고 `Development Editor`로 빌드한다. 더블클릭해서 에디터가 빌드하게 해도 된다.
3. 에디터 콘솔(`` ` `` 키)에서 `Titanic.Build`를 실행한다. GLB를 `/Game/Meshes`로 임포트하고 `/Game/Maps/Factory` 레벨을 만든다.
4. 플레이를 누르면 라인이 돈다.

에디터를 띄우지 않고 3번을 하려면:

```
UnrealEditor-Cmd.exe Titanic.uproject -run=TitanicBuild
```

모델이나 배치를 바꾼 뒤에는 `Titanic.Build meshes` 또는 `Titanic.Build level`만 다시 돌리면 된다. 레벨을 다시 만들 때는 `TwinGenerated` 태그가 붙은 액터만 교체하므로 직접 추가한 액터는 남는다.

## 조작

| 키 | 동작 |
| --- | --- |
| W A S D | 카메라 이동 |
| 마우스 버튼을 누른 채 끌기 | 시점 돌리기 (커서는 화면 버튼을 누르도록 늘 보인다) |
| 마우스 휠, [ / ] | 카메라 속도 내림 / 올림 (2~400 m/s) |
| 1 / 2 / 3 / 4 | 공장 내부 / 완성차 출구 / 야적장 / 선적부두로 이동 |
| E | 대피 시작 / 복귀 |
| P | 일시정지 |
| = / - | 배속 올림 / 내림 |

화면 오른쪽 위의 버튼으로도 같은 일을 한다.

| 줄 | 버튼 |
| --- | --- |
| 이동 | 공장 내부, 완성차 출구, 야적장, 선적부두 |
| 카메라 속도 | 느리게, 빠르게 (지금 속도 표시) |
| 재생 배속 | ÷2, ×2, 멈춤/재생, 차량 표시 켜고 끄기 |
| 생산 속도 | 느리게, 빠르게. 차 한 대가 나오는 간격을 240, 180, 120, 90, 75, 60초로 바꾼다 |
| 시뮬레이션 | 켜기/끄기 ([야적장 물류와 시뮬레이션 모드](simulation.md)) |

생산 속도를 바꾸면 라인 위의 모습은 그대로 두고 빠르기만 달라진다. 도로와 야적장의 일정은 간격에 맞춰 짠 것이라 새로 시작한다.

콘솔 명령: `Titanic.Evacuate`, `Titanic.Resume`, `Titanic.TimeScale 10`, `Titanic.Time 600`, `Titanic.Pause`, `Titanic.Takt 90`(생산 간격, 초), `Titanic.Camera factory|door|yard|pier`, `Titanic.Camera speed 50`, `Titanic.Sim on|off|status`, `Titanic.Yard [초]`. 차량 기록을 다루는 `Titanic.Vehicles`는 [야적장과 차량 기록](yard.md)에 적었다.

`Titanic.Verify`는 플레이 중에 여러 시각으로 옮겨 가며 모든 물체의 충돌체 위치를 배치 데이터와 대조한다. 배치 데이터는 간섭 검사를 통과한 것이라, 여기서 어긋남이 0건이면 엔진 안에서도 겹치는 물체가 없다. 첫 시각에서는 충돌체 껍질마다 트레이스를 쏴서 물리 충돌체가 실제로 만들어졌는지도 확인한다.

`Titanic.Tour`는 정해 둔 시점 34곳(실내 10, 실외 6, 선적부두와 운반선 7, 이송 도로 2, 야적장 물류 5, 화면 버튼 1, 대피 3)을 돌며 스크린샷(`Saved/Screenshots/Tour/`)과 프레임 시간을 남기고, 대피를 한 번 돌린 뒤 `Titanic.Verify`와 `Titanic.Yard`까지 실행한다. 에디터 없이 한 번에 돌리려면:

```
UnrealEditor-Cmd.exe Titanic.uproject -game -windowed -ResX=1600 -ResY=900 -ExecCmds="Titanic.Tour 5 quit"
```

## 렌더링

- DX12, SM6. 조명은 전부 동적이고 Lumen을 쓴다. 하드웨어 레이 트레이싱을 지원하는 GPU에서는 그쪽으로 추적한다 (RTX 3060 기준 소프트웨어 추적보다 빠르다).
- 천장등은 그림자를 끈 스포트라이트라 아래로만 비춘다. 해와 하늘빛은 천창과 고측창으로 들어온다.
- 프레임은 RTX 3060 노트북, 1600×900에서 실내 46~65 fps (트림 라인 근처가 가장 낮다), 실외 58~85 fps. 지금 병목은 GPU다.
- 불투명 면은 메시마다 한 구역으로 합치고 색·금속성·거칠기·발광을 UV1~3에, 표면 무늬 번호를 UV4에 실어 `M_TwinPaint` 하나로 그린다. 유리만 재질 인스턴스를 따로 쓴다.
- 건물 밖의 풀밭, 숲, 물결, 아스팔트, 차선, 창 띠, 골강판은 텍스처 없이 `M_TwinPaint` 안의 Custom 노드(`TwinDetailShader.h`)가 월드 좌표로 계산해 그린다. 무늬 번호가 0인 실내 면은 그대로다. 코드 첫 줄의 판 번호를 올리면 다음 `Titanic.Build` 때 재질을 다시 만든다.
- 하늘은 대기와 볼류메트릭 구름, 먼 곳은 옅은 높이 안개다.
- 차체 색은 차량마다 다르다(`TwinFactory.cpp`의 `CarColors`, GV90 유광 외장색 13종을 순서대로. 색 값은 이름과 사진으로 맞춘 근사치다). 도장면은 임포트할 때 정점 색 R을 0으로 표시해 두고, 컴포넌트의 커스텀 프리미티브 데이터 0~3번(색, 적용 여부)으로 덮어쓴다. 로봇이나 캐리어가 든 도어·범퍼·FEM은 보이기 시작할 때, 그 부품이 아직 안 달린 차량 중 가장 가까운 차의 색을 받는다.
- 매 프레임 부품 4천여 개를 옮기는 비용이 가장 컸다. 그래서 카메라에서 1 m 떨어질 때마다 0.4 mm(화면에서 1/3 픽셀쯤, 최대 1 cm)보다 덜 움직인 묶음은 그 프레임에 옮기지 않는다. `Titanic.Verify`는 정확한 위치로 맞춘 뒤 검사한다.

## 구조

- `Source/Titanic/Core/` 엔진과 무관한 계산 코드. 배치 데이터를 읽어 시각 t의 모든 물체 위치를 낸다. `Tools/check/scene.py`와 같은 규칙이며 `Tools/check/core_test/compare.py`가 둘의 결과를 대조한다.
- `ATwinFactory` 레벨에 하나 있는 액터. 시작할 때 차량, 캐리어, 로봇, 작업자를 `ATwinUnit` 액터로 만들고 매 프레임 위치를 옮긴다. 블루프린트에서 `StartEvacuation`, `SetSimTime` 등을 부를 수 있다.
- `FTwinYardView` 도로와 야적장의 차, 주차 로봇, 셔틀, 운전 작업자를 그린다. 움직이는 것은 `ATwinUnit`이고 칸에 선 차는 색마다 인스턴스로 묶는다.
- `ATwinHUD`, `ATwinPlayerController` 차량 위의 VIN·수출 지역 표시와 화면 버튼.
- `ATwinUnit` 같이 움직이는 묶음 하나. 차량 한 대, 로봇 한 대, 작업자 한 명이 각각 액터다.
- `FTwinBuilder` (에디터) GLB를 읽어 스태틱 메시를 만들고, 간섭 검사에 쓴 볼록 껍질을 충돌체로 넣는다. 건물과 고정 설비는 레벨에 스태틱 메시 액터로 놓는다.

움직이는 물체는 물리 시뮬레이션이 아니라 배치 데이터대로 움직이는 키네마틱 물체다. 모두 충돌체가 있어서 물리 시뮬레이션하는 물체를 레벨에 추가하면 부딪힌다.
