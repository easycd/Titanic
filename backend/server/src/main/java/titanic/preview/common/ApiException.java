package titanic.preview.common;

import lombok.Getter;

/** 명세에 정해진 오류로 답해야 할 때 던진다. message 는 화면에 그대로 나오므로 한국어 한 문장으로 쓴다 */
@Getter
public class ApiException extends RuntimeException {

    private final ErrorCode code;
    private final String field;

    public ApiException(ErrorCode code, String message, String field) {
        super(message);
        this.code = code;
        this.field = field;
    }
}
