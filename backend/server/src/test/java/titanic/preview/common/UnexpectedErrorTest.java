package titanic.preview.common;

import static org.assertj.core.api.Assertions.assertThat;
import static org.mockito.ArgumentMatchers.any;
import static org.mockito.Mockito.mock;
import static org.mockito.Mockito.when;
import static org.springframework.test.web.servlet.request.MockMvcRequestBuilders.get;
import static org.springframework.test.web.servlet.result.MockMvcResultMatchers.content;
import static org.springframework.test.web.servlet.result.MockMvcResultMatchers.status;

import java.util.UUID;
import org.junit.jupiter.api.Test;
import org.junit.jupiter.api.extension.ExtendWith;
import org.springframework.boot.test.system.CapturedOutput;
import org.springframework.boot.test.system.OutputCaptureExtension;
import org.springframework.http.converter.HttpMessageNotReadableException;
import org.springframework.mock.http.MockHttpInputMessage;
import org.springframework.test.json.JsonCompareMode;
import org.springframework.test.web.servlet.MockMvc;
import org.springframework.test.web.servlet.setup.MockMvcBuilders;
import titanic.preview.job.service.JobService;
import titanic.preview.order.controller.OrderController;
import titanic.preview.order.service.OrderService;

/** 처리기가 예외를 본문으로 바꾸는 일. 서비스만 가짜로 바꾸면 되므로 서버 전체를 띄우지 않는다 */
@ExtendWith(OutputCaptureExtension.class)
class UnexpectedErrorTest {

    @Test
    void 명세의_500으로_답하고_예외_내용은_로그에만_남긴다(CapturedOutput output) throws Exception {
        OrderService orders = mock(OrderService.class);
        when(orders.find(any())).thenThrow(new IllegalStateException("DB 주소 10.0.0.1"));
        MockMvc mvc = MockMvcBuilders.standaloneSetup(new OrderController(orders, mock(JobService.class)))
                .setControllerAdvice(new GlobalExceptionHandler()).build();
        String path = "/api/orders/" + UUID.randomUUID();

        // STRICT: 세 칸 말고 다른 칸이 있어도 실패한다. 예외 내용이 새지 않는 것까지 본다
        mvc.perform(get(path))
                .andExpect(status().isInternalServerError())
                .andExpect(content().json("""
                        {"code": "INTERNAL",
                         "message": "서버에서 오류가 났습니다. 잠시 뒤 다시 시도해 주세요.",
                         "field": null}
                        """, JsonCompareMode.STRICT));

        assertThat(output).contains("ERROR", "GET " + path, "IllegalStateException: DB 주소 10.0.0.1",
                "at titanic.preview.order.controller.OrderController.find");
    }

    @Test
    void 본문을_읽지_못한_것은_500이_아니라_400이다(CapturedOutput output) throws Exception {
        OrderService orders = mock(OrderService.class);
        when(orders.find(any())).thenThrow(
                new HttpMessageNotReadableException("I/O error", new MockHttpInputMessage(new byte[0])));
        MockMvc mvc = MockMvcBuilders.standaloneSetup(new OrderController(orders, mock(JobService.class)))
                .setControllerAdvice(new GlobalExceptionHandler()).build();

        mvc.perform(get("/api/orders/" + UUID.randomUUID()))
                .andExpect(status().isBadRequest())
                .andExpect(content().json("""
                        {"code": "INVALID_FIELD", "message": "요청 본문을 읽을 수 없습니다.", "field": null}
                        """, JsonCompareMode.STRICT));
        assertThat(output).doesNotContain(" ERROR ");
    }
}
