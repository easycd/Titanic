package titanic.preview.order;

import static org.assertj.core.api.Assertions.assertThat;

import java.net.http.HttpResponse;
import java.time.Duration;
import java.time.Instant;
import java.util.List;
import java.util.UUID;
import java.util.concurrent.CyclicBarrier;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;
import java.util.concurrent.Future;
import org.junit.jupiter.api.RepeatedTest;
import org.junit.jupiter.api.Test;
import org.junit.jupiter.params.ParameterizedTest;
import org.junit.jupiter.params.provider.CsvSource;
import org.junit.jupiter.params.provider.ValueSource;
import titanic.preview.FakeScorer;
import titanic.preview.FakeScorer.Answer;
import titanic.preview.IntegrationTest;
import tools.jackson.databind.JsonNode;
import tools.jackson.databind.node.ObjectNode;

/** 실제값 기록 (M6) */
class ActualApiTest extends IntegrationTest {

    /** 꼭 있어야 하는 여덟 칸만 */
    private static final String REQUIRED_ONLY = """
            {"level": "MEDIUM",
             "summary": {"relocations": 41, "out_of_order": 1, "blocked": 2, "load_time_s": 38790,
                         "exit_wait_avg_s": 4.5, "exit_wait_max_s": 95, "departures": 0, "moved": 212}}
            """;

    /** 제안 칸까지 모두 */
    private static final String FULL = """
            {"level": "MEDIUM",
             "summary": {"relocations": 41, "out_of_order": 1, "blocked": 2, "load_time_s": 38790,
                         "exit_wait_avg_s": 4, "exit_wait_max_s": 95, "departures": 1, "moved": 212,
                         "amr_work_s": 12060, "amr_distance_m": 318000,
                         "ships": [{"ship": "S1", "planned_s": 57600, "expected_s": 57300, "on_time": true}]}}
            """;

    @Test
    void 처음_보내면_200과_빈_본문이고_조회에_보낸_그대로_보인다() throws Exception {
        String id = createOrder("k1");
        awaitDone(id);
        assertThat(result(id).get("actual").isNull()).isTrue();

        HttpResponse<String> response = postActual(id, FULL);

        assertThat(response.statusCode()).isEqualTo(200);
        assertThat(response.body()).isEmpty();
        assertThat(result(id).get("actual")).isEqualTo(json.readTree(FULL));
        Instant receivedAt = db.queryForObject("SELECT actual_received_at FROM orders", java.sql.Timestamp.class).toInstant();
        assertThat(receivedAt).isBetween(Instant.now().minus(Duration.ofMinutes(1)), Instant.now().plusSeconds(1));
    }

    @Test
    void 제안_칸은_없어도_되고_level과_summary_밖의_칸은_버린다() throws Exception {
        String id = createOrder("k1");
        String withNote = REQUIRED_ONLY.replaceFirst("\\{", "{\"_note\": \"메모\", ");

        assertThat(postActual(id, withNote).statusCode()).isEqualTo(200);

        assertThat(result(id).get("actual")).isEqualTo(json.readTree(REQUIRED_ONLY));
    }

    @Test
    void 두_번째는_같은_값이어도_409고_처음_값이_그대로다() throws Exception {
        String id = createOrder("k1");
        postActual(id, FULL);

        assertError(postActual(id, FULL), 409, "CONFLICT", null);
        assertError(postActual(id, REQUIRED_ONLY.replace("MEDIUM", "LARGE")), 409, "CONFLICT", null);

        assertThat(result(id).get("actual")).isEqualTo(json.readTree(FULL));
    }

    @RepeatedTest(20)
    void 동시에_두_번_오면_하나만_저장되고_다른_하나는_409다() throws Exception {
        String id = createOrder("k1");
        List<String> bodies = List.of(FULL.replace("MEDIUM", "SMALL"), FULL.replace("MEDIUM", "LARGE"));
        CyclicBarrier together = new CyclicBarrier(2);
        List<Future<Integer>> codes;
        try (ExecutorService pool = Executors.newFixedThreadPool(2)) {
            codes = bodies.stream().map(body -> pool.submit(() -> {
                together.await();
                return postActual(id, body).statusCode();
            })).toList();
        }

        assertThat(List.of(codes.get(0).get(), codes.get(1).get())).containsExactlyInAnyOrder(200, 409);
        // 저장된 값은 200 을 받은 쪽의 것이어야 한다
        String winner = codes.get(0).get() == 200 ? bodies.get(0) : bodies.get(1);
        assertThat(result(id).get("actual")).isEqualTo(json.readTree(winner));
    }

