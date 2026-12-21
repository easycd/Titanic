package titanic.preview.order.service;

import lombok.RequiredArgsConstructor;
import org.springframework.stereotype.Component;
import titanic.preview.common.ApiException;
import titanic.preview.common.ErrorCode;
import titanic.preview.order.dto.OrderRequest;
import tools.jackson.core.JacksonException;
import tools.jackson.databind.JsonNode;
import tools.jackson.databind.json.JsonMapper;
import tools.jackson.databind.node.ObjectNode;

/** M1 본문을 읽고 최소한만 검사한다. yard 와 이벤트의 안쪽은 아직 보지 않는다 */
@Component
@RequiredArgsConstructor
public class OrderRequestParser {

    private final JsonMapper json;

    public OrderRequest parse(byte[] body) {
        JsonNode root;
        try {
            root = json.readTree(body);
        } catch (JacksonException e) {
            throw new ApiException(ErrorCode.INVALID_FIELD, "요청 본문이 올바른 JSON이 아닙니다.", null);
        }
        if (!root.isObject()) {
            throw new ApiException(ErrorCode.INVALID_FIELD, "요청 본문은 JSON 객체여야 합니다.", null);
        }

        JsonNode baseS = require(root, "base_s");
        if (!baseS.isIntegralNumber() || !baseS.canConvertToInt() || baseS.intValue() < 0) {
            throw invalid("base_s", "base_s는 0 이상의 정수여야 합니다.");
        }
        JsonNode yard = require(root, "yard");
        if (!yard.isObject()) {
            throw invalid("yard", "yard는 JSON 객체여야 합니다.");
        }
        JsonNode events = require(root, "events");
        if (!events.isArray() || events.isEmpty()) {
            throw invalid("events", "events는 이벤트가 1개 이상인 목록이어야 합니다.");
        }

        ObjectNode stored = json.createObjectNode();
        stored.set("yard", yard);
        stored.set("events", events);
        return new OrderRequest(baseS.intValue(), stored.toString());
    }

    private static JsonNode require(JsonNode root, String field) {
        if (!root.hasNonNull(field)) {
            throw new ApiException(ErrorCode.MISSING_FIELD, field + " 칸이 없습니다.", field);
        }
        return root.get(field);
    }

    private static ApiException invalid(String field, String message) {
        return new ApiException(ErrorCode.INVALID_FIELD, message, field);
    }
}
