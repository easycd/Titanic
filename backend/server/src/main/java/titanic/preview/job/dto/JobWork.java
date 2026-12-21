package titanic.preview.job.dto;

import java.util.UUID;
import titanic.preview.common.Level;

/** 줄에서 꺼낸 시도 하나와, 계산 요청(M3)을 만드는 데 필요한 값. yard 와 events 는 JSON 글자다 */
public interface JobWork {

    Long getAttemptId();

    UUID getJobId();

    UUID getOrderId();

    Level getLevel();

    int getBaseS();

    String getYard();

    String getEvents();
}
