package titanic.preview.order.dto;

import titanic.preview.common.Level;

/** 검사를 마친 M6. summary 는 저장할 JSON 글자다 */
public record ActualRequest(Level level, String summary) {
}
