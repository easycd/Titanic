-- 주문 취소: 끝나지 않은 시도를 CANCELLED 로 바꿀 수 있게 상태 값을 하나 더한다.
-- 부분 색인(ix_attempts_unfinished, uq_attempts_one_unfinished)은 QUEUED 와 RUNNING 만 담으므로 고치지 않는다
ALTER TABLE attempts DROP CONSTRAINT ck_attempts_status;
ALTER TABLE attempts ADD CONSTRAINT ck_attempts_status
    CHECK (status IN ('QUEUED', 'RUNNING', 'DONE', 'FAILED', 'CANCELLED'));
