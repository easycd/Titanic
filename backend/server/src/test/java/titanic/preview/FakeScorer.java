package titanic.preview;

import com.sun.net.httpserver.HttpExchange;
import com.sun.net.httpserver.HttpServer;
import java.io.IOException;
import java.io.UncheckedIOException;
import java.net.InetAddress;
import java.net.InetSocketAddress;
import java.nio.charset.StandardCharsets;
import java.util.List;
import java.util.concurrent.CopyOnWriteArrayList;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;
import java.util.function.Function;
import tools.jackson.databind.JsonNode;
import tools.jackson.databind.json.JsonMapper;

/** 테스트 안에서 도는 가짜 계산 서버. JDK 에 들어 있는 HttpServer 를 쓴다 */
public class FakeScorer implements AutoCloseable {

    public record Answer(int status, String body, long delayMs) {
        public static Answer of(int status, String body) {
            return new Answer(status, body, 0);
        }
    }

    public static final String RECOMMENDATION = "{\"level\": \"MEDIUM\", \"reason\": \"재배치가 가장 적습니다.\"}";

    private final JsonMapper json = JsonMapper.builder().build();
    private final ExecutorService threads = Executors.newCachedThreadPool();
    private final HttpServer server;

    public final List<JsonNode> evaluateRequests = new CopyOnWriteArrayList<>();
    public final List<JsonNode> recommendRequests = new CopyOnWriteArrayList<>();
    public final List<String> tokens = new CopyOnWriteArrayList<>();
    /** 단계 이름을 받아 /evaluate 의 답을 정한다 */
    public volatile Function<String, Answer> onEvaluate;
    public volatile Answer onRecommend;

    public FakeScorer() {
        try {
            server = HttpServer.create(new InetSocketAddress(InetAddress.getLoopbackAddress(), 0), 0);
        } catch (IOException e) {
            throw new UncheckedIOException(e);
        }
        reset();
        server.setExecutor(threads);
        server.createContext("/evaluate", exchange -> {
            JsonNode request = read(exchange, evaluateRequests);
            answer(exchange, onEvaluate.apply(request.path("level").stringValue()));
        });
        server.createContext("/recommend", exchange -> {
            read(exchange, recommendRequests);
            answer(exchange, onRecommend);
        });
        server.start();
    }

    public void reset() {
        evaluateRequests.clear();
        recommendRequests.clear();
        tokens.clear();
        onEvaluate = level -> Answer.of(200, evaluation(level));
        onRecommend = Answer.of(200, RECOMMENDATION);
    }

    public String url() {
        return "http://127.0.0.1:" + server.getAddress().getPort();
    }

    /** M4 */
    public static String evaluation(String level) {
        String robots = "NONE".equals(level) ? "" : "\"robots\": {\"B\": {\"park\": 8, \"relocate\": 6}},";
        return """
                {"level": "%s", "summary": {"moved": 2, "load_time_s": 93600}, "assignments": [],
                 "moves": [{"vin": "V1", "from_slot": "A4-012-3", "to_slot": "A5-031-1", "order": 1}],
                 %s
                 "scorer_version": "fake@1", "elapsed_ms": 850}
                """.formatted(level, robots);
    }

    private JsonNode read(HttpExchange exchange, List<JsonNode> requests) throws IOException {
        String token = exchange.getRequestHeaders().getFirst("X-Scorer-Token");
        tokens.add(token == null ? "" : token);
        JsonNode request = json.readTree(exchange.getRequestBody().readAllBytes());
        requests.add(request);
        return request;
    }

    private static void answer(HttpExchange exchange, Answer answer) throws IOException {
        try {
            Thread.sleep(answer.delayMs());
        } catch (InterruptedException e) {
            return; // close()
        }
        byte[] body = answer.body().getBytes(StandardCharsets.UTF_8);
        // 길이 0 은 "끝을 모름"이라는 뜻이라 빈 본문은 -1 로 보낸다
        exchange.sendResponseHeaders(answer.status(), body.length == 0 ? -1 : body.length);
        if (body.length > 0) {
            exchange.getResponseBody().write(body);
        }
        exchange.close();
    }

    @Override
    public void close() {
        server.stop(0);
        threads.shutdownNow();
    }
}
