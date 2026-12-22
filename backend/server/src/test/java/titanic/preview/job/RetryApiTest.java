package titanic.preview.job;

import static org.assertj.core.api.Assertions.assertThat;
import static org.assertj.core.api.Assertions.assertThatThrownBy;
import static org.awaitility.Awaitility.await;

import java.net.http.HttpResponse;
import java.sql.Connection;
import java.sql.Statement;
import java.time.Duration;
import java.util.ArrayList;
import java.util.List;
import java.util.Map;
import java.util.UUID;
import java.util.concurrent.CompletableFuture;
import java.util.concurrent.CyclicBarrier;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;
import java.util.concurrent.Future;
import javax.sql.DataSource;
import org.junit.jupiter.api.RepeatedTest;
import org.junit.jupiter.api.Test;
import org.junit.jupiter.params.ParameterizedTest;
import org.junit.jupiter.params.provider.CsvSource;
import org.springframework.beans.factory.annotation.Autowired;
import org.springframework.dao.DuplicateKeyException;
import titanic.preview.FakeScorer;
import titanic.preview.FakeScorer.Answer;
import titanic.preview.IntegrationTest;
import tools.jackson.databind.JsonNode;

/** 실패한 단계를 다시 계산하기 */
class RetryApiTest extends IntegrationTest {

    private static final String ACTUAL = """
            {"level": "SMALL",
             "summary": {"relocations": 41, "out_of_order": 1, "blocked": 2, "load_time_s": 38790,
                         "exit_wait_avg_s": 4, "exit_wait_max_s": 95, "departures": 1, "moved": 212}}
            """;

    @Autowired
    private DataSource dataSource;

    @Test
    void 실패한_단계는_202고_새_시도가_줄을_서고_첫_시도는_그대로다() throws Exception {
        String id = orderWithFailed("LARGE");
        String jobId = jobId(id, 3);
        runner.stop(); // 새 시도를 아무도 꺼내 가지 않게 한다
        Map<String, Object> first = db.queryForMap("SELECT * FROM attempts WHERE job_id = ?", UUID.fromString(jobId));

        HttpResponse<String> response = postAttempt(id, jobId);

        assertThat(response.statusCode()).isEqualTo(202);
        assertThat(json.readTree(response.body())).isEqualTo(
                json.readTree("{\"job_id\": \"" + jobId + "\", \"attempt_no\": 2, \"status\": \"QUEUED\"}"));
        List<Map<String, Object>> rows = db.queryForList(
                "SELECT * FROM attempts WHERE job_id = ? ORDER BY attempt_no", UUID.fromString(jobId));
        assertThat(rows).hasSize(2);
        assertThat(rows.get(0)).usingRecursiveComparison().isEqualTo(first);
        assertThat(rows.get(1)).containsEntry("attempt_no", 2).containsEntry("status", "QUEUED");

        JsonNode result = result(id);
        assertThat(result.get("status").stringValue()).isEqualTo("RUNNING");
        assertThat(result.get("jobs").size()).isEqualTo(4);
        assertThat(result.get("jobs").get(3).get("status").stringValue()).isEqualTo("QUEUED");
        assertThat(result.get("jobs").get(3).has("failure_reason")).isFalse();
    }

    @Test
    void 다시_계산해_넷이_다_성공하면_그때_추천이_저장된다() throws Exception {
        String id = orderWithFailed("SMALL", "LARGE");
        scorer.onEvaluate = level -> Answer.of(200, FakeScorer.evaluation(level));

        assertThat(postAttempt(id, jobId(id, 1)).statusCode()).isEqualTo(202);
        JsonNode threeDone = awaitDone(id);
        assertThat(threeDone.get("jobs").get(1).get("status").stringValue()).isEqualTo("DONE");
        assertThat(threeDone.get("jobs").get(1).get("summary").get("load_time_s").intValue()).isEqualTo(93600);
        assertThat(threeDone.get("recommendation").isNull()).as("아직 하나가 실패한 채다").isTrue();

        assertThat(postAttempt(id, jobId(id, 3)).statusCode()).isEqualTo(202);
        JsonNode allDone = awaitDone(id);
        assertThat(allDone.get("jobs").valueStream().map(job -> job.get("status").stringValue())).containsOnly("DONE");
        assertThat(allDone.get("recommendation")).isEqualTo(json.readTree(FakeScorer.RECOMMENDATION));
        assertThat(scorer.recommendRequests).hasSize(1);
    }

