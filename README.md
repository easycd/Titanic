# Titanic

현대자동차 울산 EV 공장 의장 공정과 수출 선적부두 야적장을 언리얼 엔진으로 옮기는 디지털 트윈 프로젝트. 라인에서 조립한 제네시스 GV90을 포함해 울산 사업장 공장 여섯 곳의 수출차가 야적장 칸에 서고 운반선에 실리기까지를 보여 준다. 구역 폐쇄, AMR 고장, 출고 지연이 생기면 백엔드가 대응안을 계산하고, 언리얼은 그 결과를 받아 화면에서 비교하고 고른 안대로 이어서 재생한다. 화면에 보이는 프로그램 이름은 YardSim이다.

![배치도](docs/layout-plan.png)

## 폴더

저장소는 작업별로 폴더를 나눈다. 언리얼, 백엔드, 웹, 문서 작업이 서로의 파일을 건드리지 않게 하기 위해서다.

| 경로 | 내용 |
| --- | --- |
| `unreal/` | 언리얼 프로젝트 전체. `Titanic.uproject`가 여기 있다 |
| `backend/` | 언리얼의 계산 요청을 받는 서버(`server/`, Spring Boot, Java 21), 대응안을 만들고 결과를 예측하는 계산 서버(`scorer/`, Python FastAPI), 연결 시험용 가짜 계산 서버(`fake-scorer/`), 언리얼을 켜지 않고 실제값을 재는 프로그램(`yardsim/`) |
| `infra/` | 서버, 계산 서버, DB, Prometheus, Grafana를 띄우는 Docker Compose 구성. 노트북용 `compose.yaml`, EC2용 `compose.prod.yaml`, 환경 변수 본보기 `.env.example` |
| `web/` | 요청 한 건의 결과를 보여 주고 HTML과 CSV로 내려받는 결과 보고서 페이지(`result-report/`) |
| `docs/` | 공장 조사, 배치 설명, 대시보드 설계와 API, 최적화 기록, 모델 미리보기 |

`unreal/` 안은 아래와 같다. 문서(`docs/`)에 적힌 `Tools/...`, `Content/...`, `Source/...` 같은 경로와 명령은 모두 `unreal/` 폴더 기준이다.

| 경로 | 내용 |
| --- | --- |
| `Tools/layout/` | 라인 배치와 로봇 프로그램 정의. 모든 좌표의 기준 |
| `Tools/modeling/` | 3D 모델 생성 스크립트 (파이썬, GLB 출력) |
| `Tools/sim/` | 본보기 생산계획서 생성 (`make_plan.py`). 지금 쓰는 계획서는 `../backend/scorer/demo/make_demo.py`로 만든 것이다 |
| `Tools/night/` | 밤 조명의 자리와 바닥 빛 지도 생성, 시각별 화면 촬영 |
| `Tools/check/` | 간섭 검사, 도로 검사, 미리보기 렌더, GLB 검증, C++ 코어 대조 |
| `Tools/geo/` | 공장 주변의 실제 지도·지형 자료(OpenStreetMap, Terrain Tiles)를 공장 좌표로 정리한 것 |
| `SourceArt/Models/` | 생성된 GLB 모델 (Git LFS) |
| `SourceArt/Env/` | 블렌더로 만든 공장 건물 부품, 나무, 운반선 원본 |
| `Content/Data/` | 언리얼이 읽는 배치(`layout.json`, 야적장 칸 포함), 에셋 정보(`assets.json`), 차종별 모델과 색(`car_models.json`), 야적장 길과 바닥 높이(`yard_ground.json`), 밤 조명 자리(`lights.json`), 시뮬레이션 입력(`sim/`: 생산계획서, 운항 계획, 시작할 때의 야적장 상태) |
| `Source/Titanic/` | 런타임 모듈. `Core/`는 엔진 없이도 빌드되는 계산 코드, `Dashboard/`는 대시보드 화면과 서버 통신 |
| `Source/TitanicEditor/` | 에디터 모듈. GLB 임포트와 레벨 생성 |
| `Binaries/Win64/` | 컴파일된 모듈 세 개만 저장소에 넣는다 |

## 지금 되는 것

