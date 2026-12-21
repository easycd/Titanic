package titanic.preview.common;

import org.springframework.http.HttpHeaders;
import org.springframework.http.ResponseEntity;
import org.springframework.web.bind.annotation.ExceptionHandler;
import org.springframework.web.bind.annotation.RestControllerAdvice;
import org.springframework.web.method.annotation.MethodArgumentTypeMismatchException;

/**
 * 예외를 명세의 오류 본문으로 바꾼다.
 * 예상하지 못한 예외(500)의 code 는 명세에 없어서 여기서 다루지 않고 Spring 의 기본 처리에 둔다.
 */
@RestControllerAdvice
public class GlobalExceptionHandler {

    /** 429 를 받은 Unreal 이 다시 보낼 때까지 기다릴 초 (docs/dashboard/api.md 의 "429 QUEUE_FULL") */
    private static final String QUEUE_FULL_RETRY_AFTER_S = "5";

    @ExceptionHandler(ApiException.class)
    public ResponseEntity<ErrorResponse> handle(ApiException e) {
        ResponseEntity.BodyBuilder response = ResponseEntity.status(e.getCode().status());
        if (e.getCode() == ErrorCode.QUEUE_FULL) {
            response.header(HttpHeaders.RETRY_AFTER, QUEUE_FULL_RETRY_AFTER_S);
        }
        return response.body(new ErrorResponse(e.getCode(), e.getMessage(), e.getField()));
    }

    /** 주소의 order_id 가 UUID 모양이 아닐 때 */
    @ExceptionHandler(MethodArgumentTypeMismatchException.class)
    public ResponseEntity<ErrorResponse> handle(MethodArgumentTypeMismatchException e) {
        return handle(new ApiException(ErrorCode.INVALID_FIELD, "번호의 모양이 올바르지 않습니다.", e.getName()));
    }
}
