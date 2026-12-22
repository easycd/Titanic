package titanic.preview.job.service;

import io.micrometer.core.instrument.Gauge;
import io.micrometer.core.instrument.MeterRegistry;
import org.springframework.stereotype.Component;
import titanic.preview.job.repository.AttemptRepository;

@Component
public class JobMetrics {

    public JobMetrics(MeterRegistry registry, AttemptRepository attempts) {
        Gauge.builder("preview.jobs.queued", attempts, AttemptRepository::countQueued)
                .description("대기 중인 계산 시도 수")
                .register(registry);
    }
}