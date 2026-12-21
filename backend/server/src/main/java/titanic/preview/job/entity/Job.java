package titanic.preview.job.entity;

import jakarta.persistence.Column;
import jakarta.persistence.Entity;
import jakarta.persistence.EnumType;
import jakarta.persistence.Enumerated;
import jakarta.persistence.GeneratedValue;
import jakarta.persistence.GenerationType;
import jakarta.persistence.Id;
import jakarta.persistence.Table;
import java.util.UUID;
import lombok.AccessLevel;
import lombok.Getter;
import lombok.NoArgsConstructor;
import titanic.preview.common.Level;

/** 단계 하나의 계산. 작업의 상태는 attempt_no 가 가장 큰 시도를 따른다 */
@Entity
@Table(name = "jobs")
@Getter
@NoArgsConstructor(access = AccessLevel.PROTECTED)
public class Job {

    @Id
    @GeneratedValue(strategy = GenerationType.UUID)
    private UUID id;

    // 객체 연관(@ManyToOne) 대신 번호만 둔다. 모르는 사이에 질의가 더 나가는 일(N+1)이 생길 수 없다
    @Column(name = "order_id", nullable = false)
    private UUID orderId;

    @Enumerated(EnumType.STRING)
    @Column(nullable = false)
    private Level level;

    public Job(UUID orderId, Level level) {
        this.orderId = orderId;
        this.level = level;
    }
}
