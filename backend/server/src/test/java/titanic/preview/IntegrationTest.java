package titanic.preview;

import static org.assertj.core.api.Assertions.assertThat;
import static org.awaitility.Awaitility.await;

import java.io.IOException;
import java.net.URI;
import java.net.http.HttpClient;
import java.net.http.HttpRequest;
import java.net.http.HttpResponse;
import java.nio.charset.StandardCharsets;
import java.time.Duration;
import org.junit.jupiter.api.BeforeEach;
import org.springframework.beans.factory.annotation.Autowired;
import org.springframework.boot.test.context.SpringBootTest;
import org.springframework.boot.test.web.server.LocalServerPort;
import org.springframework.context.annotation.Import;
import org.springframework.jdbc.core.JdbcTemplate;
import org.springframework.test.context.DynamicPropertyRegistry;
import org.springframework.test.context.DynamicPropertySource;
import titanic.preview.job.service.JobRunner;
import tools.jackson.databind.JsonNode;
import tools.jackson.databind.json.JsonMapper;

/** 진짜 PostgreSQL(Testcontainers)과 진짜 HTTP 로 서버 전체를 띄우는 테스트의 공통 부분 */
@Import(TestcontainersConfiguration.class)
@SpringBootTest(webEnvironment = SpringBootTest.WebEnvironment.RANDOM_PORT, properties = {
        "management.server.port=0", // 6060 이 이미 쓰이고 있어도 돌게 한다
        "preview.job.max-concurrency=2",
        "preview.job.queue-max=100",
        "preview.scorer.timeout-seconds=1"
})
public abstract class IntegrationTest {

    protected static final FakeScorer scorer = new FakeScorer();

    protected static final String BODY = """
            {"base_s": 138730,
             "yard": {"plan_ref": "production_plan.csv", "robots": {"B": 27, "C": 16}},
             "events": [{"type": "ZONE_CLOSED", "target": "A4", "amount": 1.0, "start_s": 138730, "duration_s": 21600}]}
            """;

    @DynamicPropertySource
    static void scorerUrl(DynamicPropertyRegistry registry) {
        registry.add("preview.scorer.url", scorer::url);
    }

    @LocalServerPort
    protected int port;
    @Autowired
    protected JdbcTemplate db;
    @Autowired
    protected JobRunner runner;
    @Autowired
    protected JsonMapper json;

    private final HttpClient http = HttpClient.newHttpClient();

    /** 앞 테스트의 일꾼이 새 자료를 건드리지 않게 멈춘 뒤 비우고 다시 켠다 */
    @BeforeEach
    void clean() {
        if (runner.isRunning()) {
            runner.stop();
        }
        db.execute("TRUNCATE orders, jobs, attempts");
        scorer.reset();
        runner.start();
    }

    protected HttpResponse<String> post(String key, String body) throws IOException, InterruptedException {
        HttpRequest.Builder request = HttpRequest.newBuilder(uri("/api/orders"))
                .header("Content-Type", "application/json; charset=utf-8")
                .POST(HttpRequest.BodyPublishers.ofString(body, StandardCharsets.UTF_8));
        if (key != null) {
            request.header("Idempotency-Key", key);
        }
        return http.send(request.build(), HttpResponse.BodyHandlers.ofString(StandardCharsets.UTF_8));
    }

    protected HttpResponse<String> get(String orderId) throws IOException, InterruptedException {
        return http.send(HttpRequest.newBuilder(uri("/api/orders/" + orderId)).build(),
                HttpResponse.BodyHandlers.ofString(StandardCharsets.UTF_8));
    }

    protected HttpResponse<String> postActual(String orderId, String body) throws IOException, InterruptedException {
        return http.send(HttpRequest.newBuilder(uri("/api/orders/" + orderId + "/actual"))
                        .header("Content-Type", "application/json; charset=utf-8")
                        .POST(HttpRequest.BodyPublishers.ofString(body, StandardCharsets.UTF_8)).build(),
                HttpResponse.BodyHandlers.ofString(StandardCharsets.UTF_8));
    }

    protected HttpResponse<String> postAttempt(String orderId, String jobId) throws IOException, InterruptedException {
        return send(HttpRequest.newBuilder(uri("/api/orders/" + orderId + "/jobs/" + jobId + "/attempts"))
                .POST(HttpRequest.BodyPublishers.noBody()));
    }

    protected HttpResponse<String> send(HttpRequest.Builder request) throws IOException, InterruptedException {
        return http.send(request.build(), HttpResponse.BodyHandlers.ofString(StandardCharsets.UTF_8));
    }

    /** 요청을 보내고 order_id 를 돌려준다 */
    protected String createOrder(String key) throws IOException, InterruptedException {
        return json.readTree(post(key, BODY).body()).get("order_id").stringValue();
    }

    protected JsonNode result(String orderId) throws IOException, InterruptedException {
        return json.readTree(get(orderId).body());
    }

    protected JsonNode awaitDone(String id) {
        return await().pollInterval(Duration.ofMillis(50)).atMost(Duration.ofSeconds(15))
                .until(() -> result(id), result -> result.get("status").stringValue().equals("DONE"));
    }

    protected void assertError(HttpResponse<String> response, int status, String code, String field) {
        assertThat(response.statusCode()).isEqualTo(status);
        JsonNode error = json.readTree(response.body());
        assertThat(error.get("code").stringValue()).isEqualTo(code);
        assertThat(error.get("message").stringValue()).isNotBlank();
        assertThat(error.get("field").isNull() ? null : error.get("field").stringValue()).isEqualTo(field);
    }

    protected int count(String table) {
        return db.queryForObject("SELECT count(*) FROM " + table, Integer.class);
    }

    protected URI uri(String path) {
        return URI.create("http://localhost:" + port + path);
    }
}
