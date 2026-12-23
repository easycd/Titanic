package titanic.preview.job.service;

import java.time.Instant;
import java.util.ArrayList;
import java.util.Comparator;
import java.util.List;
import java.util.Optional;
import java.util.UUID;
import lombok.RequiredArgsConstructor;
import lombok.extern.slf4j.Slf4j;
import org.springframework.dao.DataIntegrityViolationException;
import org.springframework.stereotype.Service;
import org.springframework.transaction.annotation.Transactional;
import titanic.preview.common.ApiException;
import titanic.preview.common.ErrorCode;
import titanic.preview.common.FailureReason;
import titanic.preview.job.dto.AttemptAccepted;
import titanic.preview.job.dto.JobWork;
import titanic.preview.job.dto.LastAttempt;
import titanic.preview.job.entity.Attempt;
import titanic.preview.job.entity.AttemptStatus;
import titanic.preview.job.repository.AttemptRepository;
import titanic.preview.order.dto.OrderCancelled;
import titanic.preview.order.repository.OrderRepository;
import titanic.preview.scorer.dto.EvaluateResult;
import titanic.preview.scorer.dto.RecommendRequest.LevelSummary;
import titanic.preview.scorer.dto.Recommendation;
import java.time.Duration;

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
    private final JobProperties properties;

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
     * 요청의 남은 작업을 취소한다. 끝난 작업은 그대로 두고, 이미 끝났거나 취소된 요청이면 바꾸는 것 없이 지금 상태를 돌려준다.
     * 돌고 있던 계산은 끊지 않는다. 결과가 오면 RUNNING 이 아니라서 markDone, markFailed 가 0행을 바꾸고 버려진다.
     */
    @Transactional
    public OrderCancelled cancel(UUID orderId) {
        // complete, fail 과 같은 순서(요청 행 → 시도 행)로 잠근다
        if (orders.lock(orderId) == null) {
            throw new ApiException(ErrorCode.NOT_FOUND, "그런 번호의 요청이 없습니다.", "order_id");
        }
        int cancelled = attempts.cancelUnfinished(orderId, Instant.now());
        AttemptStatus status = AttemptStatus.ofOrder(
                attempts.findLastAttempts(orderId).stream().map(LastAttempt::getStatus).toList());
        log.info("요청 취소. order={} cancelled={} status={}", orderId, cancelled, status);
        return new OrderCancelled(orderId, status);
    }

    /**
     * 실패한 작업을 다시 줄 세운다. 앞 시도는 고치지 않고 새 시도를 만든다.
     * complete, fail 처럼 요청 행을 먼저 잠근다. 그래서 일꾼이 FAILED 로 바꾸는 중이면 그 커밋을 기다렸다가 읽고,
     * 같은 단계에 동시에 온 요청도 한 번에 하나씩만 지나간다.
     */
    @Transactional
    public AttemptAccepted retry(UUID orderId, UUID jobId) {
        if (orders.lock(orderId) == null) {
            throw new ApiException(ErrorCode.NOT_FOUND, "그런 번호의 요청이 없습니다.", "order_id");
        }
        // 잠근 뒤에 읽어야 한다. 잠그기 전에 읽은 상태는 기다리는 동안 바뀌었을 수 있다
        List<LastAttempt> all = attempts.findLastAttempts(orderId);
        LastAttempt last = all.stream()
                .filter(attempt -> attempt.getJobId().equals(jobId))
                .findFirst()
                .orElseThrow(() -> new ApiException(ErrorCode.NOT_FOUND, "그 요청에 없는 단계입니다.", "job_id"));
        // 받으면 실제값을 기록한 뒤에 예상치와 추천이 바뀐다. 실제값 저장도 요청 행을 잠그므로 겹치지 않는다
        if (orders.existsByIdAndActualLevelIsNotNull(orderId)) {
            throw conflict("이미 실제값이 기록된 요청입니다.");
        }
        // 취소된 단계는 다시 돌리지 않으므로 넷이 다 DONE 이 될 수 없다. 실패한 단계만 다시 계산해도 추천이 나오지 않는다
        if (all.stream().anyMatch(attempt -> attempt.getStatus() == AttemptStatus.CANCELLED)) {
            throw conflict("취소된 요청입니다. 새로 요청해 주세요.");
        }
        if (last.getStatus() == AttemptStatus.DONE) {
            throw conflict("이미 계산이 끝난 단계입니다.");
        }
        if (last.getStatus() != AttemptStatus.FAILED) {
            throw conflict("아직 계산 중인 단계입니다.");
        }
        // 접수(OrderCreator)와 같은 기준이다: 새로 넣을 것까지 더해 상한을 넘으면 거절한다
        if (attempts.countQueued() + 1 > properties.queueMax()) {
            throw new ApiException(ErrorCode.QUEUE_FULL, "계산 대기 줄이 찼습니다. 잠시 후 다시 보내 주세요.", null);
        }

        Attempt attempt;
        try {
            // 바로 INSERT 를 보내서, 유일 색인에 걸리면 커밋할 때가 아니라 여기서 예외가 나게 한다
            attempt = attempts.saveAndFlush(new Attempt(jobId, last.getAttemptNo() + 1, Instant.now()));
        } catch (DataIntegrityViolationException e) {
            // 잠금을 지키면 오지 않는 길이다. uq_attempts_one_unfinished 나 uq_attempts_job_no 가 막았다
            log.warn("유일 색인이 겹친 시도를 막았습니다. order={} job={}", orderId, jobId, e);
            throw conflict("아직 계산 중인 단계입니다.");
        }
        log.info("다시 계산 접수. order={} job={} attempt_no={}", orderId, jobId, attempt.getAttemptNo());
        return AttemptAccepted.of(attempt);
    }

    private static ApiException conflict(String message) {
        return new ApiException(ErrorCode.CONFLICT, message, null);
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

    /** 계산 서버 시간 제한(10초)과 추천 호출, 저장에 여유를 더한 값. 가정한 값이다 */
    private static final Duration STALE_AFTER = Duration.ofSeconds(60);

    @Transactional
    public int interruptStale() {
        Instant now = Instant.now();
        return attempts.interruptStaleRunning(now, now.minus(STALE_AFTER));
    }

    private void logAlreadyEnded(JobWork work) {
        log.warn("이미 끝난 시도라 결과를 버립니다. order={} job={} attempt={}",
                work.getOrderId(), work.getJobId(), work.getAttemptId());
    }
}
