package titanic.preview.job.service;

import java.time.Instant;
import java.util.List;
import lombok.RequiredArgsConstructor;
import lombok.extern.slf4j.Slf4j;
import org.springframework.stereotype.Service;
import titanic.preview.common.FailureReason;
import titanic.preview.job.dto.JobWork;
import titanic.preview.scorer.ScorerClient;
import titanic.preview.scorer.ScorerException;
import titanic.preview.scorer.dto.EvaluateRequest;
import titanic.preview.scorer.dto.EvaluateResult;
import titanic.preview.scorer.dto.RecommendRequest;
import titanic.preview.scorer.dto.RecommendRequest.LevelSummary;
import titanic.preview.scorer.dto.Recommendation;
import io.micrometer.core.instrument.MeterRegistry;
import io.micrometer.core.instrument.Timer;

/** 시도 하나를 처음부터 끝까지 돌린다: 계산 → (마지막이면) 추천 → 저장 */
@Slf4j
@Service
@RequiredArgsConstructor
public class JobProcessor {

    private final JobService jobs;
    private final ScorerClient scorer;
    private final MeterRegistry registry;

    public void process(JobWork work) {
        log.info("계산 시작. order={} job={} level={}", work.getOrderId(), work.getJobId(), work.getLevel());

        EvaluateResult result;
        Timer.Sample sample = Timer.start(registry);
        String outcome = "success";
        try {
            result = scorer.evaluate(
                    new EvaluateRequest(work.getLevel(), work.getBaseS(), work.getYard(), work.getEvents()));
        } catch (ScorerException e) {
            outcome = e.getReason().name();
            if (leaveForRestart(work, e)) {
                return;
            }
            log.warn("계산 실패. order={} job={} level={} reason={} {}",
                    work.getOrderId(), work.getJobId(), work.getLevel(), e.getReason(), e.getMessage());
            jobs.fail(work, e.getReason(), Instant.now());
            return;
        } finally {
            sample.stop(registry.timer("preview.scorer.evaluate",
                    "level", work.getLevel().name(),
                    "outcome", outcome));
        }

        Instant finishedAt = Instant.now();
        List<LevelSummary> summaries = jobs.complete(work, result, finishedAt);
        if (!summaries.isEmpty()) {
            Recommendation recommendation = null;
            try {
                recommendation = scorer.recommend(new RecommendRequest(work.getEvents(), summaries));
            } catch (ScorerException e) {
                if (leaveForRestart(work, e)) {
                    return;
                }
                // 추천이 실패해도 계산 결과는 그대로 저장한다
                log.warn("추천 실패. order={} reason={} {}", work.getOrderId(), e.getReason(), e.getMessage());
            }
            jobs.completeLast(work, result, finishedAt, recommendation);
        }
        log.info("계산 끝. order={} job={} level={}", work.getOrderId(), work.getJobId(), work.getLevel());
    }

    /** 서버가 꺼지는 중이면 RUNNING 으로 남긴다. 다시 켜질 때 INTERRUPTED 로 바뀐다. 갑자기 꺼진 경우와 같은 길이다 */
    private boolean leaveForRestart(JobWork work, ScorerException e) {
        if (e.getReason() != FailureReason.INTERRUPTED) {
            return false;
        }
        log.warn("서버가 꺼져 계산을 중단합니다. order={} job={}", work.getOrderId(), work.getJobId());
        return true;
    }
}
