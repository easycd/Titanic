package titanic.preview.scorer;

import lombok.Getter;
import titanic.preview.common.FailureReason;

/** 계산 서버에서 결과를 받지 못했다. 왜 못 받았는지를 작업의 실패 사유로 들고 있다 */
@Getter
public class ScorerException extends RuntimeException {

    private final FailureReason reason;

    public ScorerException(FailureReason reason, String message, Throwable cause) {
        super(message, cause);
        this.reason = reason;
    }
}
