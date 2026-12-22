package titanic.preview.job.dto;

import java.util.UUID;
import titanic.preview.common.Level;
import titanic.preview.job.entity.AttemptStatus;

/** 작업과 그 마지막 시도의 상태. summary 는 JSON 글자이고 DONE 이 아니면 null */
public interface LastAttempt {

    UUID getJobId();

    Level getLevel();

    int getAttemptNo();

    AttemptStatus getStatus();

    String getSummary();
}
