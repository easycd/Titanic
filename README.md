# Titanic

현대자동차 울산 EV 공장 의장 공정을 언리얼 엔진으로 옮기는 디지털 트윈 프로젝트. 생산 차종은 제네시스 GV90이다.

![배치도](Docs/layout-plan.png)

## 폴더

| 경로 | 내용 |
| --- | --- |
| `Docs/` | 공장 조사, 배치 설명, 모델 미리보기 |
| `Tools/layout/` | 라인 배치와 로봇 프로그램 정의. 모든 좌표의 기준 |
| `Tools/modeling/` | 3D 모델 생성 스크립트 (파이썬, GLB 출력) |
| `Tools/check/` | 간섭 검사, 미리보기 렌더, GLB 검증, C++ 코어 대조 |
| `SourceArt/Models/` | 생성된 GLB 모델 (Git LFS) |
| `Content/Data/` | 언리얼이 읽는 배치(`layout.json`)와 에셋 정보(`assets.json`) |
| `Source/Titanic/` | 런타임 모듈. `Core/`는 엔진 없이도 빌드되는 장면 계산 코드 |
| `Source/TitanicEditor/` | 에디터 모듈. GLB 임포트와 레벨 생성 |

## 문서

- [공장 조사](Docs/factory-research.md)
- [배치와 동작](Docs/layout.md)
- [언리얼 프로젝트](Docs/unreal.md)

## 개발 환경

- Unreal Engine 5.8, Visual Studio 2022 (C++ 게임 개발 워크로드)
- Git LFS (`git lfs install` 후 클론)
- 모델과 배치를 다시 만들 때만: Python 3.10 이상(numpy, scipy, pillow), C 컴파일러(gcc 또는 Visual Studio의 MSVC)
