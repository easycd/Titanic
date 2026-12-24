# 계산 서버 클래스 다이어그램

계산 서버(`backend/scorer/`)의 구조를 세 장으로 나눠 그렸다. develop 5cc1a7c 기준이다.

1. 모듈 관계: 요청이 어느 모듈을 거쳐 답이 되는가
2. 요청·응답 모델: 서버와 주고받는 JSON 의 모양 (`app/models.py`)
3. 계산에 쓰는 클래스: 야적장 구조(`Yard`)와 대응안을 만드는 동안의 칸 상태(`_Plan`)

계산 서버는 대부분 함수로 짜여 있다. 그래서 1번 그림에서는 모듈 하나를 상자 하나로 그리고, 상자 안에 주요 함수를 적었다.

## 1. 모듈 관계

```mermaid
classDiagram
    direction LR

    class main {
        <<FastAPI app/main.py>>
        +POST /evaluate()
        +POST /recommend()
        +POST /plan()
        +GET /health()
        -run(req) dict
        -check_token() 미들웨어
        -get_yard() Yard
        -get_plan(plan_ref) list
    }

    class planner {
        <<app/planner.py 대응안 생성>>
        +propose_scored(req, yard) moves, assignments, scored
        +robots(req, yard, moves, default_park) dict
        +score_key(summary, n_moves) tuple
        -assign_arrivals() list
        -dig_order() list
        -traps() list
    }

    class simple_model {
        <<model/simple_model.py 간이 모형>>
        +evaluate(req, plan, moves, assignments) summary, detail
        +revised_plan(plan, events, next_seq, delayed) list
        +planned_off(plan, events, next_seq, delayed) list
        +relocations_in(yard, occ, rank_of) int
        +PARAMS dict
        +RANK dict
    }

    class baseline {
        <<app/baseline.py>>
        +none_result(body, plan, yard, evaluate) tuple
        +clear()
        -KEEP = 16
    }

    class recommend {
        <<app/recommend.py>>
        +recommend(results, events) RecommendResponse
        -_load(r) int
        -_with_base(best, base, lead) str
    }

    class robots {
        <<app/robots.py>>
        +propose(req, moves, default_park, yard, hub_of_lot) dict
    }

    class models {
        <<app/models.py pydantic>>
    }

    main --> planner : 대응안 생성
    main --> simple_model : 평가, 바뀐 생산계획
    main --> baseline : 무대응 결과
    main --> recommend : 단계 추천
    main --> robots : 로봇 배분 (planner 가 안 정할 때)
    main ..> models : 요청 검사, 응답 생성
    planner --> simple_model : 같은 모형으로 후보 채점
    planner --> baseline : 무대응 결과 나눠 씀
    planner --> robots
    baseline ..> simple_model : evaluate 를 받아 부름
    recommend ..> models
```

| 모듈 | 하는 일 |
|---|---|
| `main` | 서버(Spring)가 부르는 HTTP 입구. 토큰 검사, 요청 검사, 칸 구조(layout hash) 확인을 하고 나머지 모듈을 부른다 |
| `planner` | 단계(SMALL, MEDIUM, LARGE)마다 재배치 목록(`moves`)과 입고 칸 배정(`assignments`)을 만든다. 후보를 간이 모형으로 채점해 고른다 |
| `simple_model` | 이벤트와 대응안을 받아 선적 끝 시각, 재배치 수, 배별 결과를 어림한다. Unreal 시뮬레이션보다 빠르게 네 단계를 비교하려고 둔다 |
| `baseline` | 무대응(NONE) 결과를 주문마다 한 번만 계산해 최근 16개를 들고 있는다. 다른 단계가 기준값으로 같이 쓴다 |
| `recommend` | 네 단계 결과를 받아 하나를 고르고 추천 이유 문장을 만든다 |
| `robots` | 대응안이 정하지 않았을 때 주차 조와 재배치 조의 AMR 수를 나눈다 |
| `models` | 주고받는 JSON 모양. 2번 그림 |

### `/evaluate` 한 번의 흐름

1. `main.evaluate`가 칸 구조를 확인하고 `run`을 스레드에서 돌린다.
2. `planner.propose_scored`가 그 단계의 `moves`, `assignments`를 만들고 채점한 결과까지 돌려준다.
3. 채점 결과가 있으면 그대로 쓴다. 없으면 `baseline`으로 무대응 결과를 얻고, `robots`로 배분을 정한 뒤 `simple_model.evaluate`로 다시 평가한다.
4. `EvaluateResponse`로 감싸 돌려준다.

## 2. 요청·응답 모델

