package titanic.preview.scorer.dto;

/**
 * M4 에서 저장할 것만 추린 것.
 *
 * @param body    summary, assignments, moves 를 담은 JSON 글자
 * @param summary 그 가운데 summary 만. 추천 요청(M7)에 쓴다
 */
public record EvaluateResult(String body, String summary, String scorerVersion, Integer elapsedMs) {
}
