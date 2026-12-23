package titanic.preview.job;

import static org.assertj.core.api.Assertions.assertThat;
import static org.awaitility.Awaitility.await;

import java.net.http.HttpRequest;
import java.net.http.HttpResponse;
import java.time.Duration;
import java.util.List;
import java.util.Map;
import java.util.UUID;
import org.junit.jupiter.api.Test;
import titanic.preview.FakeScorer;
import titanic.preview.FakeScorer.Answer;
import titanic.preview.IntegrationTest;
import tools.jackson.databind.JsonNode;

/** 남은 계산 취소하기 */
class CancelApiTest extends IntegrationTest {

    @Test
    void 대기_중이면_모두_취소되고_계산을_시작하지_않는다() throws Exception {
        runner.stop();
        String id = createOrder("k1");

        assertCancelled(postCancel(id), id, "CANCELLED");
        runner.start();

        await().during(Duration.ofMillis(1500)).atMost(Duration.ofSeconds(3))
                .until(() -> scorer.evaluateRequests.isEmpty());
        assertThat(result(id).get("status").stringValue()).isEqualTo("CANCELLED");
        assertThat(statuses(id)).containsOnly("CANCELLED");
    }

    @Test
    void 계산_중이던_단계의_결과는_늦게_와도_버린다() throws Exception {
        scorer.onEvaluate = level -> new Answer(200, FakeScorer.evaluation(level), 700);
        String id = createOrder("k1");
        await().atMost(Duration.ofSeconds(5)).until(() -> scorer.evaluateRequests.size() == 2);

        assertCancelled(postCancel(id), id, "CANCELLED");

        // 가짜 계산 서버가 답을 보낸 뒤까지 본다
        await().during(Duration.ofMillis(1500)).atMost(Duration.ofSeconds(3))
                .until(() -> statuses(id).stream().allMatch("CANCELLED"::equals));
        assertThat(scorer.evaluateRequests).as("남은 두 단계는 시작하지 않는다").hasSize(2);
        assertThat(db.queryForObject("SELECT count(*) FROM attempts WHERE result_body IS NOT NULL", Integer.class))
                .isZero();
        assertThat(result(id).get("recommendation").isNull()).isTrue();
    }

    @Test
    void 끝난_단계는_그대로_두고_남은_단계만_취소한다() throws Exception {
        runner.stop();
        String id = createOrder("k1");
        setStatus(id, "NONE", "DONE", null);
        setStatus(id, "SMALL", "FAILED", "TIMEOUT");
        setStatus(id, "MEDIUM", "RUNNING", null);

        assertCancelled(postCancel(id), id, "CANCELLED");

        assertThat(statuses(id)).containsExactly("DONE", "FAILED", "CANCELLED", "CANCELLED");
    }

    @Test
    void 이미_끝난_요청은_DONE_그대로다() throws Exception {
        String id = createOrder("k1");
        JsonNode done = awaitDone(id);

        assertCancelled(postCancel(id), id, "DONE");

        assertThat(result(id)).isEqualTo(done);
    }

    @Test
    void 두_번_취소해도_답이_같고_처음_취소한_시각이_남는다() throws Exception {
        runner.stop();
        String id = createOrder("k1");
        assertCancelled(postCancel(id), id, "CANCELLED");
        List<Map<String, Object>> first = db.queryForList("SELECT * FROM attempts ORDER BY id");

        assertCancelled(postCancel(id), id, "CANCELLED");

        assertThat(db.queryForList("SELECT * FROM attempts ORDER BY id")).usingRecursiveComparison().isEqualTo(first);
    }

    @Test
    void 다른_요청은_건드리지_않는다() throws Exception {
        runner.stop();
        String id = createOrder("k1");
        String other = createOrder("k2");

        postCancel(id);

        assertThat(statuses(other)).containsOnly("QUEUED");
    }

    @Test
    void 취소된_단계를_다시_계산하면_409다() throws Exception {
        runner.stop();
        String id = createOrder("k1");
        postCancel(id);

        HttpResponse<String> response = postAttempt(id, result(id).get("jobs").get(0).get("job_id").stringValue());

        assertError(response, 409, "CONFLICT", null);
        assertThat(json.readTree(response.body()).get("message").stringValue()).startsWith("취소된 요청입니다.");
    }

    @Test
    void 취소된_단계가_있으면_실패한_단계도_다시_계산할_수_없다() throws Exception {
        runner.stop();
        String id = createOrder("k1");
        setStatus(id, "NONE", "FAILED", "TIMEOUT");
        postCancel(id);

        HttpResponse<String> response = postAttempt(id, result(id).get("jobs").get(0).get("job_id").stringValue());

        assertError(response, 409, "CONFLICT", null);
        assertThat(json.readTree(response.body()).get("message").stringValue()).startsWith("취소된 요청입니다.");
        assertThat(statuses(id)).containsExactly("FAILED", "CANCELLED", "CANCELLED", "CANCELLED");
    }

    @Test
    void 없는_요청은_404고_번호가_틀리면_400이다() throws Exception {
        assertError(postCancel(UUID.randomUUID().toString()), 404, "NOT_FOUND", "order_id");
        assertError(postCancel("abc"), 400, "INVALID_FIELD", "order_id");
    }

    private HttpResponse<String> postCancel(String orderId) throws Exception {
        return send(HttpRequest.newBuilder(uri("/api/orders/" + orderId + "/cancel"))
                .POST(HttpRequest.BodyPublishers.noBody()));
    }

    private void assertCancelled(HttpResponse<String> response, String id, String status) {
        assertThat(response.statusCode()).isEqualTo(200);
        assertThat(json.readTree(response.body())).isEqualTo(
                json.readTree("{\"order_id\": \"" + id + "\", \"status\": \"" + status + "\"}"));
    }

    /** NONE, SMALL, MEDIUM, LARGE 차례 */
    private List<String> statuses(String id) throws Exception {
        return result(id).get("jobs").valueStream().map(job -> job.get("status").stringValue()).toList();
    }

    private void setStatus(String orderId, String level, String status, String reason) {
        db.update("""
                UPDATE attempts SET status = ?, failure_reason = ?
                WHERE job_id = (SELECT id FROM jobs WHERE order_id = ? AND level = ?)
                """, status, reason, UUID.fromString(orderId), level);
    }
}
