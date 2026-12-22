package titanic.preview.scorer;

import static org.assertj.core.api.Assertions.assertThat;
import static org.assertj.core.api.Assertions.catchThrowableOfType;

import java.time.Duration;
import java.time.Instant;
import java.util.List;
import org.junit.jupiter.api.AfterEach;
import org.junit.jupiter.api.Test;
import org.junit.jupiter.params.ParameterizedTest;
import org.junit.jupiter.params.provider.ValueSource;
import titanic.preview.FakeScorer;
import titanic.preview.FakeScorer.Answer;
import titanic.preview.common.FailureReason;
import titanic.preview.common.Level;
import titanic.preview.scorer.dto.EvaluateRequest;
import titanic.preview.scorer.dto.EvaluateResult;
import titanic.preview.scorer.dto.RecommendRequest;
import titanic.preview.scorer.dto.RecommendRequest.LevelSummary;
import titanic.preview.scorer.dto.Recommendation;
import tools.jackson.databind.JsonNode;
import tools.jackson.databind.json.JsonMapper;

/** 명세 4절: 계산 서버의 답마다 실패 사유가 맞는지 */
class HttpScorerClientTest {

    private static final EvaluateRequest REQUEST =
            new EvaluateRequest(Level.MEDIUM, 21600, "{\"next_seq\": 1006}", "[{\"type\": \"AMR_FAULT\"}]");

    private final FakeScorer scorer = new FakeScorer();
    private final HttpScorerClient client = client(scorer.url(), "secret");

    @AfterEach
    void close() {
        scorer.close();
    }

    @Test
    void M3를_보내고_M4를_받는다() {
        EvaluateResult result = client.evaluate(REQUEST);

        JsonNode sent = scorer.evaluateRequests.getFirst();
        assertThat(sent.get("level").stringValue()).isEqualTo("MEDIUM");
        assertThat(sent.get("base_s").intValue()).isEqualTo(21600);
        assertThat(sent.get("yard").get("next_seq").intValue()).isEqualTo(1006);
        assertThat(sent.get("events").get(0).get("type").stringValue()).isEqualTo("AMR_FAULT");
        assertThat(scorer.tokens).containsExactly("secret");
        assertThat(result.scorerVersion()).isEqualTo("fake@1");
        assertThat(result.elapsedMs()).isEqualTo(850);
        assertThat(result.body()).contains("summary", "assignments", "moves", "robots").doesNotContain("scorer_version");
    }

    @Test
    void 토큰이_비어_있으면_머리말을_붙이지_않는다() {
        client(scorer.url(), "").evaluate(REQUEST);
        assertThat(scorer.tokens).containsExactly("");
    }

    @Test
    void M7을_보내고_M8을_받는다() {
        Recommendation result = client.recommend(new RecommendRequest(
                "[]", List.of(new LevelSummary(Level.NONE, "{\"moved\": 0}"))));

        JsonNode sent = scorer.recommendRequests.getFirst();
        assertThat(sent.get("results").get(0).get("level").stringValue()).isEqualTo("NONE");
        assertThat(sent.get("results").get(0).get("summary").get("moved").intValue()).isZero();
        assertThat(result.level()).isEqualTo(Level.MEDIUM);
    }

    @ParameterizedTest
    @ValueSource(ints = {400, 401, 500, 503})
    void 오류_번호는_SCORER_ERROR이고_본문의_code를_메시지에_남긴다(int status) {
        scorer.onEvaluate = level -> Answer.of(status, "{\"code\": \"LAYOUT_MISMATCH\", \"message\": \"-\"}");
        ScorerException e = fail(client);
        assertThat(e.getReason()).isEqualTo(FailureReason.SCORER_ERROR);
        assertThat(e.getMessage()).contains(String.valueOf(status), "code=LAYOUT_MISMATCH");
    }

    @ParameterizedTest
    @ValueSource(strings = {"", "서버 오류", "[]", "{\"code\": 3}"})
    void 오류_본문에_code가_없어도_SCORER_ERROR다(String body) {
        scorer.onEvaluate = level -> Answer.of(500, body);
        assertThat(fail(client).getReason()).isEqualTo(FailureReason.SCORER_ERROR);
    }

    @ParameterizedTest
    @ValueSource(strings = {"", "{", "{}", "{\"level\": \"MEDIUM\"}", "{\"level\": \"LARGE\", \"summary\": {}}"})
    void 답이_200이어도_M4가_아니면_SCORER_ERROR다(String body) {
        scorer.onEvaluate = level -> Answer.of(200, body);
        assertThat(fail(client).getReason()).isEqualTo(FailureReason.SCORER_ERROR);
    }

    @Test
    void 제한_시간을_넘기면_TIMEOUT이다() {
        scorer.onEvaluate = level -> new Answer(200, FakeScorer.evaluation(level), 5000);
        Instant start = Instant.now();
        assertThat(fail(client).getReason()).isEqualTo(FailureReason.TIMEOUT);
        assertThat(Duration.between(start, Instant.now())).isLessThan(Duration.ofSeconds(4));
    }

    @Test
    void 꺼진_서버는_SCORER_UNREACHABLE이다() {
        scorer.close();
        // 연결 거절을 늦게 알려 주는 Windows 에서도 TIMEOUT 으로 바뀌지 않게 제한 시간을 길게 준다
        assertThat(fail(client(scorer.url(), "", 10)).getReason()).isEqualTo(FailureReason.SCORER_UNREACHABLE);
    }

    private static ScorerException fail(HttpScorerClient client) {
        return catchThrowableOfType(ScorerException.class, () -> client.evaluate(REQUEST));
    }

    private static HttpScorerClient client(String url, String token) {
        return client(url, token, 1);
    }

    private static HttpScorerClient client(String url, String token, int timeoutSeconds) {
        return new HttpScorerClient(new ScorerProperties(url, timeoutSeconds, token), JsonMapper.builder().build());
    }
}