- 의장 라인: 로봇, 컨베이어, 작업자가 택트에 맞춰 GV90을 조립한다. 모든 물체에 충돌체가 있고 간섭 검사를 통과한 배치다.
- 야적장 물류: 공장 여섯 곳(EV, F1~F5)에서 나온 차가 구내 도로로 인계 구역에 오면 주차 로봇(AMR) 56조(B 입구 40조, C 16조. 한 조는 로봇 2대)가 A·B·C 주차장 12,150칸(구역 `A1`~`C6`, 칸 번호 `구역-열-칸`)에 세운다. EV 공장 차는 운전 작업자가 몰고 가고 셔틀로 돌아온다.
- 선적: 세워 둔 차를 수출 지역 순서대로 꺼내 선적 도로와 선미 램프로 운반선 2척(`S1` GLOVIS, `S2` EUKOR. 배 안 10개 층, 운항 계획의 한 척 용량 10,800대)에 싣는다. C 주차장 차는 연결 도로로 A 주차장 통로를 거쳐 간다. 앞을 막은 차를 옮긴 횟수를 센다.
- 차량 기록: 차마다 VIN, 수출 지역, 주차 칸, 배, 라인 투입·완성·주차·선적 시각을 쌓아 CSV로 내보낸다. 차를 누르면 카메라가 따라가며 정보를 띄운다.
- 시뮬레이션 모드: 켜면 바로 이 모드로 시작한다. `unreal/Content/Data/sim/`의 생산계획서와 운항 계획을 읽고, 야적장에 2,000대가 서 있는 상태에서 재생한다. 운항 계획의 출항 시각은 `S1` D+1 13:00, `S2` D+3 06:00이다.
- 낮과 밤: 시뮬레이션 시각에 맞춰 해, 달, 별이 움직이고 해가 낮아지면 야적장 조명탑과 도로 가로등이 켜진다. 0시에 시작하므로 첫 화면은 밤이다.
- 디지털 보기: 위쪽 줄의 `디지털 전환` 버튼이나 G 키로 물체를 윤곽선만 남긴 화면으로 바꾼다.

![선적부두 야적장 지도](docs/yard-map.png)

