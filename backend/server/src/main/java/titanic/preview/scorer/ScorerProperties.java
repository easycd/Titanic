package titanic.preview.scorer;

import jakarta.validation.constraints.Min;
import jakarta.validation.constraints.NotBlank;
import org.springframework.boot.context.properties.ConfigurationProperties;
import org.springframework.validation.annotation.Validated;

/** 계산 서버 주소와 제한 시간. token 이 비어 있으면 머리말을 붙이지 않는다 */
@Validated
@ConfigurationProperties("preview.scorer")
public record ScorerProperties(@NotBlank String url, @Min(1) int timeoutSeconds, String token) {
}
