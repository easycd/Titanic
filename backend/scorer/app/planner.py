"""대응안 생성 (C-01, 연창) 이 들어갈 자리.

계산 서버는 단계마다 이 함수로 재배치 목록을 받고, 간이 모형(model/simple_model.py, C-02)으로 그 결과를 어림한다.
연창이 알고리즘을 넣을 때 아래 약속만 지키면 main.py 와 간이 모형은 고치지 않아도 된다.

    propose(req, yard) -> (moves, assignments)

- req: M3 를 dict 로 푼 것 (base_s, level, yard, events). 값이 없는 칸은 빠져 있다
- yard: simple_model.Yard. 칸마다 lot, zone, column, x, y, rows(통로에서 지나야 하는 칸 수), stack(줄)과
        yard.order(기본 채움 차례), yard.deeper(칸), yard.nearer(칸) 를 쓸 수 있다
- moves: [{"vin", "from_slot", "to_slot", "order"}]  이미 서 있는 차를 옮긴다 (명세 6.3)
- assignments: [{"vin" 또는 "seq", "slot"}]          아직 주차하지 않은 차가 설 칸 (명세 6.3)
- 지켜야 할 조건은 docs/dashboard/api.md, backend.md 의 "재배치의 조건". 어긴 항목은 간이 모형이 blocked 로 센다
- NONE 은 빈 목록이다

지금은 연창의 알고리즘이 들어오기 전이라 모든 단계가 빈 목록을 돌려준다. 그래서 네 단계의 숫자가 같다.
"""


def propose(req: dict, yard) -> tuple[list[dict], list[dict]]:
    if req.get("level") == "NONE":
        return [], []
    # TODO(연창): SMALL, MEDIUM, LARGE 의 재배치 목록
    return [], []
