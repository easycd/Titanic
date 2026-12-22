package titanic.preview.job.dto;

import com.fasterxml.jackson.annotation.JsonProperty;
import java.util.UUID;
import titanic.preview.job.entity.Attempt;
import titanic.preview.job.entity.AttemptStatus;

/** 다시 계산을 받았다는 응답 (명세 3절) */
public record AttemptAccepted(
        @JsonProperty("job_id") UUID jobId,
        @JsonProperty("attempt_no") int attemptNo,
        AttemptStatus status) {

    public static AttemptAccepted of(Attempt attempt) {
        return new AttemptAccepted(attempt.getJobId(), attempt.getAttemptNo(), attempt.getStatus());
    }
}
