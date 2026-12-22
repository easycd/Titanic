package titanic.preview.job.entity;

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
import titanic.preview.common.FailureReason;

/**
 * 작업을 한 번 돌린 기록.
 * 만들 때만 이 클래스로 저장하고, 상태는 AttemptRepository 의 "지금 상태가 무엇일 때만" 바꾸는 UPDATE 로 바꾼다.
 */
@Entity
@Table(name = "attempts")
@Getter
@NoArgsConstructor(access = AccessLevel.PROTECTED)
public class Attempt {

    @Id
    @GeneratedValue(strategy = GenerationType.IDENTITY)
    private Long id;

    @Column(name = "job_id", nullable = false)
    private UUID jobId;

    @Column(name = "attempt_no", nullable = false)
    private int attemptNo;

    @Enumerated(EnumType.STRING)
    @Column(nullable = false)
    private AttemptStatus status;

    @Column(name = "queued_at", nullable = false)
    private Instant queuedAt;

    @Column(name = "started_at")
    private Instant startedAt;

    @Column(name = "finished_at")
    private Instant finishedAt;

    @Enumerated(EnumType.STRING)
    @Column(name = "failure_reason")
    private FailureReason failureReason;

    @JdbcTypeCode(SqlTypes.JSON)
    @Column(name = "result_body")
    private String resultBody;

    @Column(name = "scorer_version")
    private String scorerVersion;

    @Column(name = "scorer_elapsed_ms")
    private Integer scorerElapsedMs;

    /** 줄을 선 새 시도 */
    public Attempt(UUID jobId, int attemptNo, Instant queuedAt) {
        this.jobId = jobId;
        this.attemptNo = attemptNo;
        this.status = AttemptStatus.QUEUED;
        this.queuedAt = queuedAt;
    }
}