아직 없는 것(생산계획서와 처음 칸 배정을 백엔드에서 바로 받는 연결, 나머지 다섯 공장의 라인 등)은 [야적장 물류와 시뮬레이션 모드](docs/simulation.md#아직-없는-것)에 적었다.

### 대시보드

야적장 지도, 야적 현황, 출항 현황을 3D 화면 위에 보여 주고, 이벤트를 넣어 대응안을 비교한다.

- 이벤트 입력: 구역 폐쇄, AMR 고장, 출고 지연. 폐쇄할 구역, 고장 난 AMR, 출고가 늦어질 공장(F1~F5)은 여러 개를 고를 수 있다.
- 대응안 비교: 미대응과 1단계(최소 이동), 2단계(부분 재배치), 3단계(전면 재배치)의 예측값을 나란히 보이고 추천안을 표시한다. `미리 보기`로 재배치 경로를 3D에서 보고 `적용`으로 이어서 재생한다.
- 미선적 차량: 출항까지 배에 싣지 못하는 차의 수를 대응안 카드와 결과 요약에 보인다.
- 취소: 계산 중이거나 비교하는 중에는 `취소`로 나가고, 적용한 뒤 결과를 재는 동안에는 `적용 취소`로 적용한 시각으로 돌아간다.
- 결과 요약: 미대응 예측값, 적용한 안의 예측값, 재생해서 잰 실제값을 표로 견주고 CSV로 내보낸다. 최근 결과 8개는 프로그램을 끌 때까지 다시 볼 수 있다.
- 시각 이동: 타임라인을 누르거나 `이동`에 일·시·분을 적어 그 시각으로 간다.

화면마다 자세한 설명은 [대시보드](docs/dashboard/README.md)에 있다.

## 실행

1. Git LFS로 저장소를 받고 언리얼 5.8로 `unreal/Titanic.uproject`를 연다.
2. `Content/Maps/Factory` 레벨에서 플레이를 누른다.
3. 대응안을 계산하려면 서버를 띄운다. 서버가 없어도 재생은 되지만 대응안 비교 화면에 `서버에 연결할 수 없습니다`가 나온다.

### 조작

| 키 | 동작 |
| --- | --- |
| W A S D | 카메라 이동 |
| Space / C | 누르고 있는 동안 위로 / 아래로 |
| Shift | 누르고 있는 동안 카메라 속도 3배 |
| 마우스 끌기 / 휠 | 시점 돌리기 / 카메라 속도 조절 |
| 차 누르기 | 그 차를 따라가며 차량 정보 표시 |
| 1 / 2 / 3 / 4 | 공장 내부 / 완성차 출구 / 야적장 / 선적부두로 이동 |
| P, = / - | 일시정지, 배속 올림 / 내림 |
| G | 디지털 보기 켜기 / 끄기 |
| Tab / M | 패널 숨기기 / 지도 확대 |

나머지 조작과 콘솔 명령은 [언리얼 프로젝트](docs/unreal.md)에 있다.

### 서버 연결

노트북에서는 Docker Compose로 서버와 계산 서버, DB를 함께 띄운다. 명령은 저장소 맨 위에서 시작한다.

```
cd infra
cp .env.example .env
# .env 에서 POSTGRES_PASSWORD, GRAFANA_ADMIN_PASSWORD 를 채운다
docker compose up -d --build
```

언리얼이 부르는 주소는 `unreal/Config/DefaultGame.ini`의 `ServerUrl`이고 기본값은 `http://localhost:8080`이다. 패키징한 프로그램에서는 실행 인자로 바꿀 수 있다.

```
Titanic.exe -ServerUrl=http://<서버 주소>:8080
```

서버 없이 화면만 점검할 때는 콘솔에서 `Titanic.Dashboard fake on`을 실행하면 가짜 응답을 쓴다. 서버 구성과 EC2 배포는 [infra](infra/README.md)에 적었다.

## 차량 모델과 저작권

GV90은 직접 만들었고, 아이오닉 5, 투싼, G80은 공개 모델을 고쳐 쓴다. GV80과 팰리세이드도 원래 외부 모델이 있었지만 저작권(라이선스) 문제로 삭제하고 이미 있던 모델로 바꿨다.

- 팰리세이드: 재배포가 허용되지 않는 라이선스라 삭제했다. 지금은 투싼 모델로 보인다.
- GV80: 원작자와 출처를 확인하기 어려워 삭제했다. 지금은 GV90 모델로 보인다.

두 파일은 2026-12-28에 `main`의 지난 커밋 기록에서도 지웠다. 예전 PR 기록이나 전에 받아 둔 폴더에 남은 사본은 꺼내 쓰지 않는다. 출처와 라이선스는 [밖에서 구한 차량 모델](docs/vehicle-models.md)에 있다.

## 문서

- [공장 조사](docs/factory-research.md)
- [배치와 동작](docs/layout.md)
- [언리얼 프로젝트](docs/unreal.md)
- [낮과 밤](docs/day-night.md)
- [야적장과 차량 기록](docs/yard.md)
- [야적장 물류와 시뮬레이션 모드](docs/simulation.md)
- [시연 진행 안내](docs/demo.md)
- [대시보드](docs/dashboard/README.md), [언리얼과 서버의 API](docs/dashboard/api.md), [백엔드 전달 사항](docs/dashboard/backend.md)
- [최적화](docs/optimization.md)
- [공장 건물과 구내 모델](docs/factory-model.md), [도로 모델](docs/road-model.md), [밖에서 구한 차량 모델](docs/vehicle-models.md)
- [서버](backend/server/README.md), [계산 서버](backend/scorer/README.md), [yardsim](backend/yardsim/README.md), [결과 보고서](web/result-report/README.md)

## 개발 환경

- Unreal Engine 5.8 (5.8.x면 된다)
- Git LFS (`git lfs install` 후 클론)
- C++를 고칠 때만: Visual Studio 2022 또는 2026, "C++를 사용한 게임 개발" 워크로드, MSVC v14.44 이상, Windows 11 SDK(10.0.26100)
- 모델과 배치를 다시 만들 때만: Python 3.10 이상(numpy, scipy, pillow), C 컴파일러(gcc 또는 Visual Studio의 MSVC)

### 컴파일된 모듈

`unreal/Binaries/Win64`의 `UnrealEditor-Titanic.dll`, `UnrealEditor-TitanicEditor.dll`, `UnrealEditor.modules`는 저장소에 들어 있다. 언리얼 5.8이면 Visual Studio 없이 `unreal/Titanic.uproject`를 바로 열 수 있다.

- "Titanic could not be compiled" 창이 뜨면 위 세 파일이 받은 브랜치의 최신 커밋과 같은지, 엔진이 5.8인지 확인한다.
- `unreal/Source/`를 고친 사람은 에디터에서 빌드한 뒤 위 세 파일을 같은 커밋에 넣는다. 빠뜨리면 다른 팀원이 열 때 다시 컴파일하라는 창이 뜬다.
- 직접 컴파일할 때 오류 내용은 아래 명령으로 볼 수 있다. 엔진 경로는 설치 위치에 맞춘다.

```
"C:\Program Files\Epic Games\UE_5.8\Engine\Build\BatchFiles\Build.bat" TitanicEditor Win64 Development -Project="%CD%\unreal\Titanic.uproject" -WaitMutex
```

## 협업 규칙

여러 명이 같은 저장소를 쓰므로 아래 규칙을 지킨다. 언리얼 에셋은 병합이 안 되기 때문에 특히 "같은 파일을 동시에 고치지 않는다"가 가장 중요하다.

### 처음 설정

```
git lfs install
git clone https://github.com/hyundai-autoeverSW/Titanic
git config user.name "GitHub 아이디"
git config user.email "GitHub에 등록한 메일"
```

클론 뒤 `git lfs ls-files`로 GLB와 uasset이 LFS로 받아졌는지 확인한다.

폴더를 나누기 전에 받아 둔 작업 폴더는 pull 한 뒤 맨 위에 남은 `Saved/`, `Intermediate/`, `DerivedDataCache/`를 지우거나 `unreal/` 안으로 옮긴다. 언리얼이 만든 임시 폴더라 git 이 옮겨 주지 않는다. 프로젝트는 이제 `unreal/Titanic.uproject`로 연다.

### 폴더별 규칙

- 언리얼 작업은 `unreal/`, 백엔드는 `backend/`, 웹 작업은 `web/`, 문서는 `docs/` 안에서만 한다. 한 PR 이 두 폴더를 함께 바꾸는 일은 되도록 피한다.
- 무시할 파일은 폴더마다 따로 적는다. 언리얼 빌드 산출물은 `unreal/.gitignore`, 백엔드와 웹의 `node_modules`, `.venv` 같은 것은 각각 `backend/.gitignore`, `web/.gitignore`, 운영체제 파일처럼 어디서나 생기는 것만 맨 위 `.gitignore`에 둔다.
- Git LFS 설정은 맨 위 `.gitattributes` 하나로 저장소 전체에 적용된다. 확장자 기준이라 어느 폴더에 넣어도 LFS 로 올라간다.
- 이 문서의 명령과 경로는 따로 적지 않으면 `unreal/` 폴더에서 실행하는 것을 기준으로 한다.

### 작업 나누기

1. 할 일은 Jira(프로젝트 `TTN`)에서 관리한다. 시작하기 전에 일감을 만들고 본인을 담당자로 지정한다. 같은 영역을 맡은 사람이 있으면 먼저 이야기한다.
2. 일감 하나에 브랜치 하나, PR 하나를 원칙으로 한다.
3. GitHub Issues 는 트러블슈팅 기록용으로 쓴다. 겪은 문제와 원인, 해결 방법을 남긴다.

### 브랜치

- 기준 브랜치는 `develop`이다. 작업 브랜치는 `develop`에서 만들고, PR 도 `develop`으로 보낸다. `main`은 `develop`을 병합해 갱신하고, 작업 브랜치를 `main`에 바로 합치지 않는다.
- `develop`과 `main`은 언제 받아도 빌드되고 플레이되는 상태로 둔다. 둘 다 직접 push하지 않고 PR로만 넣는다.
- 작업 브랜치 이름은 `종류/Jira키-영문요약`으로 짓는다.

| 종류 | 용도 | 예 |
| --- | --- | --- |
| `feat` | 기능 추가 (C++, 블루프린트, UI) | `feat/TTN-20-yard-reassign` |
| `fix` | 버그 수정 | `fix/TTN-15-door-carrier-collision` |
| `model` | 3D 모델 추가·수정 | `model/TTN-18-forklift` |
| `layout` | 배치·로봇 프로그램 변경 | `layout/TTN-21-trim-line-gap` |
| `level` | 레벨 편집, 조명, 연출 | `level/TTN-24-pier-lighting` |
| `backend` | 백엔드 (`backend/`) | `backend/TTN-33-slot-assign` |
| `web` | 웹 프론트엔드 (`web/`) | `web/TTN-30-dashboard` |
| `docs` | 문서 | `docs/TTN-27-setup-guide` |

- 작업이 하루를 넘기면 `develop`을 자주 받아 merge한다. 바이너리 파일이 섞여 있으니 rebase나 강제 push는 하지 않는다.
- 병합된 브랜치는 지운다.

### 커밋 메시지

기존 이력처럼 한국어로, 무엇을 바꿨는지 한두 문장으로 쓴다. 마침표 없이 끝내도 된다.

```
작업자 모델 다시 제작. 손가락 있는 장갑, 안전화, 반사띠 조끼 추가
트림 1공정 도어 캐리어와 로봇 R80 간섭 수정
```

- 한 커밋에는 한 가지 변경만 넣는다.
- 생성 스크립트를 고쳤으면 스크립트와 다시 만든 결과물(GLB, json, uasset)을 같은 커밋에 넣는다.
- "수정", "update"처럼 내용을 알 수 없는 메시지는 쓰지 않는다.

### PR

- `develop`으로 보낸다. 제목은 커밋 메시지 규칙을 따르고, 본문 첫 줄에 Jira 키를 적는다(예: `TTN-20`).
- 본문에는 바꾼 것, 확인한 것(아래 "올리기 전 확인" 결과), 화면이 바뀌었으면 스크린샷을 넣는다.
- 한 명 이상 승인을 받은 뒤 작성자가 Squash merge 한다.
- 리뷰어는 하루 안에 확인한다. 바이너리 변경은 diff가 안 보이니 브랜치를 받아 에디터에서 직접 열어 본다.

### 언리얼 에셋 (.uasset, .umap)

바이너리라 두 사람이 같은 파일을 고치면 한쪽 작업은 버려야 한다.

- 이미 있는 에셋이나 레벨을 고치기 전에 잠근다. 다 고치고 PR이 병합되면 푼다.

```
git lfs lock Content/Maps/Factory.umap     # 잠그기
git lfs locks                              # 누가 무엇을 잠갔는지 보기
git lfs unlock Content/Maps/Factory.umap   # 풀기
```

- 남이 잠근 파일은 고치지 않는다. 급하면 잠근 사람에게 먼저 말한다.
- 레벨 작업은 `Content/Maps/Work/이름_주제.umap` 서브레벨에서 하고, 완성되면 `Factory` 레벨에 스트리밍으로 붙인다. `Factory.umap`을 여러 명이 동시에 잡지 않기 위해서다.
- 에셋 이동·이름 변경은 탐색기가 아니라 에디터 콘텐츠 브라우저에서 하고, 폴더 우클릭 "Fix Up Redirectors"를 실행한 뒤 커밋한다.
- 에디터를 닫은 상태에서 pull 한다. 열어 둔 채로 받으면 에셋이 덮어써지지 않거나 깨질 수 있다.

### 직접 고치면 안 되는 파일

아래 파일은 스크립트나 `Titanic.Build`가 만든다. 손으로 고치면 다음에 다시 만들 때 사라진다. 원본 스크립트를 고치고 다시 생성한다.

| 생성물 | 만드는 곳 | 다시 만드는 방법 |
| --- | --- | --- |
| `SourceArt/Models/*.glb`, `Content/Data/assets.json`, `../docs/previews/` | `Tools/modeling/` | `python Tools/modeling/build.py [에셋 이름]` |
| `Content/Data/layout.json`, `../docs/layout-plan.png` | `Tools/layout/` | `python Tools/layout/build.py` |
| `../docs/yard-map.png` | `Tools/layout/yard_map.py` | `python Tools/layout/yard_map.py` (`layout.json`을 다시 만든 뒤) |
| `Content/Data/lights.json`, `SourceArt/Night/LightMap.png` | `Tools/night/lights.py` | `python Tools/night/lights.py` |
| `Content/Meshes/SM_*`, `Content/Materials/` | `TwinBuilder.cpp` | 에디터 콘솔 `Titanic.Build meshes` |
| `Factory.umap` 안의 `TwinGenerated` 태그 액터 | `TwinBuilder.cpp` | 에디터 콘솔 `Titanic.Build level` |

`Factory` 레벨에 직접 놓은 액터(태그 없는 것)는 `Titanic.Build level`을 돌려도 남는다.

### 새로 만드는 에셋

자동 생성 폴더(`Content/Meshes`, `Content/Materials`)와 섞이지 않게 아래 폴더에 둔다.

| 폴더 | 내용 |
| --- | --- |
| `Content/Blueprints/` | 블루프린트 |
| `Content/UI/` | 위젯 |
| `Content/Art/` | 직접 만든 메시, 텍스처, 재질 |
| `Content/Effects/` | 나이아가라 효과 |
| `Content/Audio/` | 사운드 |
| `Content/Maps/Work/` | 개인 작업용 서브레벨 |

이름은 영문으로 짓고 종류별 접두사를 붙인다.

| 접두사 | 종류 | 접두사 | 종류 |
| --- | --- | --- | --- |
| `BP_` | 블루프린트 | `T_` | 텍스처 |
| `WBP_` | 위젯 블루프린트 | `NS_` | 나이아가라 시스템 |
| `SM_` | 스태틱 메시 | `SK_` | 스켈레탈 메시 |
| `M_` | 재질 | `MI_` | 재질 인스턴스 |
| `SFX_` | 사운드 | `DT_` | 데이터 테이블 |

### C++

- Unreal 코딩 표준을 따른다. 이 프로젝트 클래스에는 `Twin` 접두사를 붙인다 (`ATwinUnit`, `FTwinBuilder`).
- `Source/Titanic/Core/`에는 엔진 헤더를 넣지 않는다. 파이썬 검사 도구와 같이 엔진 없이 빌드돼야 한다.
- 주석은 한국어로, 코드만 봐서는 알 수 없는 이유를 적는다.
- `Development Editor` 빌드에서 새 경고가 나오지 않게 한다.

### 좌표와 단위

- 모든 물체 위치의 기준은 `Tools/layout/`이다. 레벨에서 설비나 로봇을 손으로 옮기지 말고 배치 스크립트를 고친다.
- 배치 데이터는 m, 오른손 좌표(+Y 북쪽)이고 언리얼은 cm, 왼손 좌표라 Y 부호가 반대다. 변환은 `TwinData.h`의 `ToPoint`로 한다.

### 올리기 전 확인

바꾼 범위에 맞는 검사를 돌리고 결과를 PR 본문에 적는다.

| 바꾼 것 | 확인 |
| --- | --- |
| 배치, 로봇 프로그램, 모델 | `python Tools/check/collide.py` 간섭 0건 |
| `Source/Titanic/Core/` | `python Tools/check/core_test/compare.py` 차이 없음 |
| C++, 에셋, 레벨 | 에디터 빌드 성공, 플레이 후 콘솔 `Titanic.Verify` 어긋남 0건 |
| 화면에 보이는 것 | 바뀐 곳 스크린샷 첨부 |

### 하지 않는 것

- `unreal/` 아래의 `Binaries/`(컴파일된 모듈 세 개는 예외), `Intermediate/`, `Saved/`, `DerivedDataCache/` 커밋 (`unreal/.gitignore`에 있음)
- `backend/`, `web/`의 `node_modules/`, 가상환경, 빌드 결과, `.env` 커밋 (각 폴더 `.gitignore`에 있음)
- `main`, `develop`에 강제 push, 남의 브랜치에 강제 push
- 100MB가 넘는 파일을 LFS 밖에서 커밋. 새 바이너리 확장자가 생기면 `.gitattributes`에 먼저 추가한다.
