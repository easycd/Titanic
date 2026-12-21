package titanic.preview.job.service;

import java.time.Instant;
import java.util.ArrayList;
import java.util.Comparator;
import java.util.List;
import java.util.Optional;
import lombok.RequiredArgsConstructor;
import lombok.extern.slf4j.Slf4j;
import org.springframework.stereotype.Service;
import org.springframework.transaction.annotation.Transactional;
import titanic.preview.common.FailureReason;
import titanic.preview.job.dto.JobWork;
import titanic.preview.job.dto.LastAttempt;
import titanic.preview.job.entity.AttemptStatus;
import titanic.preview.job.repository.AttemptRepository;
import titanic.preview.order.repository.OrderRepository;
import titanic.preview.scorer.dto.EvaluateResult;
import titanic.preview.scorer.dto.RecommendRequest.LevelSummary;
import titanic.preview.scorer.dto.Recommendation;

/**
 * 시도의 상태를 바꾸는 트랜잭션들. 메서드 하나가 트랜잭션 하나다.
 * 계산 서버는 여기서 부르지 않는다. 계산을 기다리는 동안 DB 연결과 잠금을 쥐고 있지 않기 위해서다.
 */
@Slf4j
@Service
@RequiredArgsConstructor
public class JobService {

    private final AttemptRepository attempts;
    private final OrderRepository orders;

    /** 가장 오래 기다린 시도를 RUNNING 으로 바꾸고 가져온다. 잠금은 커밋할 때 풀리고, 그때는 이미 QUEUED 가 아니다 */
    @Transactional
    public Optional<JobWork> claimNext() {
        Optional<Long> id = attempts.lockOldestQueued();
        if (id.isEmpty()) {
            return Optional.empty();
        }
        attempts.markRunning(id.get(), Instant.now());
        return Optional.of(attempts.findWork(id.get()));
    }

    /**
     * 계산이 성공했다. 아직 안 끝난 작업이나 실패한 작업이 있으면 DONE 으로 저장하고 빈 목록을 돌려준다.
     * 나머지 셋이 모두 DONE 이면(내가 마지막) 저장하지 않고 추천에 쓸 네 요약을 돌려준다.
     * 부른 쪽은 추천을 받은 뒤 completeLast 로 저장한다.
     */
    @Transactional
    public List<LevelSummary> complete(JobWork work, EvaluateResult result, Instant finishedAt) {
        // 요청 행을 먼저 잠근다. 잠그지 않으면 동시에 끝난 두 작업이 서로를 RUNNING 으로 보고,
        // 둘 다 "나는 마지막이 아니다"로 판단해 추천을 아무도 부르지 않는다
        orders.lock(work.getOrderId());
        // 잠근 뒤에 따로 읽어야 한다. READ COMMITTED 는 문장마다 그때까지 커밋된 것을 보므로 앞 작업의 DONE 이 보인다
        List<LastAttempt> last = attempts.findLastAttempts(work.getOrderId());

        List<LevelSummary> summaries = new ArrayList<>();
        for (LastAttempt attempt : last) {
            if (attempt.getJobId().equals(work.getJobId())) {
                summaries.add(new LevelSummary(work.getLevel(), result.summary()));
            } else if (attempt.getStatus() == AttemptStatus.DONE) {
                summaries.add(new LevelSummary(attempt.getLevel(), attempt.getSummary()));
            }
        }
        // 일부만 실패했을 때도 추천할지는 명세에 정해지지 않았다. 지금은 넷이 모두 성공했을 때만 추천한다
        if (summaries.size() == last.size()) {
            summaries.sort(Comparator.comparing(LevelSummary::level));
            return summaries;
        }
        markDone(work, result, finishedAt);
        return List.of();
    }

    /**
     * 마지막 작업의 DONE 과 추천을 함께 저장한다. 추천을 받지 못했으면 recommendation 은 null 이다.
     * Unreal 은 요청이 DONE 이면 조회를 멈추므로, 추천 없이 DONE 이 먼저 보이면 추천이 화면에 나오지 않는다.
     */
    @Transactional
    public void completeLast(JobWork work, EvaluateResult result, Instant finishedAt, Recommendation recommendation) {
        orders.lock(work.getOrderId());
        if (markDone(work, result, finishedAt) && recommendation != null) {
            orders.saveRecommendation(work.getOrderId(), recommendation.level().name(), recommendation.reason());
        }
    }

    @Transactional
    public void fail(JobWork work, FailureReason reason, Instant finishedAt) {
        // 작업을 끝내는 트랜잭션은 모두 같은 순서(요청 행 → 시도 행)로 잠근다
        orders.lock(work.getOrderId());
        if (attempts.markFailed(work.getAttemptId(), finishedAt, reason.name()) == 0) {
            logAlreadyEnded(work);
        }
    }

    /**
     * 서버가 켜질 때 RUNNING 으로 남은 시도를 INTERRUPTED 로 바꾼다.
     * 서버가 한 대라고 정했기 때문에 할 수 있다. 여러 대면 다른 서버가 돌리는 시도까지 바꾸게 된다.
     */
    @Transactional
    public int interruptLeftovers() {
        return attempts.interruptAllRunning(Instant.now());
    }

    private boolean markDone(JobWork work, EvaluateResult result, Instant finishedAt) {
        int changed = attempts.markDone(
                work.getAttemptId(), finishedAt, result.body(), result.scorerVersion(), result.elapsedMs());
        if (changed == 0) {
            logAlreadyEnded(work);
        }
        return changed == 1;
    }

    private void logAlreadyEnded(JobWork work) {
        log.warn("이미 끝난 시도라 결과를 버립니다. order={} job={} attempt={}",
                work.getOrderId(), work.getJobId(), work.getAttemptId());
    }
}
