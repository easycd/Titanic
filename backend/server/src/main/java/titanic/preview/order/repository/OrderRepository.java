package titanic.preview.order.repository;

import java.time.Instant;
import java.util.List;
import java.util.Optional;
import java.util.UUID;
import org.springframework.data.jpa.repository.JpaRepository;
import org.springframework.data.jpa.repository.Modifying;
import org.springframework.data.jpa.repository.Query;
import titanic.preview.order.dto.OrderKey;
import titanic.preview.order.dto.OrderRow;
import titanic.preview.order.entity.Order;

public interface OrderRepository extends JpaRepository<Order, UUID> {

    Optional<OrderKey> findByIdempotencyKey(String idempotencyKey);

    /** 요청 행을 잠근다. 같은 요청의 작업을 끝내거나 다시 줄 세우는 일이 한 번에 하나씩만 되게 하는 자물쇠다. 없으면 null */
    @Query(value = "SELECT id FROM orders WHERE id = :id FOR UPDATE", nativeQuery = true)
    UUID lock(UUID id);

    boolean existsByIdAndActualLevelIsNotNull(UUID id);

    /** 이미 추천이 있으면 덮어쓰지 않는다 */
    @Modifying
    @Query(value = """
            UPDATE orders SET recommended_level = :level, recommendation_reason = :reason
            WHERE id = :id AND recommended_level IS NULL
            """, nativeQuery = true)
    int saveRecommendation(UUID id, String level, String reason);

    /**
     * 실제값이 아직 없을 때만 저장한다. 확인과 저장이 한 문장이라 그 사이에 다른 요청이 끼어들 수 없다.
     * 동시에 오면 나중 것은 행 잠금을 기다렸다가, 먼저 커밋된 값으로 조건을 다시 보고 0행을 바꾼다.
     */
    @Modifying
    @Query(value = """
            UPDATE orders
            SET actual_level = :level, actual_summary = CAST(:summary AS jsonb), actual_received_at = :receivedAt
            WHERE id = :id AND actual_level IS NULL
            """, nativeQuery = true)
    int saveActual(UUID id, String level, String summary, Instant receivedAt);

    /**
     * 요청, 작업 넷, 작업마다 마지막 시도를 한 질의로 읽는다.
     * 1초마다 불리므로 작업 수만큼 질의가 늘지 않게 하고(N+1), request_body 는 읽지 않는다.
     * 질의가 하나라서 "모두 DONE 인데 추천은 저장되기 전"처럼 어긋난 순간도 보이지 않는다.
     */
    @Query(value = """
            SELECT DISTINCT ON (j.id)
                   o.id AS order_id, o.base_s AS base_s,
                   o.recommended_level AS recommended_level, o.recommendation_reason AS recommendation_reason,
                   o.actual_level AS actual_level, CAST(o.actual_summary AS text) AS actual_summary,
                   j.id AS job_id, j.level AS level, a.status AS status, a.failure_reason AS failure_reason,
                   CAST(a.result_body -> 'summary' AS text) AS summary,
                   CAST(a.result_body -> 'assignments' AS text) AS assignments,
                   CAST(a.result_body -> 'moves' AS text) AS moves,
                   CAST(a.result_body -> 'robots' AS text) AS robots
            FROM orders o
            JOIN jobs j ON j.order_id = o.id
            JOIN attempts a ON a.job_id = j.id
            WHERE o.id = :id
            ORDER BY j.id, a.attempt_no DESC
            """, nativeQuery = true)
    List<OrderRow> findRows(UUID id);
}
