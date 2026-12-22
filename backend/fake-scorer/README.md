# 가짜 계산 서버 (fake-scorer)

Jira TTN-41. 진짜 계산 서버가 나오기 전에 서버(`backend/server`)와 Unreal 사이의 연결을 시험하려고 만든 것이다. 명세의 계산 서버 API를 흉내 내고, 같은 입력에는 항상 같은 답을 준다. 지연이나 오류도 일부러 낼 수 있다.

- 기준: 팀 명세 `docs/specs/02-interface.md` **4절 "계산 서버 API"**. 메시지는 5절의 M3, M4, M7, M8이다. PR #4 브랜치 `docs/specs`의 커밋 e84707b 기준이다.
- 재배치 조건과 단계 규칙: `docs/dashboard/backend.md`의 "재배치의 조건", "서버가 없을 때 Unreal 의 가짜 응답", 그리고 `docs/dashboard/api.md`.
- 칸과 열 규칙: Unreal 코드(`TwinVehicleLog.cpp`의 `LoadYard`, `TwinYard.cpp`의 열 준비)를 Python으로 옮겼다(`app/yard.py`). 칸 목록은 `unreal/Content/Data/layout.json`에서 읽는다.
- 양식: 계산 서버(`backend/scorer`, 우린 님 PR #10, 커밋 254be48)의 `app/models.py`와 같다(클래스 17개의 JSON 스키마가 같다). 서버는 주소만 바꿔 끼우면 된다. 고칠 때는 양쪽을 함께 고친다.
  - `closed_slots` 범위 모양 `{zone, columns: [처음, 끝], until_s}`(예전 칸 이름 글자도 받는다), `yard.layout`, `ships[].load_start_s`, `vehicles[].plan_off_s`
  - `exit_wait_avg_s`, `exit_wait_max_s`는 셈하지 않으므로 응답에서 빼지 않고 `null`로 준다

명세와 dashboard 문서가 다를 때는 명세를 따랐다. 다른 점은 맨 아래 [명세, 문서와 다른 점](#명세-문서와-다른-점)에 적었다.

## 주소

| 방식 | 주소 | 받는 것 | 돌려주는 것 |
| --- | --- | --- | --- |
| POST | `/evaluate` | M3 (단계 `level` 하나: `NONE`, `SMALL`, `MEDIUM`, `LARGE`) | 200, M4 |
| POST | `/recommend` | M7 | 200, M8 |
| GET | `/health` | 없음 | 200, `{"status": "ok", "scorer_version": ..., "layout_slots": 12150}` |

| 응답 번호 | 언제 |
| --- | --- |
| 400 | 양식이 틀림. 본문은 명세 3절의 오류 모양 `{"code", "message", "field"}`이다. `code`는 `MISSING_FIELD` 또는 `INVALID_FIELD`이다 |
| 400 `LAYOUT_MISMATCH` | `yard.layout`의 칸 수나 `hash`가 서버의 배치도와 다름. `field`는 `yard.layout`. 아래 "칸 구조 판" |
| 401 | `SCORER_TOKEN`이 설정돼 있는데 `X-Scorer-Token` 머리말이 없거나 틀림. `/health`는 검사하지 않는다 |
| 500, 503 | 시험용 설정으로 일부러 낸 것 (아래) |

## 실행

Python 3.10 이상.

```
cd backend/fake-scorer
python -m venv .venv
.venv\Scripts\activate            # 리눅스, 맥: source .venv/bin/activate
pip install -r requirements-dev.txt
uvicorn app.main:app --port 8000
```

저장소 안에서 띄우면 `unreal/Content/Data/layout.json`을 저절로 찾는다. 저장소 밖에서 띄울 때는 `LAYOUT_JSON`으로 파일 위치를 알려 준다. 파일을 찾지 못해도 서버는 뜬다. 다만 `moves`와 `assignments`를 비워서 답하고, 그렇다고 로그에 남긴다.

확인:

```
git fetch origin
git show origin/docs/specs:docs/specs/examples/M3-evaluate-request.json > m3.json
curl -s http://localhost:8000/health
curl -s -X POST http://localhost:8000/evaluate -H "Content-Type: application/json" --data-binary @m3.json
```

### Docker

칸 목록을 이미지에 함께 넣으려고 빌드 기준 폴더를 저장소 맨 위로 둔다. 보낼 파일은 `Dockerfile.dockerignore`가 고른다. 이 파일은 BuildKit이 읽는데, 지금의 Docker는 기본으로 BuildKit을 쓴다.

```
docker build -f backend/fake-scorer/Dockerfile --build-arg TITANIC_REVISION=$(git rev-parse --short HEAD) -t titanic-fake-scorer .
docker run --rm -p 8000:8000 -e SCORER_TOKEN=secret titanic-fake-scorer
```

이미지 안에서는 8000번으로 뜬다. `TITANIC_REVISION`은 M4의 `scorer_version`(`fake-scorer@<커밋>`)으로 나간다.

## 환경변수

요청마다 다시 읽는다.

| 이름 | 기본 | 뜻 |
| --- | --- | --- |
| `SCORER_TOKEN` | 비어 있음 | 값이 있으면 `X-Scorer-Token` 머리말이 이 값과 같아야 한다. 아니면 401이다. 이름은 명세 4절과 `infra/.env.example`을 따랐다 |
| `FAKE_DELAY_S` | 0 | `/evaluate`와 `/recommend`가 답하기 전에 기다리는 초. 소수도 된다. 서버의 `SCORER_TIMEOUT_S`와 Unreal의 30초 제한을 시험할 때 쓴다 |
| `FAKE_FAIL_STATUS` | 0 (끔) | `503`(바쁨, 서버가 다시 보냄) 또는 `500`(서버가 `SCORER_ERROR`로 처리) |
| `FAKE_FAIL_RATE` | 1 | 실패할 확률, 0~1. 1이면 항상 실패한다. `FAKE_FAIL_STATUS`가 있을 때만 쓴다 |
| `FAKE_FAIL_PATHS` | `evaluate,recommend` | 실패시킬 주소 |
| `FAKE_FAIL_LEVELS` | 비어 있음 (모두) | `/evaluate`에서 이 단계만 실패시킨다. 예: `LARGE`. 카드 하나만 실패하고 `다시 계산`하는 흐름을 볼 때 쓴다 |
| `FAKE_SEED` | 없음 | 확률 실패에 쓰는 난수의 씨앗 |
| `FAKE_LARGE_MAX_EXTRA` | 비어 있음 (`MEDIUM`에서 옮긴 대수) | `LARGE`가 `MEDIUM`보다 더 옮기는 차의 상한. 고른 차의 앞을 막아 함께 옮기는 차도 센다. 숫자를 주면 그 대수 |
| `FAKE_LOAD_RATE_PER_H` | 300 (임시값) | 배마다 시간당 선적 대수 상한. `300`처럼 숫자 하나면 모든 배, `S1=280,S2=320,300`처럼 배 이름을 붙이면 그 배만. 0 이하나 틀린 조각은 버린다. **재원 님 측정 대기** |
| `LAYOUT_JSON` | 저장소의 `unreal/Content/Data/layout.json` | 칸 목록 파일 |
| `SCORER_VERSION` | `fake-scorer@0.1.0` | M4의 `scorer_version` |

검사 차례: 토큰(401) → 양식(400) → 지연 → 일부러 내는 실패(503, 500) → 계산.

예: 단계 하나가 가끔 바쁘다고 답하게 하기.

```
set FAKE_FAIL_STATUS=503
set FAKE_FAIL_RATE=0.3
set FAKE_FAIL_LEVELS=MEDIUM
uvicorn app.main:app --port 8000
```

## 어떻게 고르나

### 단계마다 옮기는 차

`backend.md`의 "서버가 없을 때 Unreal 의 가짜 응답"과 같은 규칙이다.

| 단계 | `moves` | `assignments` |
| --- | --- | --- |
| `NONE` | 없음 | 없음 |
| `SMALL` | 사용 불가 칸에 선 차 가운데 가장 먼저 출항하는 배에 실을 차 | 없음 |
| `MEDIUM` | 사용 불가 칸에 선 차 모두 | 사용 불가 칸으로 오는 중(`reserved`)인 차 |
| `LARGE` | `MEDIUM`에 더해, 같은 주차장 다른 구역에서 먼저 실을 차의 앞을 막은 차. 막힌 차의 선적 차례대로 고른다. 더 옮기는 대수는 `MEDIUM`에서 옮긴 대수까지다(재원 님 답) | `MEDIUM`과 같음 |

- 사용 불가 칸은 `yard.closed_slots`와 `ZONE_CLOSED` 이벤트로 정한다.
  - 범위 모양 `{zone, columns: [처음, 끝], until_s}`: 그 구역의 열 범위(양 끝 포함, 거꾸로 적어도 된다). `until_s`에 풀리고, `null`이면 끝까지 닫혀 있다. `base_s` 전에 이미 풀렸으면 뺀다.
  - 칸 이름 글자(예전 모양): 그 칸. 풀리는 시각을 모르니 끝까지 닫힌 것으로 본다.
  - `ZONE_CLOSED` 이벤트: 구역의 열을 열 번호 차례로 `amount`의 비율만큼(올림) 막는다. `start_s + duration_s`에 풀린다.
  - 한 칸이 여럿에 걸리면 늦게 풀리는 쪽을 쓴다. 범위 모양으로 구역 전체를 닫으면 같은 구역의 `ZONE_CLOSED`와 같은 차를 옮긴다(테스트로 확인).
- `AMR_FAULT`와 `DELIVERY_DELAY`에는 사용 불가 칸이 없으므로 옮기는 차도 없다. 그래서 네 단계가 모두 무대응과 같은 숫자다.
- 선적 차례: 출항이 이른 배(`yard.ships`가 없으면 배 이름 순서), 지역(미국, 유럽, 중동), `seq` 순서.

### 재배치 조건 (backend.md)

`tests/test_moves.py`의 `check()`가 받은 차례대로 한 건씩 옮겨 보며 아래를 모두 확인한다.

- `to_slot`은 `from_slot`과 같은 주차장이다.
- `moves`의 차는 그 순간 칸에 서 있는 차(`occupied`)다. 오는 중인 차는 `assignments`로 준다.
- 앞이 막힌 차는 꺼낼 수 없다. 고른 차 앞에 다른 차가 있으면 그 차도 함께 옮기고, `order`에서 앞에 둔다. 그래서 `moved`가 고른 대수보다 많을 수 있다.
- 새 칸은 안쪽이 모두 차 있고 앞이 비어 있는 칸이다(안쪽부터 채운다). 열마다 들어오는 통로는 Unreal과 같다. 통로가 두 쪽이면 남쪽 절반은 남쪽 통로로, 북쪽 절반은 북쪽 통로로 들어간다.
- 사용 불가 칸, 사용 불가 구역, 이미 차가 있거나 배정된 칸, 이번에 차가 떠나는 칸은 새 칸이 되지 않는다. 같은 칸이나 같은 차가 두 번 나오지 않는다.
- 새 칸을 고르는 차례:
  1. 안쪽 차보다 늦게 실을 차라서 새로 앞을 막게 되는 칸은 뒤로 미룬다.
  2. 닫힌 구역에서 가까운 구역을 먼저 쓴다.
  3. 안쪽 깊이가 얕은 칸부터 쓴다. 그래서 이어지는 차례가 여러 열에 나뉜다(api.md: "연속된 차례는 다른 열로").
  4. 그다음은 구역, 열 번호 순서다.
- 고장 난 AMR은 Unreal이 `yard.robots`에서 이미 빼고 보낸다. 가짜 서버는 그 수를 대응안의 재배치 작업 시간에만 쓴다. 선적 시간은 로봇 수로 나누지 않는다(아래).

### 칸 구조 판 (`yard.layout`)

요청의 `yard.layout` `{slots, hash}`가 서버의 배치도와 다르면 400 `LAYOUT_MISMATCH`로 거절한다. 칸 구조가 다르면 계산이 엉뚱해지기 때문이다(backend.md). `yard.layout`이 없거나 배치도를 찾지 못했으면 검사하지 않는다. 대문자 `hash`도 같은 값으로 본다.

- `hash`는 칸마다 `slot,x_m,y_m`과 줄바꿈(`\n`, 좌표는 소수 둘째 자리)을 차례로 이은 바이트의 FNV-1a 64비트 값이다. 16자리 소문자 16진수로 쓴다.
- 계산 서버(PR #10의 `layout_hash()`)는 `backend/scorer/data/yard_slots.csv`로 셈한다. 그 파일은 develop에 없고 다른 사람의 폴더이므로 가져오지 않았다.
- 가짜 서버는 Unreal(`DashOrder.cpp`)처럼 `layout.json`에서 칸 좌표를 계산해 같은 차례로 셈한다. 지금 값은 `12150`칸 `54e623adc5deb644`이고, api.md 예시와 계산 서버의 값이 같은 것을 테스트로 확인한다.

### 요약 숫자

backend.md에 "대수에 평균 작업 시간을 곱한 어림값"이라고만 적혀 있어서, 상수를 여기서 정했다(`app/planner.py`의 `Params`). 정의는 backend.md의 "요약 숫자를 재는 방법"을 따랐다. 로봇 수(`yard.robots`의 합)는 재배치 작업 시간에만 쓴다.

| 칸 | 어림 |
| --- | --- |
| `relocations` | 재배치를 마친 뒤의 배치에서, 같은 통로 쪽 안쪽에 먼저 실을 차가 있는데 그 앞에 선 차의 수 |
| `out_of_order` | 사용 불가 칸에 남은 차 가운데, 구역이 다시 열리기 전에 그 배의 선적이 끝났어야 하는 차 |
| `blocked` | 0 (조건을 지킨 값만 준다) |
| `load_time_s` | 아래 "선적 시간" |
| `exit_wait_avg_s`, `exit_wait_max_s` | 셈하지 않는다. 응답에서 빼지 않고 `null`(계산 서버 PR #10과 같다). Unreal은 `-`로 보인다 |
| `departures` | `yard.ships` 가운데 `base_s` 뒤에 출항하는 배의 수. `yard.ships`가 없으면 실을 차가 있는 배의 수 |
| `moved` | `moves`의 수 |
| `ships[]` | 배마다 실을 차가 다 실리는 시각으로 `expected_s`(계획 출항 시각과 비교해 늦은 쪽)와 `on_time`을 정한다. `yard.ships`가 있을 때만 넣는다 |
| `amr_work_s` | 재배치 한 건에 A 420초, B 180초, C 240초 |
| `amr_distance_m` | 선적 한 대에 A 500 m, B 750 m, C 1,200 m. 옮겨 세움 한 번에 60 m, 재배치 한 건에 A 900 m, B 250 m, C 300 m |

### 선적 시간

재원 님 답(PR #8 "팀이 정할 것" 2번)을 따른다. 선적 시간을 로봇 수로 나누지 않고, 배마다 "시간당 선적 대수 상한"으로 센다.

- 선적 1대 시간은 그대로 A 360초, B 420초, C 600초다. 차 한 대가 칸에서 배까지 가는 시간이다.
- 시간당 선적 대수 상한은 배마다 다르게 줄 수 있다(`FAKE_LOAD_RATE_PER_H`, `Params.load_rate_per_h`, `Params.load_rate_by_ship`). 값이 아직 없어서 **임시값 300대/시간**을 쓴다. **재원 님 측정 대기**다. 측정값이 나오면 기본값을 바꾼다.
- 계산 순서:
  1. 대응안의 재배치를 먼저 한다. 재배치 작업 시간 ÷ 로봇 수만큼 선적 시작이 늦어진다.
  2. 배는 출항 차례로 하나씩 싣는다. 배의 선적은 앞 배가 끝난 뒤, 그리고 그 배의 `load_start_s`(있으면)보다 앞서지 않게 시작한다.
  3. 차는 상한의 간격(3600 ÷ 상한 초)으로 한 대씩 떠나고, 마지막 차는 선적 1대 시간 뒤에 배에 닿는다. 그래서 배 하나의 선적은 시작 + (대수 − 1) × 간격 + 선적 1대 시간(그 배 차 가운데 가장 긴 것)이다.
  4. 선적 중 옮겨 세우기 한 번은 선적 줄을 150초 ÷ 선적 1대 시간 대만큼 쓴다. 예를 들어 B 주차장이면 150 ÷ 420 ≈ 0.36대다.
  5. 사용 불가 칸에 남은 차는 그 칸이 풀린 뒤에야 싣는다. 풀린 시각 + 선적 1대 시간과, 앞 차 + 간격 가운데 늦은 때다. 끝까지 닫혀 있으면 계획 출항 뒤에 실은 것으로 셈해 그 배는 늦고, `out_of_order`로 센다.

### 추천

backend.md: "두 배가 모두 정시인 단계 가운데 `moved` 가 가장 적은 것".

1. `summary.ships`가 있고, 모든 배가 정시인 단계가 있으면 그 가운데 `moved`가 가장 적은 단계를 고른다. 같으면 `load_time_s`가 짧은 단계, 그다음 덜 바꾸는 단계다.
2. 모든 배가 정시인 단계가 없으면 늦는 배가 가장 적은 단계를 고른다. 같으면 `load_time_s`가 짧은 단계다.
3. `ships`가 없으면(M7 예시처럼) 정시 여부를 알 수 없다. 그래서 `load_time_s`가 가장 짧은 단계를 고르고, 같으면 `moved`가 적은 단계다.

`reason`은 한국어 한 문장이다.

## 테스트

```
cd backend/fake-scorer
.venv\Scripts\python -m pytest
```

명세 예시 M3, M4, M7, M8은 **이 브랜치에 복사하지 않고** 테스트할 때 읽어 온다. 찾는 차례는 다음과 같다.

1. 환경변수 `SPEC_EXAMPLES_DIR`의 폴더
2. 작업 폴더의 `docs/specs/examples/` (PR #4가 develop에 합쳐진 뒤)
3. git의 `SPEC_REF`(쉼표로 여럿, 기본 `origin/docs/specs,e84707b`)에서 `git show`

셋 다 없으면 예시를 쓰는 테스트는 건너뛴다. `git fetch origin`을 하면 3번으로 읽힌다.

| 파일 | 보는 것 |
| --- | --- |
| `tests/test_api.py` | `/evaluate`에 네 단계의 M3를 보내 M4와 같은 모양인지(`tests/shape.py`), `/recommend`에 M7을 보내 M8과 같은 모양인지, 400, 토큰 401 |
| `tests/test_moves.py` | 재배치 조건을 따로 만든 검사기로 확인. 입력은 명세 예시, dashboard 예시, 70% 찬 야적장. 단계 규칙, AMR 고장·출고 지연, 추천 흐름, 12,150칸에서 10초 안에 끝나는지. 검사기가 틀린 값을 잡는지도 본다 |
| `tests/test_faults.py` | 지연, 503·500 (항상, 확률, 단계별, 주소별) |
| `tests/test_sync.py` | 계산 서버(PR #10)와 같은 양식: develop의 `docs/dashboard/examples/order_request.json`에 `level`만 붙여 네 단계 모두 200, `exit_wait` null, 칸 구조 판 hash 값과 `LAYOUT_MISMATCH`, 범위 모양과 예전 모양의 `closed_slots`, 범위 모양으로 닫은 구역의 재배치. 선적 시간(로봇 수와 무관, 상한에 따라, 배마다 상한, `load_start_s`), `LARGE` 상한 |

"같은 모양": 예시에 있는 칸(`_note` 제외)이 응답에 모두 있고, 형이 같다. 응답에만 있는 칸은 명세가 "제안"으로 적은 것만 허락한다. 요약 숫자의 `ships`, `amr_work_s`, `amr_distance_m`과 칸 배정의 `vin`이다. `exit_wait_avg_s`, `exit_wait_max_s`는 칸이 있고 `null`이어도 된다(api.md).

`tests/yardgen.py`는 열마다 안쪽부터 채운, 규칙에 맞는 시험용 대기장 상태를 만든다.

## 명세, 문서와 다른 점

| 항목 | 명세 (PR #4, e84707b) | dashboard 문서, Unreal | 가짜 서버 |
| --- | --- | --- | --- |
| 토큰 이름 | 환경변수 `SCORER_TOKEN`, 머리말 `X-Scorer-Token` | `infra/.env.example`도 같다 | 명세대로. 요청서의 "환경변수 X-Scorer-Token"은 머리말 이름으로 읽었다 |
| 칸 이름의 열 자릿수 | 예시가 `C2-14-1`, `B4-12-8`처럼 두 자리로도 쓴다 | backend.md는 "열은 세 자리", Unreal은 `%s-%03d-%d` (`B3-117-5`, `A4-012-3`) | 둘 다 받는다. `from_slot`은 받은 이름 그대로 돌려주고, 새로 고른 칸(`to_slot`, `assignments[].slot`)은 Unreal 모양(세 자리)으로 준다 |
| M4 예시의 `moves` | e84707b는 `B3-117-2 → B5-40-8` 한 건이었다. `docs/specs` 9bd9425부터 앞 차 `B3-117-1`을 먼저 옮기는 두 건이다 | e84707b의 예시는 앞의 `B3-117-1`에 차가 있어 먼저 꺼낼 수 없었다 | 모양만 따른다. 테스트(`test_checker_rejects_spec_example_moves`)는 지금 예시에서 앞 차를 옮기는 건을 빼고, 검사기가 그것을 조건 위반으로 잡는지 본다 |
| dashboard `order_result.json`의 `SMALL` | | `A4-012-3`만 옮기는데, 그 앞(북쪽 통로 쪽)에 `A4-012-4`가 있다 | 앞 차 `A4-012-4`를 먼저 옮기고 `A4-012-3`을 옮긴다 (`moved` 2) |
| 칸 배정 `assignments` | "`vin` 또는 `seq`". M4 예시는 `seq`만 있다 | dashboard 예시는 `vin`만 있다 | 둘 다 넣는다 (`seq`는 알 때만) |
| 요약 숫자 `ships`, `amr_work_s`, `amr_distance_m` | 6.4에서 "제안(재원)". M4 예시에는 없다 | 대시보드 카드와 추천 규칙이 쓴다 | 넣는다. `ships`는 `yard.ships`가 있을 때만 |
| 계산 서버의 오류 본문 | 4절에는 응답 번호만 있고 본문 모양은 없다 | | 3절의 오류 모양 `{"code", "message", "field"}`을 따른다. 401은 `UNAUTHORIZED`, 503은 `BUSY`, 500은 `INTERNAL`인데, 이 세 이름은 명세에 없는 것이다. 양식 오류는 FastAPI 기본값인 422 대신 400으로 답한다 (4절 표에 422가 없다) |
| 단계 값 | `NONE`, `SMALL`, `MEDIUM`, `LARGE` | 같다 | 같다. 예전 명세(2ac2cc5)의 숫자 단계 0~3은 400으로 거절한다 |
| 가짜 응답의 숫자 | | backend.md: "대수에 평균 작업 시간을 곱한 어림값". Unreal 코드에는 아직 가짜 응답이 없다 (`DashSettings.h`의 주석뿐) | 위 "요약 숫자"의 상수로 정했다. Unreal에서 가짜 응답을 만들 때 이 상수에 맞추거나, 여기를 고친다 |
| `LARGE`의 범위 | | backend.md: "같은 주차장 다른 구역의 차를 선적 차례대로". 몇 대인지는 없다 | 먼저 실을 차의 앞을 막은 차로 해석했다. 더 옮기는 대수는 `MEDIUM`에서 옮긴 대수까지다(재원 님 답). `FAKE_LARGE_MAX_EXTRA`로 바꿀 수 있다 |
| A 주차장 일부 열 | | Unreal은 선적 도로 사정으로 A 주차장의 일부 열을 쓰지 않을 수 있다 (`TwinYard.cpp`의 `Lot.bRoad` 조건) | 옮기지 않았다. 모든 열을 쓴다고 본다 |
| M3 예시 | `ZONE_CLOSED`로 `A4`를 닫는다 | | M3 예시에는 A4에 선 차가 없다. 그래서 네 단계의 결과가 같다. 차가 있는 경우는 dashboard 예시와 `tests/yardgen.py`로 확인한다 |
| 시간 예산 | 8절: `SCORER_TIMEOUT_S` 300초와 Unreal의 30초가 맞지 않는다 | | 70% 찬 야적장(약 8,500대, 본문 1.4 MB)에서 한 단계에 약 3초 걸린다. `FAKE_DELAY_S`로 제한 시간을 넘기는 경우를 만들 수 있다 |

## 정할 것

| 항목 | 지금 | 누구와 |
| --- | --- | --- |
| 시간당 선적 대수 상한 | 임시값 300대/시간을 모든 배에 쓴다. 배마다 다른 값은 `FAKE_LOAD_RATE_PER_H`로 줄 수 있다 | 재원 님 측정 대기 |
| 선적 중 옮겨 세우기의 시간 | 한 번에 선적 줄을 150초 ÷ 선적 1대 시간 대만큼 쓴다고 정했다. 로봇 수로 나누지 않게 되면서 새로 정한 것이다 | 재원 |
| 배끼리 선적이 겹치는지 | 앞 배가 끝난 뒤에 다음 배를 싣는다(`load_start_s`가 있으면 그보다 앞서지 않는다) | 재원 |
