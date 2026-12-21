package titanic.preview.order;

import static org.assertj.core.api.Assertions.assertThat;
import static org.awaitility.Awaitility.await;

import java.net.http.HttpResponse;
import java.time.Duration;
import java.util.ArrayList;
import java.util.HashSet;
import java.util.List;
import java.util.Set;
import java.util.UUID;
import java.util.concurrent.CyclicBarrier;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;
import java.util.concurrent.Future;
import org.junit.jupiter.api.Test;
import org.junit.jupiter.params.ParameterizedTest;
import org.junit.jupiter.params.provider.CsvSource;
import titanic.preview.FakeScorer;
import titanic.preview.FakeScorer.Answer;
import titanic.preview.IntegrationTest;
import tools.jackson.databind.JsonNode;

class OrderApiTest extends IntegrationTest {

    @Test
    void 접수하면_202와_M2를_준다() throws Exception {
        HttpResponse<String> response = post("k1", BODY);

        assertThat(response.statusCode()).isEqualTo(202);
        JsonNode accepted = json.readTree(response.body());
        assertThat(accepted.get("status").stringValue()).isEqualTo("QUEUED");
        assertThat(levels(accepted)).containsExactly("NONE", "SMALL", "MEDIUM", "LARGE");
        assertThat(count("orders")).isEqualTo(1);
        assertThat(count("attempts")).isEqualTo(4);
    }

    @Test
    void 같은_키와_같은_본문은_끝난_뒤에_다시_와도_처음의_M2를_준다() throws Exception {
        HttpResponse<String> first = post("k1", BODY);
        awaitDone(json.readTree(first.body()).get("order_id").stringValue());

        HttpResponse<String> second = post("k1", BODY);

        assertThat(second.statusCode()).isEqualTo(202);
        assertThat(second.body()).isEqualTo(first.body());
        assertThat(count("orders")).isEqualTo(1);
    }

    @Test
    void 같은_키로_동시에_와도_요청은_하나다() throws Exception {
        int clients = 8;
        CyclicBarrier together = new CyclicBarrier(clients);
        List<Future<HttpResponse<String>>> futures = new ArrayList<>();
        try (ExecutorService pool = Executors.newFixedThreadPool(clients)) {
            for (int i = 0; i < clients; i++) {
                futures.add(pool.submit(() -> {
                    together.await();
                    return post("k1", BODY);
                }));
            }
        }
        Set<String> bodies = new HashSet<>();
        for (Future<HttpResponse<String>> future : futures) {
            assertThat(future.get().statusCode()).isEqualTo(202);
            bodies.add(future.get().body());
        }
        assertThat(bodies).hasSize(1);
        assertThat(count("orders")).isEqualTo(1);
        assertThat(count("jobs")).isEqualTo(4);
    }

    @Test
    void 같은_키와_다른_본문은_409다() throws Exception {
        post("k1", BODY);
        assertError(post("k1", BODY.replace("138730", "138731")), 409, "CONFLICT", "Idempotency-Key");
        assertThat(count("orders")).isEqualTo(1);
    }

    @Test
    void 키가_없으면_400이다() throws Exception {
        assertError(post(null, BODY), 400, "MISSING_FIELD", "Idempotency-Key");
        assertThat(count("orders")).isZero();
    }

    @ParameterizedTest
    @CsvSource(delimiter = '|', nullValues = "null", value = {
            "{\"yard\": {}, \"events\": [{}]}                          | MISSING_FIELD | base_s",
            "{\"base_s\": null, \"yard\": {}, \"events\": [{}]}        | MISSING_FIELD | base_s",
            "{\"base_s\": 1, \"events\": [{}]}                         | MISSING_FIELD | yard",
            "{\"base_s\": 1, \"yard\": {}}                             | MISSING_FIELD | events",
            "{\"base_s\": -1, \"yard\": {}, \"events\": [{}]}          | INVALID_FIELD | base_s",
            "{\"base_s\": 1.5, \"yard\": {}, \"events\": [{}]}         | INVALID_FIELD | base_s",
            "{\"base_s\": \"1\", \"yard\": {}, \"events\": [{}]}       | INVALID_FIELD | base_s",
            "{\"base_s\": 3000000000, \"yard\": {}, \"events\": [{}]}  | INVALID_FIELD | base_s",
            "{\"base_s\": 1, \"yard\": [], \"events\": [{}]}           | INVALID_FIELD | yard",
            "{\"base_s\": 1, \"yard\": {}, \"events\": {}}             | INVALID_FIELD | events",
            "{\"base_s\": 1, \"yard\": {}, \"events\": []}             | INVALID_FIELD | events",
            "{\"base_s\": 1,                                           | INVALID_FIELD | null",
            "[]                                                        | INVALID_FIELD | null"
    })
    void 틀린_본문은_400이고_어느_칸인지_알려_준다(String body, String code, String field) throws Exception {
        assertError(post("k1", body), 400, code, field);
        assertThat(count("orders")).isZero();
    }

    @Test
    void 빈_본문도_명세의_오류로_답한다() throws Exception {
        assertError(post("k1", ""), 400, "INVALID_FIELD", null);
    }

    @Test
    void 본문이_4MB를_넘어도_받는다() throws Exception {
        String filler = "x".repeat(5 * 1024 * 1024);

        HttpResponse<String> response = post("k1", BODY.replace("production_plan.csv", filler));

        assertThat(response.statusCode()).isEqualTo(202);
        awaitDone(json.readTree(response.body()).get("order_id").stringValue());
        assertThat(scorer.evaluateRequests.getFirst().get("yard").get("plan_ref").stringValue().length())
                .isEqualTo(filler.length());
    }