    @Test
    void 다시_실패하면_또_다시_계산할_수_있다() throws Exception {
        String id = orderWithFailed("LARGE");
        postAttempt(id, jobId(id, 3));
        awaitDone(id);

        HttpResponse<String> third = postAttempt(id, jobId(id, 3));

        assertThat(third.statusCode()).isEqualTo(202);
        assertThat(json.readTree(third.body()).get("attempt_no").intValue()).isEqualTo(3);
    }

    @ParameterizedTest
    @CsvSource({"QUEUED, 아직 계산 중인 단계입니다.", "RUNNING, 아직 계산 중인 단계입니다.", "DONE, 이미 계산이 끝난 단계입니다."})
    void 실패하지_않은_단계는_409다(String status, String message) throws Exception {
        runner.stop();
        String id = createOrder("k1");
        db.update("UPDATE attempts SET status = ?", status);

        HttpResponse<String> response = postAttempt(id, jobId(id, 0));

        assertError(response, 409, "CONFLICT", null);
        assertThat(json.readTree(response.body()).get("message").stringValue()).isEqualTo(message);
        assertThat(count("attempts")).isEqualTo(4);
    }

    @Test
    void 실제값이_기록된_요청은_409다() throws Exception {
        String id = orderWithFailed("LARGE");
        assertThat(postActual(id, ACTUAL).statusCode()).isEqualTo(200);

        assertError(postAttempt(id, jobId(id, 3)), 409, "CONFLICT", null);
        assertThat(count("attempts")).isEqualTo(4);
    }

    @RepeatedTest(20)
    void 같은_단계에_동시에_여러_번_보내면_하나만_받는다() throws Exception {
        String id = orderWithFailed("LARGE");
        String jobId = jobId(id, 3);
        runner.stop(); // 첫 시도가 금방 다시 실패하면 두 번째도 202 가 맞으므로 멈춰 둔다
        int clients = 6;
        CyclicBarrier together = new CyclicBarrier(clients);
        List<Future<Integer>> futures = new ArrayList<>();
        try (ExecutorService pool = Executors.newFixedThreadPool(clients)) {
            for (int i = 0; i < clients; i++) {
                futures.add(pool.submit(() -> {
                    together.await();
                    return postAttempt(id, jobId).statusCode();
                }));
            }
        }
        List<Integer> codes = new ArrayList<>();
        for (Future<Integer> future : futures) {
            codes.add(future.get());
        }
        assertThat(codes).containsExactlyInAnyOrder(202, 409, 409, 409, 409, 409);
        assertThat(count("attempts")).isEqualTo(5);
    }

    @Test
    void 일꾼이_FAILED로_바꾸는_중에_오면_끝나기를_기다렸다가_받는다() throws Exception {
        runner.stop();
        String id = createOrder("k1");
        String jobId = jobId(id, 0);
        db.update("UPDATE attempts SET status = 'RUNNING' WHERE job_id = ?", UUID.fromString(jobId));

        try (Connection worker = dataSource.getConnection(); Statement sql = worker.createStatement()) {
            worker.setAutoCommit(false); // JobService.fail 과 같은 순서: 요청 행을 잠그고 시도를 바꾼다
            sql.execute("SELECT id FROM orders WHERE id = '" + id + "' FOR UPDATE");
            sql.execute("UPDATE attempts SET status = 'FAILED', failure_reason = 'TIMEOUT' WHERE job_id = '" + jobId + "'");

            CompletableFuture<HttpResponse<String>> retry = retryInBackground(id, jobId);
            awaitBlocked();
            worker.commit();

            assertThat(retry.get().statusCode()).isEqualTo(202);
        }
    }

