package titanic.preview.job;

import static org.assertj.core.api.Assertions.assertThat;

import java.time.Instant;
import java.util.Map;
import org.junit.jupiter.api.BeforeEach;
import org.junit.jupiter.api.Test;
import org.springframework.beans.factory.annotation.Autowired;
import titanic.preview.IntegrationTest;
import titanic.preview.common.FailureReason;
import titanic.preview.job.dto.JobWork;
import titanic.preview.job.service.JobService;

/**
 * 계산 중 DB 가 끊겨 RUNNING 에 남은 시도를 정리한다 (재원 12/22 재현: 계산 시작 2초 뒤 DB 를 10초 끊으면 RUNNING 에 멈춤).
 * 서버의 일꾼은 멈춰 두고 테스트가 직접 꺼낸다. 30초마다 도는 정리가 끼어들 수 있어서 반환 개수가 아니라 행 상태를 본다.
 */
class StaleRunningTest extends IntegrationTest {

    @Autowired
    private JobService jobs;

    @BeforeEach
    void stopRunner() {
        runner.stop();
    }

    @Test
    void 시작한_지_오래된_RUNNING은_INTERRUPTED로_바뀐다() throws Exception {
        createOrder("stale-old");
        JobWork work = jobs.claimNext().orElseThrow();
        startedMinutesAgo(work, 2);

        jobs.interruptStale();

        Map<String, Object> row = attempt(work);
        assertThat(row.get("status")).isEqualTo("FAILED");
        assertThat(row.get("failure_reason")).isEqualTo("INTERRUPTED");
        assertThat(row.get("finished_at")).isNotNull();
    }

    @Test
    void 방금_시작한_RUNNING은_건드리지_않는다() throws Exception {
        createOrder("stale-new");
        JobWork work = jobs.claimNext().orElseThrow();

        jobs.interruptStale();

        Map<String, Object> row = attempt(work);
        assertThat(row.get("status")).isEqualTo("RUNNING");
        assertThat(row.get("failure_reason")).isNull();
    }

    @Test
    void 정리된_시도는_다시_계산을_요청할_수_있다() throws Exception {
        String orderId = createOrder("stale-retry");
        JobWork work = jobs.claimNext().orElseThrow();
        startedMinutesAgo(work, 2);
        jobs.interruptStale();

        assertThat(postAttempt(orderId, work.getJobId().toString()).statusCode()).isEqualTo(202);
    }

    @Test
    void 정리된_뒤에_늦게_끝난_일꾼의_기록은_무시된다() throws Exception {
        createOrder("stale-late");
        JobWork work = jobs.claimNext().orElseThrow();
        startedMinutesAgo(work, 2);
        jobs.interruptStale();

        // 일꾼이 뒤늦게 실패를 기록하려 해도 이미 RUNNING 이 아니라서 바뀌지 않는다 (markFailed 의 status = 'RUNNING' 조건)
        jobs.fail(work, FailureReason.TIMEOUT, Instant.now());

        assertThat(attempt(work).get("failure_reason")).isEqualTo("INTERRUPTED");
    }

    private void startedMinutesAgo(JobWork work, int minutes) {
        db.update("UPDATE attempts SET started_at = now() - make_interval(mins => ?) WHERE id = ?",
                minutes, work.getAttemptId());
    }

    private Map<String, Object> attempt(JobWork work) {
        return db.queryForMap("SELECT status, failure_reason, finished_at FROM attempts WHERE id = ?",
                work.getAttemptId());
    }
}
