package titanic.preview.scorer;

import titanic.preview.scorer.dto.EvaluateRequest;
import titanic.preview.scorer.dto.EvaluateResult;
import titanic.preview.scorer.dto.RecommendRequest;
import titanic.preview.scorer.dto.Recommendation;

/** 계산 서버를 부르는 쪽 (명세 4절). 결과를 받지 못하면 ScorerException 을 던진다 */
public interface ScorerClient {

    EvaluateResult evaluate(EvaluateRequest request);

    Recommendation recommend(RecommendRequest request);
}
