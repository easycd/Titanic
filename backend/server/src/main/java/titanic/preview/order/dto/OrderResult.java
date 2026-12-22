package titanic.preview.order.dto;

import com.fasterxml.jackson.annotation.JsonInclude;
import com.fasterxml.jackson.annotation.JsonProperty;
import com.fasterxml.jackson.annotation.JsonRawValue;
import java.util.Comparator;
import java.util.List;
import java.util.UUID;
import titanic.preview.common.FailureReason;
import titanic.preview.common.Level;
import titanic.preview.job.entity.AttemptStatus;
import titanic.preview.scorer.dto.Recommendation;

/** M5 결과 조회 응답. recommendation 과 actual 은 없으면 null 로 나간다 */
public record OrderResult(
        @JsonProperty("order_id") UUID orderId,
        @JsonProperty("base_s") int baseS,
        AttemptStatus status,
        List<JobResult> jobs,
        Recommendation recommendation,
        Actual actual) {

    /** M6 으로 받은 실제값. summary 는 저장된 JSON 글자를 그대로 내보낸다 */
    public record Actual(Level level, @JsonRawValue String summary) {
    }

    /** DONE 이면 summary, assignments, moves, robots 가, FAILED 면 failure_reason 이 있다. 없는 칸은 빼고 보낸다 */
    @JsonInclude(JsonInclude.Include.NON_NULL)
    public record JobResult(
            @JsonProperty("job_id") UUID jobId,
            Level level,
            AttemptStatus status,
            @JsonRawValue String summary,
            @JsonRawValue String assignments,
            @JsonRawValue String moves,
            @JsonRawValue String robots,
            @JsonProperty("failure_reason") FailureReason failureReason) {
    }

    /** rows 는 비어 있지 않다 */
    public static OrderResult of(List<OrderRow> rows) {
        OrderRow order = rows.getFirst();
        List<JobResult> jobs = rows.stream()
                .sorted(Comparator.comparing(OrderRow::getLevel))
                .map(row -> new JobResult(row.getJobId(), row.getLevel(), row.getStatus(),
                        row.getSummary(), row.getAssignments(), row.getMoves(), row.getRobots(), row.getFailureReason()))
                .toList();
        Recommendation recommendation = order.getRecommendedLevel() == null ? null
                : new Recommendation(order.getRecommendedLevel(), order.getRecommendationReason());
        Actual actual = order.getActualLevel() == null ? null
                : new Actual(order.getActualLevel(), order.getActualSummary());
        return new OrderResult(order.getOrderId(), order.getBaseS(), statusOf(jobs), jobs, recommendation, actual);
    }

    /** 하나라도 안 끝났으면 RUNNING, 모두 끝났으면 실패가 섞여도 DONE. 실패가 섞인 경우는 명세에 아직 없다 */
    private static AttemptStatus statusOf(List<JobResult> jobs) {
        boolean unfinished = jobs.stream().anyMatch(
                job -> job.status() == AttemptStatus.QUEUED || job.status() == AttemptStatus.RUNNING);
        return unfinished ? AttemptStatus.RUNNING : AttemptStatus.DONE;
    }
}
