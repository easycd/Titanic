package titanic.preview.scorer;

import java.net.URI;
import java.net.http.HttpClient;
import java.net.http.HttpRequest;
import java.net.http.HttpResponse;
import java.time.Duration;
import java.util.concurrent.CompletableFuture;
import java.util.concurrent.ExecutionException;
import java.util.concurrent.TimeUnit;
import java.util.concurrent.TimeoutException;
import org.springframework.stereotype.Component;
import org.springframework.util.StringUtils;
import titanic.preview.common.FailureReason;
import titanic.preview.common.Level;
import titanic.preview.scorer.dto.EvaluateRequest;
import titanic.preview.scorer.dto.EvaluateResult;
import titanic.preview.scorer.dto.RecommendRequest;
import titanic.preview.scorer.dto.Recommendation;
import tools.jackson.core.JacksonException;
import tools.jackson.databind.JsonNode;
import tools.jackson.databind.json.JsonMapper;
import tools.jackson.databind.node.ObjectNode;

/** 계산 서버를 HTTP 로 부르고, 실패를 종류(FailureReason)로 나눈다 */
@Component
public class HttpScorerClient implements ScorerClient {

    /** 연결만 기다리는 시간. 꺼진 서버를 빨리 알아채려고 계산 시간(SCORER_TIMEOUT_S)보다 훨씬 짧게 둔다 (가정한 값) */
    private static final Duration CONNECT_TIMEOUT = Duration.ofSeconds(2);

    private final ScorerProperties properties;
    private final JsonMapper json;
    private final HttpClient http = HttpClient.newBuilder()
            // 기본값은 HTTP/2 로 바꾸자는 머리말(Upgrade)을 붙인다. 계산 서버(uvicorn)는 HTTP/1.1 만 쓴다
            .version(HttpClient.Version.HTTP_1_1)
            .connectTimeout(CONNECT_TIMEOUT)
            .build();

    public HttpScorerClient(ScorerProperties properties, JsonMapper json) {
        this.properties = properties;
        this.json = json;
    }

    @Override
    public EvaluateResult evaluate(EvaluateRequest request) {
        JsonNode answer = post("/evaluate", request);
        // 다른 단계의 결과나 요약이 없는 답을 DONE 으로 저장하지 않는다
        if (!answer.path("summary").isObject() || levelOf(answer) != request.level()) {
            throw new ScorerException(FailureReason.SCORER_ERROR, "/evaluate 의 답이 명세(M4)와 다릅니다", null);
        }
        ObjectNode body = json.createObjectNode();
        for (String name : new String[] {"summary", "assignments", "moves", "robots"}) {
            if (answer.hasNonNull(name)) {
                body.set(name, answer.get(name));
            }
        }
        JsonNode version = answer.path("scorer_version");
        JsonNode elapsed = answer.path("elapsed_ms");
        return new EvaluateResult(
                body.toString(),
                answer.get("summary").toString(),
                version.isString() ? version.stringValue() : null,
                elapsed.isIntegralNumber() && elapsed.canConvertToInt() ? elapsed.intValue() : null);
    }

    @Override
    public Recommendation recommend(RecommendRequest request) {
        JsonNode answer = post("/recommend", request);
        Level level = levelOf(answer);
        if (level == null) {
            throw new ScorerException(FailureReason.SCORER_ERROR, "/recommend 의 답이 명세(M8)와 다릅니다", null);
        }
        JsonNode reason = answer.path("reason");
        return new Recommendation(level, reason.isString() ? reason.stringValue() : null);
    }

    private JsonNode post(String path, Object body) {
        HttpRequest.Builder request = HttpRequest.newBuilder(URI.create(properties.url() + path))
                .header("Content-Type", "application/json")
                .POST(HttpRequest.BodyPublishers.ofByteArray(json.writeValueAsBytes(body)));
        if (StringUtils.hasText(properties.token())) {
            request.header("X-Scorer-Token", properties.token());
        }

        HttpResponse<byte[]> response = send(path, request.build());
        if (response.statusCode() != 200) {
            // 503(바쁨)은 명세가 "잠시 뒤 다시 보냄, 횟수 상한은 정해지지 않았다"이다. 정해질 때까지 다른 오류와 똑같이 둔다
            throw new ScorerException(FailureReason.SCORER_ERROR,
                    path + " 가 " + response.statusCode() + " 로 답했습니다, code=" + errorCode(response.body()), null);
        }
        try {
            return json.readTree(response.body());
        } catch (JacksonException e) {
            throw new ScorerException(FailureReason.SCORER_ERROR, path + " 의 답이 JSON 이 아닙니다", e);
        }
    }

    private HttpResponse<byte[]> send(String path, HttpRequest request) {
        CompletableFuture<HttpResponse<byte[]>> future = http.sendAsync(request, HttpResponse.BodyHandlers.ofByteArray());
        try {
            // 연결부터 본문을 끝까지 받을 때까지의 전체 시간을 잰다
            return future.get(properties.timeoutSeconds(), TimeUnit.SECONDS);
        } catch (TimeoutException e) {
            future.cancel(true);
            throw new ScorerException(FailureReason.TIMEOUT,
                    path + " 가 " + properties.timeoutSeconds() + "초 안에 답하지 않았습니다", e);
        } catch (ExecutionException e) {
            // 연결 거절, 연결 시간 초과, 답하다가 끊김
            throw new ScorerException(FailureReason.SCORER_UNREACHABLE, path + " 에 닿지 못했습니다: " + e.getCause(), e);
        } catch (InterruptedException e) {
            // 서버가 꺼지는 중이다 (JobRunner.stop)
            future.cancel(true);
            Thread.currentThread().interrupt();
            throw new ScorerException(FailureReason.INTERRUPTED, path + " 를 기다리다 중단됐습니다", e);
        }
    }

    /** 오류 본문의 code (예: LAYOUT_MISMATCH). 표에는 저장하지 않고 로그로만 남긴다 */
    private String errorCode(byte[] body) {
        try {
            JsonNode code = json.readTree(body).path("code");
            return code.isString() ? code.stringValue() : "없음";
        } catch (JacksonException e) {
            return "없음";
        }
    }

    private static Level levelOf(JsonNode answer) {
        JsonNode name = answer.path("level");
        for (Level level : Level.values()) {
            if (name.isString() && level.name().equals(name.stringValue())) {
                return level;
            }
        }
        return null;
    }
}
