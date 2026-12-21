package titanic.preview.order.dto;

import com.fasterxml.jackson.annotation.JsonProperty;
import java.util.Comparator;
import java.util.List;
import java.util.UUID;
import titanic.preview.common.Level;
import titanic.preview.job.entity.AttemptStatus;
import titanic.preview.job.entity.Job;

/** M2 접수 응답. 같은 요청이 다시 와도 처음과 똑같이 주려고 status 는 늘 QUEUED 다 */
public record OrderAccepted(
        @JsonProperty("order_id") UUID orderId,
        AttemptStatus status,
        List<AcceptedJob> jobs) {

    public record AcceptedJob(@JsonProperty("job_id") UUID jobId, Level level) {
    }

    public static OrderAccepted of(UUID orderId, List<Job> jobs) {
        return new OrderAccepted(orderId, AttemptStatus.QUEUED, jobs.stream()
                .sorted(Comparator.comparing(Job::getLevel))
                .map(job -> new AcceptedJob(job.getId(), job.getLevel()))
                .toList());
    }
}
