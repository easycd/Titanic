package titanic.preview.scorer.dto;

import com.fasterxml.jackson.annotation.JsonRawValue;
import java.util.List;
import titanic.preview.common.Level;

/** M7 */
public record RecommendRequest(@JsonRawValue String events, List<LevelSummary> results) {

    public record LevelSummary(Level level, @JsonRawValue String summary) {
    }
}
