package titanic.preview.order.entity;

import jakarta.persistence.Column;
import jakarta.persistence.Entity;
import jakarta.persistence.EnumType;
import jakarta.persistence.Enumerated;
import jakarta.persistence.GeneratedValue;
import jakarta.persistence.GenerationType;
import jakarta.persistence.Id;
import jakarta.persistence.Table;
import java.time.Instant;
import java.util.UUID;
import lombok.AccessLevel;
import lombok.Getter;
import lombok.NoArgsConstructor;
import org.hibernate.annotations.JdbcTypeCode;
import org.hibernate.type.SqlTypes;
import titanic.preview.common.Level;

/** 비교 요청 한 건. 요청의 상태는 저장하지 않고 조회할 때 작업들에서 계산한다 */
@Entity
@Table(name = "orders")
@Getter
@NoArgsConstructor(access = AccessLevel.PROTECTED)
public class Order {

    // 번호를 직접 넣지 않고 만들게 둔다. 직접 넣으면 save() 가 새 행인지 몰라 SELECT 를 한 번 더 한다
    @Id
    @GeneratedValue(strategy = GenerationType.UUID)
    private UUID id;

    @Column(name = "idempotency_key", nullable = false)
    private String idempotencyKey;

    @Column(name = "request_hash", nullable = false)
    private String requestHash;

    @Column(name = "base_s", nullable = false)
    private int baseS;

    // JSON 글자를 그대로 jsonb 에 넣는다. 서버는 yard 안을 들여다보지 않으므로 클래스로 풀지 않는다
    @JdbcTypeCode(SqlTypes.JSON)
    @Column(name = "request_body", nullable = false)
    private String requestBody;

    @Column(name = "received_at", nullable = false)
    private Instant receivedAt;

    @Enumerated(EnumType.STRING)
    @Column(name = "recommended_level")
    private Level recommendedLevel;

    @Column(name = "recommendation_reason")
    private String recommendationReason;

    // 실제값 (M6). 엔티티로 바꾸지 않고 OrderRepository.saveActual 로만 채운다
    @Enumerated(EnumType.STRING)
    @Column(name = "actual_level")
    private Level actualLevel;

    @JdbcTypeCode(SqlTypes.JSON)
    @Column(name = "actual_summary")
    private String actualSummary;

    @Column(name = "actual_received_at")
    private Instant actualReceivedAt;

    public Order(String idempotencyKey, String requestHash, int baseS, String requestBody, Instant receivedAt) {
        this.idempotencyKey = idempotencyKey;
        this.requestHash = requestHash;
        this.baseS = baseS;
        this.requestBody = requestBody;
        this.receivedAt = receivedAt;
    }
}
