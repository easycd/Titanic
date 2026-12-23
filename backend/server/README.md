# backend/server

미리 보기 서버 (Spring Boot)가 들어갈 자리다. 비교 요청 (주문)을 받아 대응안마다 작업을 만들고, 계산 프로그램을 불러 결과를 저장한다.

규칙과 설계 결정은 `.claude/CLAUDE.md` 에 있다 (저장소에 올라가지 않는 파일). 이 문서는 만드는 순서와 확인 방법을 적는다.

## 프로젝트 만들기

IntelliJ 의 새 프로젝트 > Spring Boot (또는 start.spring.io) 로 만든다. **만들어진 내용이 이 폴더 (`backend/server/`) 바로 아래에 오게 한다.**
`backend/server/build.gradle` 처럼 되어야 하고, `backend/server/server/...` 처럼 한 겹 더 들어가면 안 된다.

| 항목            | 값                                                                                               |
|-----------------|--------------------------------------------------------------------------------------------------|
| 언어            | Java 21 (JDK 21 로 실행한다.)                                                                    |
| Spring Boot     | 4.1.3 (목록에 4.1.2가 없어 가장 가까운 것)                                                       |
| 빌드 도구       | Gradle (Groovy), 래퍼 포함                                                                       |
| Group           | `titanic`                                                                                        |
| Artifact / Name | `preview-server`                                                                                 |
| Package name    | `titanic.preview`                                                                                |
| Packaging       | Jar                                                                                              |

넣을 의존성 (화면에 보이는 이름):

| 의존성               | 쓰는 곳                                                                         |
|----------------------|---------------------------------------------------------------------------------|
| Spring Web           | HTTP 요청 받기                                                                  |
| Spring Data JPA      | 엔티티와 리포지토리                                                                    |
| PostgreSQL Driver    | DB 접속                                                                         |
| Flyway Migration     | 표 만들기                                                                       |
| Validation           | 입력값 검증                                                                     |
| Spring Boot Actuator | 서버 상태 확인 주소 (`/actuator/health`). 컨테이너가 살아 있는지 볼 때 쓴다     |
| Testcontainers       | 테스트할 때 진짜 PostgreSQL 을 띄운다. DB 가 필요한 테스트는 모두 이것으로 한다 |

넣지 않는 것: Spring Security. 의존성 표에 Lombok 줄 추가

## 만든 뒤 놓을 것

```
backend/server/
├─ build.gradle, settings.gradle, gradlew, gradlew.bat, gradle/   만들기 도구가 넣어 준다
├─ .dockerignore                                이미 있다
├─ Dockerfile                                   직접 쓴다 (2단계)
└─ src/
   ├─ main/java/titanic/preview/
   │  ├─ ServerApplication.java                  만들기 도구가 넣어 준다
   │  ├─ order/                                  주문: controller, service, repository, dto
   │  ├─ job/                                    작업: 실행, 상태 바꾸기, 재시작 처리
   │  ├─ scorer/                                 계산 프로그램을 부르는 쪽 (인터페이스 + 구현)
   │  └─ common/                                 전역 예외 처리, 공통 오류 응답
   ├─ main/resources/
   │  ├─ application.yaml                        아래 "설정" 참고
   │  └─ db/migration/V1__init.sql               표 정의 (Flyway). 반영한 뒤에는 고치지 않고 V2 를 만든다
   └─ test/java/titanic/preview/
```

꾸러미는 기능 (order, job, scorer)으로 먼저 나누고 그 안에 계층 (controller, service, repository, dto)을 둔다. OnTrack 과 같은 방식이다
(`auth/controller`, `auth/service` ...). 필요 없는 폴더는 만들지 않는다.

## 주소 (초안)

확정한 형식은 `docs/interfaces.md` 에 적는다. 아래는 시작점이다.

