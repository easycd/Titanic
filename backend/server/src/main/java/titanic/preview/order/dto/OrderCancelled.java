package titanic.preview.order.dto;

import com.fasterxml.jackson.annotation.JsonProperty;
import java.util.UUID;
import titanic.preview.job.entity.AttemptStatus;

/** 취소 응답. 이미 끝난 요청이면 status 는 DONE 이다 */
public record OrderCancelled(@JsonProperty("order_id") UUID orderId, AttemptStatus status) {
}
