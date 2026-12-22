package titanic.preview.order.service;

import java.security.MessageDigest;
import java.security.NoSuchAlgorithmException;
import java.time.Instant;
import java.util.HexFormat;
import java.util.List;
import java.util.Optional;
import java.util.UUID;
import lombok.RequiredArgsConstructor;
import org.springframework.dao.DataIntegrityViolationException;
import org.springframework.stereotype.Service;
import org.springframework.transaction.annotation.Transactional;
import titanic.preview.common.ApiException;
import titanic.preview.common.ErrorCode;
import titanic.preview.job.repository.JobRepository;
import titanic.preview.order.dto.ActualRequest;
import titanic.preview.order.dto.OrderAccepted;
import titanic.preview.order.dto.OrderResult;
import titanic.preview.order.dto.OrderRow;
import titanic.preview.order.repository.OrderRepository;

@Service
@RequiredArgsConstructor
public class OrderService {

    private final OrderRepository orders;
    private final JobRepository jobs;
    private final OrderRequestParser parser;
    private final OrderCreator creator;

    /** 같은 키로 몇 번을 보내도 요청은 하나만 생긴다 */
    public OrderAccepted accept(String idempotencyKey, byte[] body) {
        String hash = sha256(body);
        Optional<OrderAccepted> existing = findExisting(idempotencyKey, hash);
        if (existing.isPresent()) {
            return existing.get();
        }
        try {
            return creator.create(idempotencyKey, hash, parser.parse(body));
        } catch (DataIntegrityViolationException e) {
            // 방금 확인할 때는 없었는데 그 사이 같은 키가 먼저 저장됐다. 이제는 찾을 수 있다.
            // 그래도 없으면 키가 겹친 것이 아니므로 원래 예외를 그대로 던진다
            return findExisting(idempotencyKey, hash).orElseThrow(() -> e);
        }
    }

    public OrderResult find(UUID orderId) {
        List<OrderRow> rows = orders.findRows(orderId);
        if (rows.isEmpty()) {
            throw orderNotFound();
        }
        return OrderResult.of(rows);
    }

    /**
     * 실제값은 한 번만 저장된다. 작업이 덜 끝났거나 고른 단계가 실패했어도 받는다.
     * Unreal 이 직접 잰 값이라 계산의 성공과 관계없고, Unreal 은 다시 보내지 않아 거절하면 값을 잃는다.
     */
    @Transactional
    public void recordActual(UUID orderId, byte[] body) {
        ActualRequest actual = parser.parseActual(body);
        if (orders.saveActual(orderId, actual.level().name(), actual.summary(), Instant.now()) == 1) {
            return;
        }
        // 바뀐 행이 0인 이유는 둘이다. 요청은 지우지 않으므로 저장한 뒤에 확인해도 답이 달라지지 않는다
        if (orders.existsById(orderId)) {
            throw new ApiException(ErrorCode.CONFLICT, "이미 실제값이 기록된 요청입니다.", null);
        }
        throw orderNotFound();
    }

    private static ApiException orderNotFound() {
        return new ApiException(ErrorCode.NOT_FOUND, "그런 번호의 요청이 없습니다.", "order_id");
    }

    private Optional<OrderAccepted> findExisting(String idempotencyKey, String hash) {
        return orders.findByIdempotencyKey(idempotencyKey).map(order -> {
            if (!order.getRequestHash().equals(hash)) {
                throw new ApiException(ErrorCode.CONFLICT,
                        "같은 Idempotency-Key로 다른 내용의 요청이 이미 있습니다.", "Idempotency-Key");
            }
            return OrderAccepted.of(order.getId(), jobs.findByOrderId(order.getId()));
        });
    }

    private static String sha256(byte[] body) {
        try {
            return HexFormat.of().formatHex(MessageDigest.getInstance("SHA-256").digest(body));
        } catch (NoSuchAlgorithmException e) {
            throw new IllegalStateException(e); // 모든 Java 에 SHA-256 이 있다
        }
    }
}
