package titanic.preview.job.controller;

import java.util.UUID;
import lombok.RequiredArgsConstructor;
import org.springframework.http.HttpStatus;
import org.springframework.web.bind.annotation.PathVariable;
import org.springframework.web.bind.annotation.PostMapping;
import org.springframework.web.bind.annotation.RequestMapping;
import org.springframework.web.bind.annotation.ResponseStatus;
import org.springframework.web.bind.annotation.RestController;
import titanic.preview.job.dto.AttemptAccepted;
import titanic.preview.job.service.JobService;

@RestController
@RequestMapping("/api/orders/{order_id}/jobs/{job_id}/attempts")
@RequiredArgsConstructor
public class AttemptController {

    private final JobService jobs;

    /** 실패한 단계를 다시 계산한다. 계산은 일꾼이 하고 여기서는 줄만 세운다 */
    @PostMapping
    @ResponseStatus(HttpStatus.ACCEPTED)
    public AttemptAccepted retry(@PathVariable("order_id") UUID orderId, @PathVariable("job_id") UUID jobId) {
        return jobs.retry(orderId, jobId);
    }
}
