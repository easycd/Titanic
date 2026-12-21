package titanic.preview.order.service;

import java.time.Instant;
import java.util.ArrayList;
import java.util.List;
import lombok.RequiredArgsConstructor;
import org.springframework.stereotype.Service;
import org.springframework.transaction.annotation.Transactional;
import titanic.preview.common.ApiException;
import titanic.preview.common.ErrorCode;
import titanic.preview.common.Level;
import titanic.preview.job.entity.Attempt;
import titanic.preview.job.entity.Job;
import titanic.preview.job.repository.AttemptRepository;
import titanic.preview.job.repository.JobRepository;
import titanic.preview.job.service.JobProperties;
import titanic.preview.order.dto.OrderAccepted;
import titanic.preview.order.dto.OrderRequest;
import titanic.preview.order.entity.Order;
import titanic.preview.order.repository.OrderRepository;

/**
 * 요청 1개, 작업 4개, 시도 4개를 한 트랜잭션으로 만든다.
 * OrderService 와 나눈 이유: 키가 겹쳐 실패하면 이 트랜잭션은 통째로 버려지므로, 다시 찾는 일은 바깥에서 해야 한다.
 * 같은 클래스 안에서 부르면 @Transactional 이 걸리지 않는 것도 피한다.
 */
@Service
@RequiredArgsConstructor
public class OrderCreator {

    private final OrderRepository orders;
    private final JobRepository jobs;
    private final AttemptRepository attempts;
    private final JobProperties properties;

    @Transactional
    public OrderAccepted create(String idempotencyKey, String requestHash, OrderRequest request) {
        // 동시에 온 요청끼리는 서로의 줄을 못 세어 상한을 조금 넘을 수 있다. 서버를 지키는 값이라 정확히 맞추려고 잠그지는 않는다
        if (attempts.countQueued() + Level.values().length > properties.queueMax()) {
            throw new ApiException(ErrorCode.QUEUE_FULL, "계산 대기 줄이 찼습니다. 잠시 후 다시 보내 주세요.", null);
        }

        Instant now = Instant.now();
        // 바로 INSERT 를 보내서, 키가 겹치면 작업을 만들기 전에 여기서 예외가 나게 한다
        Order order = orders.saveAndFlush(
                new Order(idempotencyKey, requestHash, request.baseS(), request.body(), now));

        List<Job> created = new ArrayList<>();
        for (Level level : Level.values()) {
            Job job = jobs.save(new Job(order.getId(), level));
            attempts.save(new Attempt(job.getId(), 1, now));
            created.add(job);
        }
        return OrderAccepted.of(order.getId(), created);
    }
}
