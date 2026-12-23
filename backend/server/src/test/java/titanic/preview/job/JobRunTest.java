package titanic.preview.job;

import static org.assertj.core.api.Assertions.assertThat;
import static org.awaitility.Awaitility.await;

import java.sql.Connection;
import java.time.Duration;
import java.util.ArrayList;
import java.util.List;
import java.util.Optional;
import java.util.concurrent.CyclicBarrier;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;
import java.util.concurrent.Future;
import java.util.concurrent.atomic.AtomicInteger;
import javax.sql.DataSource;
import org.junit.jupiter.api.BeforeEach;
import org.junit.jupiter.api.Test;
import org.springframework.beans.factory.annotation.Autowired;
import titanic.preview.FakeScorer;
import titanic.preview.FakeScorer.Answer;
import titanic.preview.IntegrationTest;
import titanic.preview.common.Level;
import titanic.preview.job.dto.JobWork;
import titanic.preview.job.service.JobProcessor;
import titanic.preview.job.service.JobService;
import titanic.preview.scorer.ScorerClient;
import titanic.preview.scorer.dto.EvaluateRequest;
import titanic.preview.scorer.dto.EvaluateResult;
import titanic.preview.scorer.dto.RecommendRequest;
import titanic.preview.scorer.dto.Recommendation;
import io.micrometer.core.instrument.simple.SimpleMeterRegistry;

/** 줄에서 꺼내기, 동시에 끝나기, 다시 켜지기. 서버의 일꾼은 멈춰 두고 테스트가 직접 돌린다 */
class JobRunTest extends IntegrationTest {

    @Autowired
    private JobService jobs;
    @Autowired
    private DataSource dataSource;

    @BeforeEach
    void stopRunner() {
        runner.stop();
    }

    @Test
    void 마지막_두_작업이_동시에_끝나도_추천은_정확히_한_번_저장된다() throws Exception {
        int rounds = 50;
        try (ExecutorService pool = Executors.newFixedThreadPool(2)) {
            for (int round = 0; round < rounds; round++) {
                String id = createOrder("k" + round);
                AtomicInteger recommended = new AtomicInteger();
                CyclicBarrier together = new CyclicBarrier(2);
                JobProcessor alone = new JobProcessor(jobs, new StubScorer(null, recommended), new SimpleMeterRegistry());
                JobProcessor racing = new JobProcessor(jobs, new StubScorer(together, recommended), new SimpleMeterRegistry());

                // 둘을 먼저 끝내고, 남은 둘의 계산이 같은 순간에 끝나게 한다
                alone.process(jobs.claimNext().orElseThrow());
                alone.process(jobs.claimNext().orElseThrow());
                JobWork third = jobs.claimNext().orElseThrow();
                JobWork fourth = jobs.claimNext().orElseThrow();
                Future<?> a = pool.submit(() -> racing.process(third));
                Future<?> b = pool.submit(() -> racing.process(fourth));
                a.get();
                b.get();

                assertThat(recommended.get()).as("%d번째: 추천을 부른 횟수", round).isEqualTo(1);
                assertThat(result(id).get("status").stringValue()).isEqualTo("DONE");
                assertThat(result(id).get("recommendation").get("level").stringValue()).isEqualTo("SMALL");
            }
        }
    }

    @Test
    void 여럿이_동시에_꺼내도_같은_시도를_두_번_가져가지_않는다() throws Exception {
        for (int i = 0; i < 10; i++) {
            createOrder("k" + i);
        }
        List<Future<List<Long>>> futures = new ArrayList<>();
        try (ExecutorService pool = Executors.newFixedThreadPool(6)) {
            for (int i = 0; i < 6; i++) {
                futures.add(pool.submit(() -> {
                    List<Long> mine = new ArrayList<>();
                    for (Optional<JobWork> w = jobs.claimNext(); w.isPresent(); w = jobs.claimNext()) {
                        mine.add(w.get().getAttemptId());
                    }
                    return mine;
                }));
            }
        }
        List<Long> all = new ArrayList<>();
        for (Future<List<Long>> future : futures) {
            all.addAll(future.get());
        }
        assertThat(all).hasSize(40).doesNotHaveDuplicates();
    }

