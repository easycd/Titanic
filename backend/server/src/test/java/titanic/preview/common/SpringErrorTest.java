package titanic.preview.common;

import static org.assertj.core.api.Assertions.assertThat;
import static org.awaitility.Awaitility.await;

import java.net.Socket;
import java.net.http.HttpRequest;
import java.net.http.HttpRequest.BodyPublishers;
import java.net.http.HttpResponse;
import java.nio.charset.StandardCharsets;
import java.time.Duration;
import java.util.UUID;
import org.junit.jupiter.api.Test;
import org.junit.jupiter.api.extension.ExtendWith;
import org.springframework.boot.test.system.CapturedOutput;
import org.springframework.boot.test.system.OutputCaptureExtension;
import titanic.preview.FakeScorer;
import titanic.preview.FakeScorer.Answer;
import titanic.preview.IntegrationTest;

/** Spring 이 4xx 로 답하는 오류. 응답 번호는 그대로 두고 본문만 명세의 모양이어야 한다 */
@ExtendWith(OutputCaptureExtension.class)
class SpringErrorTest extends IntegrationTest {

    @Test
    void 없는_주소는_404다(CapturedOutput output) throws Exception {
        assertError(send(HttpRequest.newBuilder(uri("/api/nope"))), 404, "NOT_FOUND", null);
        assertNoErrorLog(output);
    }

    @Test
    void 맞지_않는_방식은_405고_Allow_머리말이_남는다(CapturedOutput output) throws Exception {
        HttpResponse<String> response = send(HttpRequest.newBuilder(uri("/api/orders")).GET());

        assertError(response, 405, "INVALID_FIELD", null);
        assertThat(response.headers().firstValue("Allow")).hasValue("POST");
        assertNoErrorLog(output);
    }

    @Test
    void 읽을_수_없는_Content_Type은_415다(CapturedOutput output) throws Exception {
        assertError(send(HttpRequest.newBuilder(uri("/api/orders"))
                .header("Content-Type", "zzz").header("Idempotency-Key", "k1")
                .POST(BodyPublishers.ofString(BODY))), 415, "INVALID_FIELD", null);
        assertNoErrorLog(output);
    }

    @Test
    void JSON을_안_받겠다고_해도_오류는_JSON이다(CapturedOutput output) throws Exception {
        String id = createOrder("k1");

        HttpResponse<String> notAcceptable = send(HttpRequest.newBuilder(uri("/api/orders/" + id))
                .header("Accept", "application/xml"));
        assertError(notAcceptable, 406, "INVALID_FIELD", null);
        assertThat(notAcceptable.headers().firstValue("Content-Type")).hasValue("application/json");

        assertError(send(HttpRequest.newBuilder(uri("/api/orders/" + UUID.randomUUID()))
                .header("Accept", "application/xml")), 404, "NOT_FOUND", "order_id");
        assertNoErrorLog(output);
    }

    @Test
    void 깨진_multipart는_400이다(CapturedOutput output) throws Exception {
        assertError(send(HttpRequest.newBuilder(uri("/api/orders"))
                .header("Content-Type", "multipart/form-data").header("Idempotency-Key", "k1")
                .POST(BodyPublishers.ofString(BODY))), 400, "INVALID_FIELD", null);
        assertNoErrorLog(output);
    }

    @Test
    void 본문이_적힌_길이보다_짧으면_400이다(CapturedOutput output) throws Exception {
        try (Socket socket = new Socket("localhost", port)) {
            socket.setSoTimeout(5000);
            socket.getOutputStream().write(("POST /api/orders HTTP/1.1\r\nHost: localhost\r\nIdempotency-Key: k1\r\n"
                    + "Content-Type: application/json\r\nContent-Length: 500\r\n\r\n{\"base_s\"")
                    .getBytes(StandardCharsets.US_ASCII));
            socket.shutdownOutput();

            String response = new String(socket.getInputStream().readAllBytes(), StandardCharsets.UTF_8);

            // Tomcat 이 먼저 400 으로 정해 버려서 본문은 우리 모양이 아니다. 보낸 쪽이 이미 끊긴 경우라 번호만 본다
            assertThat(response).startsWith("HTTP/1.1 400");
        }
        assertNoErrorLog(output);
    }

    @Test
    void 답을_받기_전에_연결을_끊는_것은_서버_오류로_남기지_않는다(CapturedOutput output) throws Exception {
        String filler = "x".repeat(20 * 1024 * 1024); // 보내는 도중에 끊기도록 크게 한다
        scorer.onEvaluate = level -> Answer.of(200, FakeScorer.evaluation(level)
                .replace("\"vin\": \"V1\"", "\"vin\": \"" + (level.equals("NONE") ? filler : "V1") + "\""));
        String id = createOrder("k1");
        awaitDone(id);

        try (Socket socket = new Socket("localhost", port)) {
            socket.setReceiveBufferSize(1024);
            socket.setSoLinger(true, 0); // 닫을 때 바로 끊는다
            socket.getOutputStream().write(("GET /api/orders/" + id + " HTTP/1.1\r\nHost: localhost\r\n\r\n")
                    .getBytes(StandardCharsets.US_ASCII));
            assertThat(socket.getInputStream().read()).isPositive(); // 답이 오기 시작했다
        }
        await().atMost(Duration.ofSeconds(10)).until(() -> output.getAll().contains("상대가 연결을 끊었습니다"));
        assertNoErrorLog(output);
    }

    private static void assertNoErrorLog(CapturedOutput output) {
        assertThat(output.getAll()).doesNotContain(" ERROR ");
    }
}
