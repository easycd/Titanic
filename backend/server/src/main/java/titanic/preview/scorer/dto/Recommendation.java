package titanic.preview.scorer.dto;

import titanic.preview.common.Level;

/** M8. M5 의 recommendation 으로도 그대로 나간다 */
public record Recommendation(Level level, String reason) {
}