| 방법과 주소                                        | 하는 일                                                  | 응답                                                                  |
|----------------------------------------------------|----------------------------------------------------------|-----------------------------------------------------------------------|
| `POST /api/orders`                                 | 주문을 받고 대응안마다 작업을 QUEUED 로 만든다           | 202 + 주문 번호. 입력이 잘못되면 400, 기다리는 작업이 너무 많으면 429 |
| `GET /api/orders/{orderId}`                        | 주문과 그 작업들의 상태, 끝난 작업의 결과                | 200. 없으면 404                                                       |
| `GET /api/orders/{orderId}/jobs`                   | 작업 목록(시도 번호, 상태, 실패 사유, 걸린 시간)         | 200                                                                   |
| `POST /api/orders/{orderId}/jobs/{jobId}/attempts` | 실패한 작업을 다시 돌린다. 기존 행은 두고 새 시도를 만든다 | 202 + 작업 번호, 시도 번호, 상태. 없으면 404, 실패한 작업이 아니거나 실제값이 있으면 409, 줄이 차면 429 |
| `POST /api/orders/{orderId}/actual`                | 고른 단계와 Unreal 이 잰 실제값을 한 번만 기록한다       | 200, 빈 본문. 틀리면 400, 없으면 404, 이미 있으면 409                 |
| `POST /api/orders/{orderId}/cancel` | 남은 작업을 CANCELLED 로 바꾼다. 돌던 계산은 끊지 않고 결과만 버린다 | 200 + 요청 상태. 여러 번 보내도 같다. 없으면 404 |

`POST /api/orders` 에는 `Idempotency-Key` 헤더가 꼭 있어야 한다. 없으면 400 이다. 같은 키가 이미 있으면 본문이 같을 때는 처음의 202 와 같은 답을 주고, 다를 때는 409 다.

## 만들면서 정한 것 (TTN-26)

- **요청의 상태:** 저장하지 않고 작업들에서 계산한다. 하나라도 안 끝났으면 `RUNNING`, 모두 끝났으면 실패가 섞여도 `DONE`.
- **추천:** 넷이 모두 성공했을 때만 부른다. 마지막 작업은 추천까지 받은 뒤 `DONE` 과 추천을 한 트랜잭션으로 저장한다. Unreal 이 `DONE` 을 보면 조회를 멈추기 때문이다.
- **"내가 마지막인가":** 작업을 끝내는 트랜잭션은 먼저 `orders` 행을 `FOR UPDATE` 로 잠그고, 그다음 문장으로 나머지 작업의 상태를 읽는다.
- **서버는 한 대다.** 켜질 때 `RUNNING` 인 시도를 모두 `INTERRUPTED` 로 바꾸므로, 여러 대로 늘리려면 누가 가져간 시도인지 적는 칸이 먼저 필요하다.
- **429** 에는 `Retry-After: 5` 를 붙인다.
- **계산 서버의 오류 본문에 있는 `code`** 는 표에 저장하지 않고 로그에만 남긴다.

## 만들면서 정한 것 (TTN-31, 실제값)

- **한 번만 저장한다.** `UPDATE ... WHERE actual_level IS NULL` 한 문장으로 확인과 저장을 같이 한다. 바뀐 행이 0이면 요청이 없는지(404), 이미 있는지(409)를 나눠 답한다. 같은 값이 다시 와도 409 다.
- **작업의 상태를 보지 않는다.** 아직 돌고 있거나 고른 단계가 `FAILED` 여도 받는다. Unreal 이 직접 잰 값이고, Unreal 은 다시 보내지 않아서 거절하면 값을 잃는다.
- **200 의 본문은 비운다.** 저장한 뒤 다시 읽다가 실패하면, 저장됐는데도 오류로 답하게 되기 때문이다.
- `summary` 의 여덟 칸은 0 이상의 숫자여야 한다. 빠졌거나 `null` 이면 `MISSING_FIELD`, 그 밖에 틀리면 `INVALID_FIELD`. 제안 칸(`ships`, `amr_work_s`, `amr_distance_m`)은 검사하지 않고 그대로 저장한다.

## 만들면서 정한 것 (TTN-29, 다시 계산과 500)