    @Test
    void 대기_줄이_차면_429와_Retry_After를_주고_저장하지_않는다() throws Exception {
        runner.stop(); // 아무도 꺼내 가지 않게 한다
        for (int i = 0; i < 25; i++) { // 25건 x 4 = 100 = 상한
            assertThat(post("k" + i, BODY).statusCode()).isEqualTo(202);
        }

        HttpResponse<String> response = post("full", BODY);

        assertError(response, 429, "QUEUE_FULL", null);
        assertThat(response.headers().firstValue("Retry-After")).hasValue("5");
        // Unreal 은 같은 키로 다시 보낸다. 저장돼 있으면 안 된다
        assertThat(count("orders")).isEqualTo(25);
        assertThat(post("k0", BODY).statusCode()).as("이미 받은 요청은 줄이 차도 처음의 답을 준다").isEqualTo(202);
    }

    @Test
    void 조회하면_넷이_QUEUED_RUNNING을_지나_DONE이_되고_추천이_붙는다() throws Exception {
        runner.stop();
        String id = createOrder("k1");
        JsonNode waiting = result(id);
        assertThat(waiting.get("status").stringValue()).isEqualTo("RUNNING");
        assertThat(statuses(waiting)).containsExactly("QUEUED", "QUEUED", "QUEUED", "QUEUED");
        assertThat(waiting.get("recommendation").isNull()).isTrue();

        scorer.onEvaluate = level -> new Answer(200, FakeScorer.evaluation(level), 700);
        runner.start();
        await().atMost(Duration.ofSeconds(5)).untilAsserted(() ->
                assertThat(statuses(result(id))).containsExactly("RUNNING", "RUNNING", "QUEUED", "QUEUED"));

        JsonNode done = awaitDone(id);
        assertThat(levels(done)).containsExactly("NONE", "SMALL", "MEDIUM", "LARGE");
        assertThat(statuses(done)).containsOnly("DONE");
        assertThat(done.get("order_id").stringValue()).isEqualTo(id);
        assertThat(done.get("base_s").intValue()).isEqualTo(138730);
        JsonNode job = done.get("jobs").get(0);
        assertThat(job.get("summary").get("load_time_s").intValue()).isEqualTo(93600);
        assertThat(job.get("assignments").isArray()).isTrue();
        assertThat(job.get("moves").get(0).get("to_slot").stringValue()).isEqualTo("A5-031-1");
        assertThat(job.has("failure_reason")).isFalse();
        assertThat(done.get("recommendation")).isEqualTo(json.readTree(FakeScorer.RECOMMENDATION));
        assertThat(done.has("actual")).isTrue();
        assertThat(done.get("actual").isNull()).isTrue();
    }

    @Test
    void 처음_DONE으로_보이는_순간에_이미_추천이_있다() throws Exception {
        // Unreal 은 DONE 을 보면 조회를 멈춘다. 추천이 늦어도 DONE 이 먼저 보이면 안 된다
        scorer.onRecommend = new Answer(200, FakeScorer.RECOMMENDATION, 500);
        String id = createOrder("k1");
        assertThat(awaitDone(id).get("recommendation").isObject()).isTrue();
    }

    @Test
    void 일부가_실패하면_그_단계만_FAILED이고_추천은_없다() throws Exception {
        scorer.onEvaluate = level -> level.equals("LARGE")
                ? Answer.of(400, "{\"code\": \"LAYOUT_MISMATCH\"}")
                : Answer.of(200, FakeScorer.evaluation(level));

        JsonNode done = awaitDone(createOrder("k1"));

        assertThat(statuses(done)).containsExactly("DONE", "DONE", "DONE", "FAILED");
        JsonNode failed = done.get("jobs").get(3);
        assertThat(failed.get("failure_reason").stringValue()).isEqualTo("SCORER_ERROR");
        assertThat(failed.has("summary")).isFalse();
        assertThat(done.get("recommendation").isNull()).isTrue();
        assertThat(scorer.recommendRequests).isEmpty();
    }

    @Test
    void 추천이_실패해도_계산_결과는_남는다() throws Exception {
        scorer.onRecommend = Answer.of(500, "{}");
        JsonNode done = awaitDone(createOrder("k1"));
        assertThat(statuses(done)).containsOnly("DONE");
        assertThat(done.get("recommendation").isNull()).isTrue();
    }

    @Test
    void 없는_번호는_404고_모양이_틀린_번호는_400이다() throws Exception {
        assertError(get(UUID.randomUUID().toString()), 404, "NOT_FOUND", "order_id");
        assertError(get("abc"), 400, "INVALID_FIELD", "order_id");
    }

    private JsonNode awaitDone(String id) {
        return await().pollInterval(Duration.ofMillis(50)).atMost(Duration.ofSeconds(15))
                .until(() -> result(id), result -> result.get("status").stringValue().equals("DONE"));
    }

    private void assertError(HttpResponse<String> response, int status, String code, String field) {
        assertThat(response.statusCode()).isEqualTo(status);
        JsonNode error = json.readTree(response.body());
        assertThat(error.get("code").stringValue()).isEqualTo(code);
        assertThat(error.get("message").stringValue()).isNotBlank();
        assertThat(error.get("field").isNull() ? null : error.get("field").stringValue()).isEqualTo(field);
    }

    private static List<String> levels(JsonNode body) {
        return body.get("jobs").valueStream().map(job -> job.get("level").stringValue()).toList();
    }

    private static List<String> statuses(JsonNode body) {
        return body.get("jobs").valueStream().map(job -> job.get("status").stringValue()).toList();
    }
}