    @Test
    void 먼저_온_요청을_단계_순서대로_꺼낸다() throws Exception {
        String first = createOrder("k1");
        createOrder("k2");
        for (Level level : Level.values()) {
            JobWork work = jobs.claimNext().orElseThrow();
            assertThat(work.getOrderId()).hasToString(first);
            assertThat(work.getLevel()).isEqualTo(level);
        }
    }

    @Test
    void 켜질_때_RUNNING으로_남은_시도는_INTERRUPTED가_되고_QUEUED는_이어서_돈다() throws Exception {
        String id = createOrder("k1");
        JobWork left = jobs.claimNext().orElseThrow(); // 꺼내기만 하고 서버가 꺼진 셈이다

        runner.start();

        await().atMost(Duration.ofSeconds(10))
                .until(() -> result(id).get("status").stringValue().equals("DONE"));
        assertThat(result(id).get("jobs").valueStream().map(job -> job.get("status").stringValue()))
                .containsExactly("FAILED", "DONE", "DONE", "DONE");
        assertThat(result(id).get("jobs").get(0).get("failure_reason").stringValue()).isEqualTo("INTERRUPTED");
        assertThat(db.queryForObject("SELECT finished_at IS NOT NULL FROM attempts WHERE id = ?",
                Boolean.class, left.getAttemptId())).isTrue();
    }

    @Test
    void 계산하는_중에_서버를_끄고_켜면_그_시도는_INTERRUPTED다() throws Exception {
        scorer.onEvaluate = level -> new Answer(200, FakeScorer.evaluation(level), 900);
        String id = createOrder("k1");
        runner.start();
        await().atMost(Duration.ofSeconds(5)).until(() -> scorer.evaluateRequests.size() == 2);

        runner.stop();
        assertThat(db.queryForList("SELECT status FROM attempts ORDER BY id", String.class))
                .containsExactly("RUNNING", "RUNNING", "QUEUED", "QUEUED");

        runner.start();
        assertThat(result(id).get("jobs").get(0).get("failure_reason").stringValue()).isEqualTo("INTERRUPTED");
    }

    @Test
    void 제한_시간을_넘긴_단계는_TIMEOUT이고_나머지는_계속_돈다() throws Exception {
        scorer.onEvaluate = level -> new Answer(200, FakeScorer.evaluation(level), level.equals("NONE") ? 3000 : 0);
        String id = createOrder("k1");
        runner.start();

        await().atMost(Duration.ofSeconds(10))
                .until(() -> result(id).get("status").stringValue().equals("DONE"));
        assertThat(result(id).get("jobs").get(0).get("failure_reason").stringValue()).isEqualTo("TIMEOUT");
        assertThat(db.queryForObject("SELECT count(*) FROM attempts WHERE status = 'DONE'", Integer.class)).isEqualTo(3);
    }

    @Test
    void DB가_멈추면_정한_시간_안에_끊는_설정이_걸려_있다() throws Exception {
        try (Connection connection = dataSource.getConnection()) {
            assertThat(connection.getNetworkTimeout()).isEqualTo(10_000); // socketTimeout: 10
        }
    }

    /** 계산을 바로 끝내는 계산 서버. together 가 있으면 둘이 모일 때까지 기다렸다가 함께 끝낸다 */
    private record StubScorer(CyclicBarrier together, AtomicInteger recommended) implements ScorerClient {

        @Override
        public EvaluateResult evaluate(EvaluateRequest request) {
            if (together != null) {
                try {
                    together.await();
                } catch (Exception e) {
                    throw new IllegalStateException(e);
                }
            }
            return new EvaluateResult("{\"summary\": {}}", "{}", "stub", 1);
        }

        @Override
        public Recommendation recommend(RecommendRequest request) {
            assertThat(request.results()).hasSize(4);
            recommended.incrementAndGet();
            return new Recommendation(Level.SMALL, "이유");
        }
    }


}