- **`FAILED` 인 작업만 다시 돌린다.** 아직 안 끝났거나 이미 `DONE` 이면 409. 취소된 요청은 실패한 작업도 409 다. 실제값이 기록된 요청도 409 다. 받으면 실제값을 기록한 뒤에 예상치와 추천이 바뀐다.
- **잠그는 순서는 늘 요청 행 → 시도 행이다.** 작업을 끝내는 트랜잭션과 같다. 요청 행을 잠근 뒤에 마지막 시도를 읽으므로, 일꾼이 `FAILED` 로 바꾸는 중이면 그 커밋을 기다렸다가 읽는다.
- **안전망:** `V2` 의 유일 색인 `uq_attempts_one_unfinished` 가 작업마다 끝나지 않은 시도를 하나로 막는다. 여기에 걸리면 500 이 아니라 409 다.
- **429 기준은 접수와 같다.** 새로 넣을 것까지 더해 `JOB_QUEUE_MAX` 를 넘으면 거절한다.
- **예상하지 못한 오류는 500 `INTERNAL`.** 예외의 내용은 본문에 넣지 않고 로그에 방식, 주소, 스택과 함께 `ERROR` 로 남긴다.
- **Spring 이 4xx 로 답하는 오류**는 번호를 그대로 두고 본문만 바꾼다. 404 는 `NOT_FOUND`, 나머지(405, 406, 415 등)는 `INVALID_FIELD`. 깨진 multipart 와 읽지 못한 본문은 400 `INVALID_FIELD`.
- **오류는 `Accept` 와 관계없이 늘 JSON 이다.** 답을 보내는 중에 상대가 연결을 끊은 것은 서버 오류가 아니므로 `INFO` 로만 남긴다.
- **우리 모양이 아닌 400:** Tomcat 이 먼저 거절하는 요청(깨진 주소, 너무 긴 머리말)은 HTML 로, 적힌 길이보다 짧게 끊긴 본문은 Spring 기본 본문으로 나간다.
- **알려진 문제 (TTN-27):** 본문에 `\u0000` 이 있으면 DB 가 거절해 400 이 아니라 500 이 난다.

## 표 (생각할 것)

`V1__init.sql` 은 직접 쓴다. 쓰기 전에 아래 질문에 답해 본다.

- 주문과 작업을 잇는 열은 무엇인가. 작업을 "주문 번호 + 대응안 번호 + 시도 번호"로 하나만 있게 하려면 어떤 제약이 필요한가.
- 요청 키가 같은 주문이 두 개 생기지 않게 하려면 어떤 제약이 필요한가. 키가 없는 주문은 어떻게 되는가.
- 작업의 시각은 몇 개가 필요한가 (만든 시각, 시작한 시각, 끝난 시각). 모두 `timestamptz` 로 둔다.
- 상태와 실패 사유에 정해진 값만 들어가게 하려면 어떻게 하는가.
- 결과 (계산 프로그램이 돌려준 것)는 어떤 형식으로 저장하는가. 계산 프로그램의 버전은 어디에 적는가.
- "QUEUED 인 작업 중 가장 오래된 것"과 "RUNNING 인 작업 전부"를 자주 찾게 된다. 어떤 색인이 필요한가.

## 설정

DB 주소와 비밀번호는 코드에 적지 않고 환경 변수로 받는다. 값이 없으면 `:` 뒤의 기본값을 쓴다. IntelliJ 에서 바로 실행할 때는 기본값 (localhost)으로, 컨테이너에서는 compose 가 넣어
주는 값으로 돈다.

아래는 뼈대다. 속성 이름은 쓰기 전에 Spring Boot 4.1 문서에서 한 번 확인한다.

