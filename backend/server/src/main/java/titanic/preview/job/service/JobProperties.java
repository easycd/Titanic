package titanic.preview.job.service;

import jakarta.validation.constraints.Min;
import org.springframework.boot.context.properties.ConfigurationProperties;
import org.springframework.validation.annotation.Validated;

/** 동시에 돌리는 작업 수와 기다리는 작업의 상한 */
@Validated
@ConfigurationProperties("preview.job")
public record JobProperties(@Min(1) int maxConcurrency, @Min(1) int queueMax) {
}
