# 낮과 밤

시뮬레이션 시각에 맞춰 해, 달, 별이 움직이고, 해가 지면 등이 켜진다. 자리는 울산 북위 35.55도, 동경 129.37도, 한국 시각으로 계산한다.

## 보는 법

| 명령 | 하는 일 |
|---|---|
| `Titanic.Sky noon` / `dusk` / `midnight` / `dawn` | 하늘만 그 시각으로 바꾼다. 시뮬레이션 시각은 그대로다 |
| `Titanic.Sky 13` | 하늘을 13시로 고정한다 (0~24) |
| `Titanic.Sky auto` | 다시 시뮬레이션 시각을 따른다 |

앱은 시뮬레이션 0시에 시작하므로 처음 화면이 밤이다. 낮 성능을 잴 때는 `-ExecCmds="Titanic.Sky 13, Titanic.Bench 이름 quit"` 처럼 하늘을 먼저 고정한다.

시뮬레이션 D+0 은 2026년 9월 24일로 둔다. 보름에 가까워 밤 11시에 달이 45도 높이에 뜬다. 날짜는 `Config/DefaultGame.ini` 의 `[/Script/Titanic.TwinSkySettings]` 에서 바꾸고, 달의 모양과 뜨는 시각은 날짜를 따라간다.

## 하늘

- 해의 방향은 시뮬레이션 30초마다 한 번 바꾼다. 60배속에서도 그림자를 매 프레임 다시 그리지 않게 하려는 것이다.
- 해가 지평선 아래 13도로 내려가면 끄고, 그림자 없는 약한 달빛을 남긴다.
- 노출이 밤을 낮처럼 끌어올리지 않게 밤에는 하한을 둔다. 시각을 건너뛰면 노출을 새로 잡는다. 하늘빛은 엔진이 여러 프레임에 나눠 다시 계산하므로, 낮에서 밤으로 건너뛴 직후 0.3초쯤은 화면이 푸르게 밝다.
- 별 약 2,450개 가운데 밝은 90여 개는 실제 자리에 있다. 나머지는 은하수 쪽에 촘촘하게 뿌린 것이라 실제 별과 맞지 않는다.
- 달은 실제(0.5도)보다 크게 3도로 그린다. 실제 크기로는 무늬가 보이지 않는다. `Titanic.Sky.MoonSize 0.5` 로 되돌릴 수 있다.

## 등

| 종류 | 수 | 설명 |
|---|---|---|
| 경기장형 조명탑 | 18 (새로) | 야적장과 부두 가장자리. 등판 가운데 38 m, 투광등 60개, 점검 발판 두 단, 울타리 사다리 |
| 도로 가로등 | 83 (새로) | 높이 10 m, 팔 2.4 m, 간격 35 m |
| 기존 가로등과 투광등 | 455, 363 | 메시는 그대로 두고 켜졌을 때 보이는 렌즈만 덧붙인다 |

실제 조명(라이트 액터)은 쓰지 않는다. 등이 비추는 자리를 `SourceArt/Night/LightMap.png` 에 미리 계산해 두고, 화면 뒤처리에서 표면의 색, 방향, 높이에 맞춰 더한다. 차 지붕과 옆면은 밝아지고, 등보다 높은 지붕과 배 안, 공장 안에는 닿지 않는다. 가까운 등에 실제 빛을 켜서 비교하려면 `Titanic.Sky.Lights 8` 처럼 수를 준다.

계산한 바닥 밝기(중앙값)는 A 72, B 59, C 57 lux, 선적 도로 65, 자동차 도로 16 lux 다. 노출이 야적장에 맞춰져 있어서, 화면에서는 가로등만 있는 길을 이 비율보다 밝게 그린다. C 구역 가장자리는 4 lux 까지 어둡다.

밝기는 `Titanic.Sky.Ground`(바닥), `Lens`(렌즈), `Glow`(번짐), `Stars`(별), `Moon`(달빛), `Exposure`(밤 노출 하한), `Shadow`(등 아래 그늘)로 맞춘다.

## 다시 만들기

1. 등 자리와 빛 지도: `python Tools/night/lights.py`. 칸, 차로, 로봇 경로, 건물과 겹치지 않는지 함께 확인한다.
2. 모델: `Tools/night/kit/` 의 `run.py` 머리말대로 블렌더 MCP 에서 `s1`~`s8` 을 순서대로 실행한다. 원본은 `SourceArt/Night/night.blend` 다. 달은 조각 붓으로 약 2,300번 새긴 뒤 색을 칠하고 면을 줄였다.
3. 언리얼 에셋: `-run=TitanicBuild -night`. 셰이더를 고쳤으면 `TwinNight.cpp` 의 `NightVersion` 숫자를 올려야 재질이 다시 만들어진다.
4. 해와 달 위치 시험: `python Tools/night/astro_test.py`

5. 화면 확인: `Tools/night/make.ps1 -Assets -List Tools/night/review.txt` 가 빌드, 에셋, 사진 촬영을 차례로 한다. 사진은 `Saved/Screenshots/Shots` 에 남는다.

미리보기는 [previews/night](previews/night) 에 있다. `game_` 으로 시작하는 것은 게임 화면이고, 나머지는 블렌더에서 뽑아 밝기가 다르다.

## 참고한 자료

모델과 색은 모두 직접 만들었고 외부 사진이나 고도 자료를 파일로 쓰지 않았다. 아래는 눈으로 보고 견주거나 숫자를 옮긴 것이다.

- 달의 모습: [FullMoon2010.jpg](https://en.wikipedia.org/wiki/File:FullMoon2010.jpg) (Gregory H. Revera, CC BY-SA 3.0). 견주어 보기만 했다.
- 바다와 크레이터의 자리와 지름: 위키백과 [달의 평원 목록](https://en.wikipedia.org/wiki/List_of_plains_on_the_Moon), [크레이터 목록](https://en.wikipedia.org/wiki/List_of_craters_on_the_Moon) (CC BY-SA). 바다의 윤곽은 이 숫자를 바탕으로 손으로 맞췄다.
- 밝은 별: 위키백과 [가장 밝은 별 목록](https://en.wikipedia.org/wiki/List_of_brightest_stars)과 별자리별 목록 (CC BY-SA). `stars.csv` 에서 이름에 `*` 가 붙은 24개는 출처 페이지로 확인하지 않은 값이다.
- 조명탑: [Abacus Lighting](https://abacuslighting.com/?p=15849) 의 높이와 발판 설명, 위키미디어 공용의 야구장·축구장 조명탑 사진(球場 照明塔, Flutlichtmast 검색). 견주어 보기만 했다.