    @Test
    void 잠그지_않은_곳에서_먼저_넣어도_500이_아니라_409다() throws Exception {
        String id = orderWithFailed("LARGE");
        String jobId = jobId(id, 3);
        runner.stop();

        try (Connection other = dataSource.getConnection(); Statement sql = other.createStatement()) {
            other.setAutoCommit(false); // 요청 행을 잠그지 않으므로 유일 색인까지 가서야 부딪힌다
            sql.execute("INSERT INTO attempts (job_id, attempt_no, status, queued_at) VALUES ('" + jobId + "', 2, 'QUEUED', now())");

            CompletableFuture<HttpResponse<String>> retry = retryInBackground(id, jobId);
            awaitBlocked();
            other.commit();

            assertError(retry.get(), 409, "CONFLICT", null);
        }
        assertThat(count("attempts")).isEqualTo(5);
    }

    @Test
    void 끝나지_않은_시도를_둘_넣으면_DB가_거절한다() throws Exception {
        runner.stop();
        UUID jobId = UUID.fromString(jobId(createOrder("k1"), 0));

        for (String status : List.of("QUEUED", "RUNNING")) {
            assertThatThrownBy(() -> db.update(
                    "INSERT INTO attempts (job_id, attempt_no, status, queued_at) VALUES (?, 2, ?, now())", jobId, status))
                    .isInstanceOf(DuplicateKeyException.class).hasMessageContaining("uq_attempts_one_unfinished");
        }
    }

    @Test
    void 없는_번호와_다른_요청의_작업은_404고_모양이_틀리면_400이다() throws Exception {
        String id = orderWithFailed("LARGE");
        String failed = jobId(id, 3);
        String other = createOrder("other");
        String unknown = UUID.randomUUID().toString();

        assertError(postAttempt(unknown, failed), 404, "NOT_FOUND", "order_id");
        assertError(postAttempt(id, unknown), 404, "NOT_FOUND", "job_id");
        assertError(postAttempt(other, failed), 404, "NOT_FOUND", "job_id");
        assertError(postAttempt("abc", failed), 400, "INVALID_FIELD", "order_id");
        assertError(postAttempt(id, "abc"), 400, "INVALID_FIELD", "job_id");
    }

    @Test
    void 줄이_차면_429와_Retry_After고_한_자리가_비면_받는다() throws Exception {
        String id = orderWithFailed("LARGE");
        String jobId = jobId(id, 3);
        runner.stop();
        for (int i = 0; i < 25; i++) { // 25건 x 4 = 100 = 상한
            assertThat(post("full" + i, BODY).statusCode()).isEqualTo(202);
        }

        HttpResponse<String> response = postAttempt(id, jobId);

        assertError(response, 429, "QUEUE_FULL", null);
        assertThat(response.headers().firstValue("Retry-After")).hasValue("5");
        assertThat(count("attempts")).isEqualTo(104);

        db.update("DELETE FROM attempts WHERE id = (SELECT max(id) FROM attempts)");
        assertThat(postAttempt(id, jobId).statusCode()).isEqualTo(202);
    }

    /** 적은 단계만 실패한 요청을 만들고 끝날 때까지 기다린다 */
    private String orderWithFailed(String... levels) throws Exception {
        List<String> failing = List.of(levels);
        scorer.onEvaluate = level -> failing.contains(level)
                ? Answer.of(500, "{}") : Answer.of(200, FakeScorer.evaluation(level));
        String id = createOrder("k1");
        awaitDone(id);
        return id;
    }

    private String jobId(String orderId, int index) throws Exception {
        return result(orderId).get("jobs").get(index).get("job_id").stringValue();
    }

    private CompletableFuture<HttpResponse<String>> retryInBackground(String orderId, String jobId) {
        return CompletableFuture.supplyAsync(() -> {
            try {
                return postAttempt(orderId, jobId);
            } catch (Exception e) {
                throw new IllegalStateException(e);
            }
        });
    }

    /** 서버의 질의가 잠금을 기다리기 시작할 때까지 기다린다 */
    private void awaitBlocked() {
        await().atMost(Duration.ofSeconds(5)).until(() -> db.queryForObject(
                "SELECT count(*) FROM pg_stat_activity WHERE wait_event_type = 'Lock'", Integer.class) == 1);
    }
}
