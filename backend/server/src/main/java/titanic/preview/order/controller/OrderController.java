package titanic.preview.order.controller;

import java.util.UUID;
import lombok.RequiredArgsConstructor;
import org.springframework.http.HttpStatus;
import org.springframework.util.StringUtils;
import org.springframework.web.bind.annotation.GetMapping;
import org.springframework.web.bind.annotation.PathVariable;
import org.springframework.web.bind.annotation.PostMapping;
import org.springframework.web.bind.annotation.RequestBody;
import org.springframework.web.bind.annotation.RequestHeader;
import org.springframework.web.bind.annotation.RequestMapping;
import org.springframework.web.bind.annotation.ResponseStatus;
import org.springframework.web.bind.annotation.RestController;
import titanic.preview.common.ApiException;
import titanic.preview.common.ErrorCode;
import titanic.preview.job.service.JobService;
import titanic.preview.order.dto.OrderAccepted;
import titanic.preview.order.dto.OrderCancelled;
import titanic.preview.order.dto.OrderResult;
import titanic.preview.order.service.OrderService;

@RestController
@RequestMapping("/api/orders")
@RequiredArgsConstructor
public class OrderController {

    private static final String KEY_HEADER = "Idempotency-Key";

    private final OrderService orders;
    private final JobService jobs;

    // 본문을 객체가 아닌 바이트로 받는다. 받은 바이트 그대로 지문(SHA-256)을 만들어야 하기 때문이다.
    // required = false: 비어 있을 때 Spring 의 기본 오류 대신 명세의 오류로 답하려고 직접 확인한다
    @PostMapping
    @ResponseStatus(HttpStatus.ACCEPTED)
    public OrderAccepted accept(
            @RequestHeader(name = KEY_HEADER, required = false) String idempotencyKey,
            @RequestBody(required = false) byte[] body) {
        if (!StringUtils.hasText(idempotencyKey)) {
            throw new ApiException(ErrorCode.MISSING_FIELD, "Idempotency-Key 머리말이 없습니다.", KEY_HEADER);
        }
        return orders.accept(idempotencyKey, body == null ? new byte[0] : body);
    }

    @GetMapping("/{order_id}")
    public OrderResult find(@PathVariable("order_id") UUID orderId) {
        return orders.find(orderId);
    }

    /** 남은 계산을 취소한다. 몇 번을 보내도 200 이고 답이 같다 */
    @PostMapping("/{order_id}/cancel")
    public OrderCancelled cancel(@PathVariable("order_id") UUID orderId) {
        return jobs.cancel(orderId);
    }

    // 200 과 빈 본문. 저장한 뒤 결과를 다시 읽다가 실패하면, 저장됐는데도 오류로 답하게 되므로 본문을 주지 않는다
    @PostMapping("/{order_id}/actual")
    public void recordActual(
            @PathVariable("order_id") UUID orderId, @RequestBody(required = false) byte[] body) {
        orders.recordActual(orderId, body == null ? new byte[0] : body);
    }
}
