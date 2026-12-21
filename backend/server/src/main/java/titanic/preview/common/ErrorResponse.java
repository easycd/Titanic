package titanic.preview.common;

/** 오류 본문 (명세 3절). field 는 가리킬 칸이 없으면 null */
public record ErrorResponse(ErrorCode code, String message, String field) {
}
