package titanic.preview.common;

import jakarta.servlet.http.HttpServletRequest;
import lombok.extern.slf4j.Slf4j;
import org.springframework.http.HttpHeaders;
import org.springframework.http.HttpStatus;
import org.springframework.http.HttpStatusCode;
import org.springframework.http.MediaType;
import org.springframework.http.ResponseEntity;
import org.springframework.http.converter.HttpMessageNotReadableException;
import org.springframework.web.bind.annotation.ExceptionHandler;
import org.springframework.web.bind.annotation.RestControllerAdvice;
import org.springframework.web.context.request.async.AsyncRequestNotUsableException;
import org.springframework.web.method.annotation.MethodArgumentTypeMismatchException;
import org.springframework.web.multipart.MultipartException;

/**
 * 모든 예외를 명세의 오류 본문으로 바꾼다. 예상하지 못한 예외는 500 INTERNAL 이다.
 * Unreal 이 message 를 화면에 그대로 보이므로 예외의 내용은 본문에 넣지 않고 로그에만 남긴다.
 * Tomcat 이 먼저 거절하는 요청(깨진 주소, 너무 긴 머리말)은 여기까지 오지 않는다.
 */
@Slf4j
@RestControllerAdvice
public class GlobalExceptionHandler {

    /** 429 를 받은 Unreal 이 다시 보낼 때까지 기다릴 초 (docs/dashboard/api.md 의 "429 QUEUE_FULL") */
    private static final String QUEUE_FULL_RETRY_AFTER_S = "5";

    @ExceptionHandler(ApiException.class)
    public ResponseEntity<ErrorResponse> handle(ApiException e) {
        HttpHeaders headers = new HttpHeaders();
        if (e.getCode() == ErrorCode.QUEUE_FULL) {
            headers.set(HttpHeaders.RETRY_AFTER, QUEUE_FULL_RETRY_AFTER_S);
        }
        return respond(e.getCode().status(), headers, e.getCode(), e.getMessage(), e.getField());
    }

    /** 주소의 order_id 나 job_id 가 UUID 모양이 아닐 때 */
    @ExceptionHandler(MethodArgumentTypeMismatchException.class)
    public ResponseEntity<ErrorResponse> handle(MethodArgumentTypeMismatchException e) {
        return handle(new ApiException(ErrorCode.INVALID_FIELD, "번호의 모양이 올바르지 않습니다.", e.getName()));
    }

    /** 더 자세한 처리기가 없는 모든 예외가 여기로 온다 */
    @ExceptionHandler(Exception.class)
    public ResponseEntity<ErrorResponse> handle(Exception e, HttpServletRequest request) {
        // Spring 이 4xx 로 정해 둔 예외는 번호와 머리말(405 의 Allow 등)을 그대로 둔다. 우리 ErrorResponse 와 이름이 같다
        if (e instanceof org.springframework.web.ErrorResponse known && known.getStatusCode().is4xxClientError()) {
            HttpStatusCode status = known.getStatusCode();
            ErrorCode code = status.value() == 404 ? ErrorCode.NOT_FOUND : ErrorCode.INVALID_FIELD;
            return respond(status, known.getHeaders(), code, messageOf(status), null);
        }
        // 보낸 쪽의 잘못이지만 위의 ErrorResponse 를 구현하지 않는 예외들
        if (e instanceof HttpMessageNotReadableException || e instanceof MultipartException) {
            return respond(HttpStatus.BAD_REQUEST, HttpHeaders.EMPTY, ErrorCode.INVALID_FIELD,
                    "요청 본문을 읽을 수 없습니다.", null);
        }
        if (isClientGone(e)) {
            log.info("답을 보내는 중에 상대가 연결을 끊었습니다. {} {}", request.getMethod(), request.getRequestURI());
            return null; // 받을 상대가 없다
        }
        log.error("예상하지 못한 오류. {} {}", request.getMethod(), request.getRequestURI(), e);
        return respond(ErrorCode.INTERNAL.status(), HttpHeaders.EMPTY, ErrorCode.INTERNAL,
                "서버에서 오류가 났습니다. 잠시 뒤 다시 시도해 주세요.", null);
    }

    /** 이 예외는 응답을 쓸 때만 난다. "Connection reset" 같은 문구로 가리면 DB 연결이 끊긴 오류까지 숨긴다 */
    private static boolean isClientGone(Throwable e) {
        for (Throwable cause = e; cause != null; cause = cause.getCause()) {
            if (cause instanceof AsyncRequestNotUsableException) {
                return true;
            }
        }
        return false;
    }

    private static String messageOf(HttpStatusCode status) {
        return switch (status.value()) {
            case 404 -> "없는 주소입니다.";
            case 405 -> "이 주소에서 쓸 수 없는 방식입니다.";
            case 406 -> "응답은 JSON으로만 줄 수 있습니다.";
            case 415 -> "받을 수 없는 Content-Type입니다.";
            default -> "요청을 처리할 수 없습니다.";
        };
    }

    /** Content-Type 을 직접 적는다. 적지 않으면 Accept 가 JSON 이 아닐 때 본문을 쓰지 못해 빈 500 이 나간다 */
    private static ResponseEntity<ErrorResponse> respond(
            HttpStatusCode status, HttpHeaders headers, ErrorCode code, String message, String field) {
        return ResponseEntity.status(status).headers(headers).contentType(MediaType.APPLICATION_JSON)
                .body(new ErrorResponse(code, message, field));
    }
}