```mermaid
classDiagram
    direction TB

    class Level {
        <<enum>>
        NONE
        SMALL
        MEDIUM
        LARGE
    }

    class EvaluateRequest {
        level: Level
        base_s: float
        yard: YardState
        events: list~Event~
    }
    class YardState {
        plan_ref: str
        next_seq: int
        slots: list~SlotState~
        vehicles: list~Vehicle~
        robots: dict
        layout: Layout
        closed_slots: list~ClosedRange~
        ships: list~Ship~
        delayed: list~DelayedCar~
    }
    class Event {
        type: str
        target: str
        targets: list~str~
        amount: float
        count: int
        delay_s: float
        start_s: float
        duration_s: float
        known_s: float
    }
    class SlotState {
        slot: str
        state: empty | reserved | occupied
        vin: str
    }
    class Vehicle {
        vin: str
        seq: int
        region: str
        ship: str
        plan_off_s: float
        state: str
    }
    class Ship {
        ship: str
        departure_s: float
        load_start_s: float
        capacity: int
        loaded: int
    }
    class ClosedRange {
        zone: str
        columns: int, int
        until_s: float
    }
    class DelayedCar {
        seq: int
        off_s: float  늦춰진 출고 시각
    }
    class Layout {
        slots: int
        hash: str
    }

    class EvaluateResponse {
        level: Level
        summary: Summary
        assignments: list~Assignment~
        moves: list~Move~
        robots: dict~RobotSplit~
        scorer_version: str
        elapsed_ms: int
    }
    class Summary {
        load_time_s: int  잰 배 S1
        load_time_all_s: int  모든 배
        relocations: int
        departures: int
        amr_distance_m: int
        blocked: int
        late_moves: int
        not_loaded: int
        ships: list~ShipResult~
    }
    class ShipResult {
        ship: str
        planned_s: int
        expected_s: int
        on_time: bool
        done_s: int
        not_loaded: int
    }
    class Move {
        vin: str
        from_slot: str
        to_slot: str
        order: int
    }
    class Assignment {
        vin: str
        seq: int
        slot: str
    }
    class RobotSplit {
        park: int
        relocate: int
    }

    class RecommendRequest {
        events: list~Event~
        results: list~LevelResult~
    }
    class LevelResult {
        level: Level
        summary: Summary
    }
    class RecommendResponse {
        level: Level
        reason: str
    }

    class PlanRequest {
        plan_ref: str
        next_seq: int
        yard: YardState
        events: list~Event~
    }
    class PlanResponse {
        plan_ref: str
        changed: int
        changes: list~PlanChange~
        scorer_version: str
    }
    class PlanChange {
        seq: int
        vin: str
        factory: str
        ship: str
        plan_off_s: int
        new_plan_off_s: int
        delay_s: int
    }

    EvaluateRequest *-- YardState
    EvaluateRequest *-- "1..*" Event
    EvaluateRequest --> Level
    YardState *-- "*" SlotState
    YardState *-- "*" Vehicle
    YardState *-- "*" Ship
    YardState *-- "*" ClosedRange
    YardState *-- "0..1" Layout
    YardState *-- "*" DelayedCar

    EvaluateResponse *-- Summary
    EvaluateResponse *-- "*" Move
    EvaluateResponse *-- "*" Assignment
    EvaluateResponse *-- "*" RobotSplit
    Summary *-- "*" ShipResult

    RecommendRequest *-- "1..*" LevelResult
    RecommendRequest *-- "*" Event
    LevelResult *-- Summary
    RecommendResponse --> Level

    PlanRequest *-- "0..1" YardState
    PlanRequest *-- "*" Event
    PlanResponse *-- "*" PlanChange
```

- 요청 모델은 모두 `Loose`(모르는 칸을 버리지 않고 받는 pydantic 모델)를 물려받는다. 서버가 칸을 더 보내도 400 이 나지 않는다. 그림에서는 상속선을 생략했다.
- `DelayedCar`는 앞서 적용한 출고 지연으로 늦춰졌고 기준 시각에 아직 공장에 있는 차다(#55). `next_seq` 앞이어도 간이 모형, 대응안 생성, `/plan`이 모두 이 차를 센다.
- 칸 이름과 단위는 [api.md](../../docs/dashboard/api.md)와 같다. 시각은 모두 시뮬레이션 0시부터의 초다.
- `Summary`에는 그림에 없는 칸(`out_of_order`, `moved`, `exit_wait_avg_s`, `exit_wait_max_s`, `amr_work_s`)도 있다. 추천과 화면에 쓰는 칸만 그렸다.

## 3. 계산에 쓰는 클래스

```mermaid
classDiagram
    direction LR

    class Yard {
        <<model/simple_model.py>>
        slot: dict  칸 → 주차장, 구역, 열, 행, 좌표
        order: list  기본 주차 차례
        stacks: dict  줄 → 칸, 안쪽부터
        columns: dict  열 → 칸, 남쪽부터, 통로 끝
        +deeper(slot) list
        +nearer(slot) list
    }

    class Plan["_Plan"] {
        <<app/planner.py>>
        yard: Yard
        closed: set  폐쇄 칸
        occ: dict  칸 → 차
        reserved: set
        pending: set  아직 비울 차가 남은 칸
        no_reuse: set  기준 시각에 찬 칸 + 받을 칸으로 쓴 칸
        moves: list
        +parked(slot) bool
        +fillable(slot) bool
        +destination(lot, avoid, rank, ship) str
        +relocate(slot, to) str
        +move(slot, ship_default) bool
        +blocks(slot, rank) int
    }

    Plan --> Yard : 칸 구조를 읽기만 함
    main ..> Yard : get_yard() 로 한 번만 읽어 둠
```

- `Yard`는 `data/yard_slots.csv`, `data/yard_access.csv`를 읽어 칸 구조를 만든다. 서버가 뜰 때 한 번 읽고 모든 요청이 같이 쓴다.
- `_Plan`은 요청 하나를 처리하는 동안만 있다. 기준 시각의 칸 상태를 복사해 두고, 재배치를 하나 정할 때마다 `occ`와 `moves`를 고친다. 요청 본문과 `Yard`는 고치지 않는다.
- `no_reuse`는 PR #54에서 들어왔다. 기준 시각에 찬 칸과, 이번 목록에서 한 번 받을 칸으로 쓴 칸이다. 이 칸에는 다른 차를 넣지 않아서 Unreal 코어가 재배치 줄을 건너뛰지 않는다.
- `pending`은 아직 비울 차가 남은 칸이다. 이 칸이 든 줄에는 받을 칸을 고르지 않는다(`fillable`, `destination`).
