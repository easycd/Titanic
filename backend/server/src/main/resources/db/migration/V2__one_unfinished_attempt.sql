-- 작업마다 끝나지 않은 시도는 하나만 둔다.
-- 서버는 요청 행을 잠그고 새 시도를 넣으므로 평소에는 걸리지 않는다. 잠그지 않는 코드가 생겨도 DB 가 막는 안전망이다
CREATE UNIQUE INDEX uq_attempts_one_unfinished
    ON attempts (job_id)
    WHERE status IN ('QUEUED', 'RUNNING');
