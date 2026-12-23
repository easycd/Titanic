package titanic.preview.job.repository;

import java.time.Instant;
import java.util.List;
import java.util.Optional;
import java.util.UUID;
import org.springframework.data.jpa.repository.JpaRepository;
import org.springframework.data.jpa.repository.Modifying;
import org.springframework.data.jpa.repository.Query;
import titanic.preview.job.dto.JobWork;
import titanic.preview.job.dto.LastAttempt;
import titanic.preview.job.entity.Attempt;

/**
 * 상태 값('QUEUED' 등)은 변수로 넘기지 않고 질의에 직접 적는다.
 * 변수로 넘기면 DB 가 부분 색인(ix_attempts_unfinished)을 쓸 수 있는지 알지 못해 표 전체를 읽을 수 있다.
 */
public interface AttemptRepository extends JpaRepository<Attempt, Long> {

    @Query(value = "SELECT count(*) FROM attempts WHERE status = 'QUEUED'", nativeQuery = true)
    long countQueued();

    /**
     * 가장 오래 기다린 시도를 잠그고 번호를 돌려준다.
     * SKIP LOCKED: 다른 일꾼이 잠근 행은 기다리지 않고 건너뛴다. 그래서 같은 시도를 둘이 가져가지 않는다.
     */
    @Query(value = """
            SELECT id FROM attempts
            WHERE status = 'QUEUED'
            ORDER BY queued_at, id
            LIMIT 1
            FOR UPDATE SKIP LOCKED
            """, nativeQuery = true)
    Optional<Long> lockOldestQueued();

    @Modifying
    @Query(value = """
            UPDATE attempts SET status = 'RUNNING', started_at = :now
            WHERE id = :id AND status = 'QUEUED'
            """, nativeQuery = true)
    int markRunning(Long id, Instant now);

    @Query(value = """
            SELECT a.id AS attempt_id, j.id AS job_id, j.order_id AS order_id, j.level AS level, o.base_s AS base_s,
                   CAST(o.request_body -> 'yard' AS text) AS yard,
                   CAST(o.request_body -> 'events' AS text) AS events
            FROM attempts a
            JOIN jobs j ON j.id = a.job_id
            JOIN orders o ON o.id = j.order_id
            WHERE a.id = :id
            """, nativeQuery = true)
    JobWork findWork(Long id);

    /** 한 요청의 작업마다 마지막 시도 (attempt_no 가 가장 큰 것) */
    @Query(value = """
            SELECT DISTINCT ON (j.id) j.id AS job_id, j.level AS level, a.attempt_no AS attempt_no, a.status AS status,
                   CAST(a.result_body -> 'summary' AS text) AS summary
            FROM jobs j
            JOIN attempts a ON a.job_id = j.id
            WHERE j.order_id = :orderId
            ORDER BY j.id, a.attempt_no DESC
            """, nativeQuery = true)
    List<LastAttempt> findLastAttempts(UUID orderId);

    /** RUNNING 일 때만 바꾼다. 바뀐 행이 0이면 이미 끝난 것으로 처리된 시도다 */
    @Modifying
    @Query(value = """
            UPDATE attempts
            SET status = 'DONE', finished_at = :finishedAt, result_body = CAST(:resultBody AS jsonb),
                scorer_version = :scorerVersion, scorer_elapsed_ms = :scorerElapsedMs
            WHERE id = :id AND status = 'RUNNING'
            """, nativeQuery = true)
    int markDone(Long id, Instant finishedAt, String resultBody, String scorerVersion, Integer scorerElapsedMs);

    @Modifying
    @Query(value = """
            UPDATE attempts SET status = 'FAILED', finished_at = :finishedAt, failure_reason = :reason
            WHERE id = :id AND status = 'RUNNING'
            """, nativeQuery = true)
    int markFailed(Long id, Instant finishedAt, String reason);

    /** 한 요청의 끝나지 않은 시도를 취소한다. 일꾼이 꺼내는 중인 행은 그 커밋을 기다렸다가 RUNNING 인 채로 취소한다 */
    @Modifying
    @Query(value = """
            UPDATE attempts SET status = 'CANCELLED', finished_at = :now
            WHERE job_id IN (SELECT id FROM jobs WHERE order_id = :orderId) AND status IN ('QUEUED', 'RUNNING')
            """, nativeQuery = true)
    int cancelUnfinished(UUID orderId, Instant now);

    @Modifying
    @Query(value = """
            UPDATE attempts SET status = 'FAILED', finished_at = :now, failure_reason = 'INTERRUPTED'
            WHERE status = 'RUNNING'
            """, nativeQuery = true)
    int interruptAllRunning(Instant now);

    /** 시작한 지 오래된 RUNNING 을 INTERRUPTED 로 바꾼다. 일꾼이 저장하다 DB 오류로 놓친 시도를 정리한다 */
    @Modifying
    @Query(value = """
            UPDATE attempts SET status = 'FAILED', finished_at = :now, failure_reason = 'INTERRUPTED'
            WHERE status = 'RUNNING' AND started_at < :startedBefore
            """, nativeQuery = true)
    int interruptStaleRunning(Instant now, Instant startedBefore);
}
