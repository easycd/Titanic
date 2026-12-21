package titanic.preview.order.dto;

/** 검사를 마친 M1. body 는 저장할 JSON 글자({"yard", "events"})다 */
public record OrderRequest(int baseS, String body) {
}