    @Test
    void 작업이_아직_안_끝났어도_받는다() throws Exception {
        runner.stop(); // 넷 다 QUEUED 로 둔다
        String id = createOrder("k1");

        assertThat(postActual(id, FULL).statusCode()).isEqualTo(200);

        JsonNode result = result(id);
        assertThat(result.get("status").stringValue()).isEqualTo("RUNNING");
        assertThat(result.get("actual").isObject()).isTrue();
    }

    @Test
    void 고른_단계가_FAILED여도_받는다() throws Exception {
        scorer.onEvaluate = level -> level.equals("MEDIUM")
                ? Answer.of(500, "{}") : Answer.of(200, FakeScorer.evaluation(level));
        String id = createOrder("k1");
        assertThat(awaitDone(id).get("jobs").get(2).get("status").stringValue()).isEqualTo("FAILED");

        assertThat(postActual(id, FULL).statusCode()).isEqualTo(200);

        assertThat(result(id).get("actual").get("level").stringValue()).isEqualTo("MEDIUM");
    }

    @Test
    void 없는_번호는_404고_모양이_틀린_번호는_400이다() throws Exception {
        assertError(postActual(UUID.randomUUID().toString(), FULL), 404, "NOT_FOUND", "order_id");
        assertError(postActual("abc", FULL), 400, "INVALID_FIELD", "order_id");
    }

    @ParameterizedTest
    @CsvSource(delimiter = '|', nullValues = "NULL", value = {
            "{\"summary\": {}}                          | MISSING_FIELD | level",
            "{\"level\": null, \"summary\": {}}         | MISSING_FIELD | level",
            "{\"level\": \"HUGE\", \"summary\": {}}     | INVALID_FIELD | level",
            "{\"level\": \"medium\", \"summary\": {}}   | INVALID_FIELD | level",
            "{\"level\": 2, \"summary\": {}}            | INVALID_FIELD | level",
            "{\"level\": \"NONE\"}                      | MISSING_FIELD | summary",
            "{\"level\": \"NONE\", \"summary\": null}   | MISSING_FIELD | summary",
            "{\"level\": \"NONE\", \"summary\": []}     | INVALID_FIELD | summary",
            "{\"level\": \"NONE\",                      | INVALID_FIELD | NULL",
            "[]                                         | INVALID_FIELD | NULL",
            "''                                         | INVALID_FIELD | NULL"
    })
    void level이나_summary가_틀리면_400이다(String body, String code, String field) throws Exception {
        assertRejected(body, code, field);
    }

    @ParameterizedTest
    @ValueSource(strings = {"relocations", "out_of_order", "blocked", "load_time_s",
            "exit_wait_avg_s", "exit_wait_max_s", "departures", "moved"})
    void 여덟_칸은_하나라도_빠지거나_음수면_400이다(String name) throws Exception {
        ObjectNode missing = (ObjectNode) json.readTree(FULL);
        ((ObjectNode) missing.get("summary")).remove(name);
        assertRejected(missing.toString(), "MISSING_FIELD", "summary." + name);

        ObjectNode negative = (ObjectNode) json.readTree(FULL);
        ((ObjectNode) negative.get("summary")).put(name, -1);
        assertRejected(negative.toString(), "INVALID_FIELD", "summary." + name);
    }

    @ParameterizedTest
    @CsvSource(delimiter = '|', value = {
            "null      | MISSING_FIELD",
            "\"38790\" | INVALID_FIELD",
            "-0.5      | INVALID_FIELD",
            "true      | INVALID_FIELD",
            "[1]       | INVALID_FIELD",
            "1e400     | INVALID_FIELD"
    })
    void 숫자가_아니면_400이다(String value, String code) throws Exception {
        assertRejected(FULL.replace("38790", value), code, "summary.load_time_s");
    }

    private void assertRejected(String body, String code, String field) throws Exception {
        String id = createOrder(UUID.randomUUID().toString());
        assertError(postActual(id, body), 400, code, field);
        assertThat(result(id).get("actual").isNull()).as("틀린 값은 저장하지 않는다").isTrue();
    }
}
