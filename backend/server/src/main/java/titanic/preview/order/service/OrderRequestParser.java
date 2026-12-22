package titanic.preview.order.service;

import java.util.Arrays;
import java.util.List;
import lombok.RequiredArgsConstructor;
import org.springframework.stereotype.Component;
import titanic.preview.common.ApiException;
import titanic.preview.common.ErrorCode;
import titanic.preview.common.Level;
import titanic.preview.order.dto.ActualRequest;
import titanic.preview.order.dto.OrderRequest;
import tools.jackson.core.JacksonException;
import tools.jackson.databind.JsonNode;
import tools.jackson.databind.json.JsonMapper;
import tools.jackson.databind.node.ObjectNode;

/** Unreal 이 보낸 본문(M1, M6)을 읽고 검사한다 */
@Component
@RequiredArgsConstructor
public class OrderRequestParser {

    /** M6 의 summary 에 꼭 있어야 하는 칸 (명세 6.4). 제안 칸(ships, amr_work_s, amr_distance_m)은 검사하지 않는다 */
    private static final List<String> ACTUAL_FIELDS = List.of("relocations", "out_of_order", "blocked", "load_time_s",
            "exit_wait_avg_s", "exit_wait_max_s", "departures", "moved");

    private final JsonMapper json;

    /** M1 은 최소한만 검사한다. yard 와 이벤트의 안쪽은 아직 보지 않는다 */
    public OrderRequest parse(byte[] body) {
        JsonNode root = readObject(body);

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

    /** M6. 실제값은 Unreal 이 직접 잰 값이라 예상치와 달리 null 을 받지 않는다 */
    public ActualRequest parseActual(byte[] body) {
        JsonNode root = readObject(body);

        JsonNode levelNode = require(root, "level");
        Level level = Arrays.stream(Level.values())
                .filter(value -> levelNode.isString() && value.name().equals(levelNode.stringValue()))
                .findFirst()
                .orElseThrow(() -> invalid("level", "level은 NONE, SMALL, MEDIUM, LARGE 가운데 하나여야 합니다."));
        JsonNode summary = require(root, "summary");
        if (!summary.isObject()) {
            throw invalid("summary", "summary는 JSON 객체여야 합니다.");
        }
        for (String name : ACTUAL_FIELDS) {
            String path = "summary." + name;
            JsonNode value = require(summary, name, path);
            // 1e400 처럼 double 을 넘는 수는 Infinity 로 읽힌다. JSON 에 없는 값이라 저장할 수 없다
            if (!value.isNumber() || value.asDouble() < 0 || !Double.isFinite(value.asDouble())) {
                throw invalid(path, path + "는 0 이상의 숫자여야 합니다.");
            }
        }
        return new ActualRequest(level, summary.toString());
    }

    private JsonNode readObject(byte[] body) {
        JsonNode root;
        try {
            root = json.readTree(body);
        } catch (JacksonException e) {
            throw new ApiException(ErrorCode.INVALID_FIELD, "요청 본문이 올바른 JSON이 아닙니다.", null);
        }
        if (!root.isObject()) {
            throw new ApiException(ErrorCode.INVALID_FIELD, "요청 본문은 JSON 객체여야 합니다.", null);
        }
        return root;
    }

    private static JsonNode require(JsonNode root, String field) {
        return require(root, field, field);
    }

    /** path 는 오류에 적을 전체 이름이다 (예: summary.load_time_s) */
    private static JsonNode require(JsonNode parent, String name, String path) {
        if (!parent.hasNonNull(name)) {
            throw new ApiException(ErrorCode.MISSING_FIELD, path + " 칸이 없습니다.", path);
        }
        return parent.get(name);
    }

    private static ApiException invalid(String field, String message) {
        return new ApiException(ErrorCode.INVALID_FIELD, message, field);
    }
}
