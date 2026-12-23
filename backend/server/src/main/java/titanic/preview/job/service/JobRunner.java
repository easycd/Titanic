package titanic.preview.job.service;

import java.util.Optional;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;
import java.util.concurrent.TimeUnit;
import lombok.RequiredArgsConstructor;
import lombok.extern.slf4j.Slf4j;
import org.springframework.context.SmartLifecycle;
import org.springframework.stereotype.Component;
import titanic.preview.job.dto.JobWork;
import org.springframework.scheduling.annotation.Scheduled;

/**
 * 일꾼 스레드를 JOB_MAX_CONCURRENCY 개 띄운다. 일꾼마다 "하나 꺼내기 → 계산"을 되풀이한다.
 * 줄은 메모리가 아니라 DB(attempts)에 있어서 서버가 꺼졌다 켜져도 QUEUED 는 남는다.
 */
@Slf4j
@Component
@RequiredArgsConstructor
public class JobRunner implements SmartLifecycle {

    /** 줄이 비었거나 DB 오류가 났을 때 다시 볼 때까지 쉬는 시간 (가정한 값) */
    private static final long IDLE_MS = 500;

    private final JobService jobs;
    private final JobProcessor processor;
    private final JobProperties properties;

    private volatile boolean running;
    private ExecutorService workers;

    @Override
    public void start() {
        int interrupted = jobs.interruptLeftovers();
        if (interrupted > 0) {
            log.warn("지난번에 돌다가 만 시도 {}개를 INTERRUPTED 로 바꿨습니다", interrupted);
        }
        running = true;
        workers = Executors.newFixedThreadPool(properties.maxConcurrency(), Thread.ofPlatform().name("job-", 1).factory());
        for (int i = 0; i < properties.maxConcurrency(); i++) {
            workers.execute(this::loop);
        }
    }

    /** 계산은 길 수 있어 끝나기를 기다리지 않고 끊는다. 돌던 시도는 RUNNING 으로 남았다가 다음에 켜질 때 정리된다 */
    @Override
    public void stop() {
        running = false;
        workers.shutdownNow();
        try {
            if (!workers.awaitTermination(5, TimeUnit.SECONDS)) {
                log.warn("일꾼이 5초 안에 멈추지 않았습니다");
            }
        } catch (InterruptedException e) {
            Thread.currentThread().interrupt();
        }
    }

    @Override
    public boolean isRunning() {
        return running;
    }

    /** 작은 값일수록 먼저 켜지고 나중에 꺼진다. 웹 서버보다 먼저 켜져 정리를 마치고, 새 요청을 막은 뒤에 꺼진다 */
    @Override
    public int getPhase() {
        return 0;
    }

    private void loop() {
        while (running) {
            try {
                Optional<JobWork> work = jobs.claimNext();
                if (work.isPresent()) {
                    processor.process(work.get());
                    continue;
                }
            } catch (RuntimeException e) {
                // DB 가 잠깐 멈춰도 일꾼은 죽지 않는다. 돌아오면 사람 손 없이 이어서 돈다
                if (running) {
                    log.error("일꾼 오류. 잠시 뒤 다시 합니다", e);
                }
            }
            try {
                Thread.sleep(IDLE_MS);
            } catch (InterruptedException e) {
                return; // stop() 이 깨웠다
            }
        }
    }

    /** 30초마다 오래된 RUNNING 을 정리한다. DB 가 끊겨 있으면 이번엔 실패하고 다음에 다시 한다 */
    @Scheduled(fixedDelay = 30_000)
    public void sweepStale() {
        try {
            int n = jobs.interruptStale();
            if (n > 0) {
                log.warn("오래 멈춘 시도 {}개를 INTERRUPTED 로 바꿨습니다", n);
            }
        } catch (RuntimeException e) {
            log.error("멈춘 시도 정리 실패. 다음에 다시 합니다", e);
        }
    }
}
