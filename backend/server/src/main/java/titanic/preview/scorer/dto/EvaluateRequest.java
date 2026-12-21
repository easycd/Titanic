package titanic.preview.scorer.dto;

import com.fasterxml.jackson.annotation.JsonProperty;
import com.fasterxml.jackson.annotation.JsonRawValue;
import titanic.preview.common.Level;

/** M3. yard 와 events 는 저장해 둔 JSON 글자를 풀지 않고 그대로 끼워 넣는다 */
public record EvaluateRequest(
        Level level,
        @JsonProperty("base_s") int baseS,
        @JsonRawValue String yard,
        @JsonRawValue String events) {
}