```yaml
spring:
  datasource:
    url: jdbc:postgresql://${DB_HOST:localhost}:${DB_PORT:5432}/${POSTGRES_DB:titanic}
    username: ${POSTGRES_USER:titanic}
    password: ${POSTGRES_PASSWORD:}
    hikari:
      # 커넥션을 이만큼 기다려도 못 받으면 예외. 기본 30초는 길다
      connection-timeout: 5000
  lifecycle:
    # 끌 때 돌던 요청을 이만큼 기다린다
    timeout-per-shutdown-phase: 30s
server:
  port: 8080
  shutdown: graceful
management:
  endpoints:
    web:
      exposure:
        include: health

preview:
  job:
    max-concurrency: ${JOB_MAX_CONCURRENCY:2}
    queue-max: ${JOB_QUEUE_MAX:100}
  scorer:
    url: ${SCORER_URL:http://localhost:8000}
    timeout-seconds: ${SCORER_TIMEOUT_S:10}
    token: ${SCORER_TOKEN:}
```

환경 변수 이름은 `infra/.env.example` 과 맞춘 것이다. 세 가지를 구분한다.

- `DB_HOST`, `DB_PORT`, `SCORER_URL` 은 `.env` 에 없다. 서버가 **컨테이너 안에서** 쓰는 값이라 compose 파일이 서버 컨테이너에 직접 넣는다 (DB 는 서비스 이름과
  5432).
- `DB_HOST_PORT`, `SERVER_PORT` 는 `.env` 에 있다. **노트북 쪽에서** 여는 포트이고, compose 의 포트 연결에만 쓴다. 서버 코드는 이 값을 읽지 않는다.
- IntelliJ 에서 실행하면서 `DB_HOST_PORT` 를 5432 가 아닌 값으로 바꿨다면, 실행 설정의 환경 변수에 `DB_PORT` 를 같은 값으로 넣는다.

### 직접 넣을 시간 초과 (OnTrack #32 에서 배운 것)

위 뼈대에는 커넥션 대기 시간만 있다. 아래 둘은 직접 정해서 넣고, 일부러 멈춰서 동작을 확인한다.

- **DB 가 응답 없이 멈췄을 때 끊는 시간.** 드라이버의 소켓 읽기 시간 초과나 쿼리 시간 초과 중 무엇을 쓸지 정한다. 가장 오래 걸리는 정상 쿼리보다 길어야 한다.
- **계산 프로그램 호출의 연결 시간과 읽기 시간.** 읽기 시간은 `SCORER_TIMEOUT_S` 다. 연결 시간은 그보다 훨씬 짧게 둔다.

## 확인

뼈대를 만든 날:

- IntelliJ 에서 실행했을 때 DB 가 떠 있으면 Flyway 가 돌고 `http://localhost:8080/actuator/health` 가 `UP` 을 돌려준다.
- DB 가 꺼져 있으면 서버가 뜨다가 멈춘다. 어떤 오류가 나는지 한 번 봐 둔다.
- `.\gradlew.bat test` 가 통과한다.

기능을 만든 뒤 (하나씩 해 보고 결과를 적는다):

| 일부러 만드는 상황                                     | 기대하는 결과                                                             |
|--------------------------------------------------------|---------------------------------------------------------------------------|
| 같은 `Idempotency-Key` 로 주문을 두 번 보낸다          | 주문이 하나만 생긴다                                                      |
| 계산 프로그램을 끄고 주문한다                          | 작업이 FAILED + `SCORER_UNREACHABLE`                                      |
| 계산이 `SCORER_TIMEOUT_S` 보다 오래 걸리게 한다        | 작업이 FAILED + `TIMEOUT`, 다른 작업은 계속 돈다                          |
| 작업이 도는 중에 서버를 끈다                           | 다시 뜬 뒤 그 작업이 FAILED + `INTERRUPTED`, QUEUED 였던 작업은 다시 돈다 |
| 작업이 도는 중에 DB 를 멈춘다(`docker pause`)          | 정한 시간 안에 예외가 나고, DB 가 돌아오면 사람 손 없이 다시 동작한다     |
| `JOB_MAX_CONCURRENCY` 보다 많은 작업을 한꺼번에 넣는다 | 상한까지만 RUNNING, 나머지는 QUEUED 로 기다린다                           |
| 끝난 작업을 다시 돌린다                                | 기존 행은 그대로이고 시도 번호가 하나 큰 새 행이 생긴다                   |
