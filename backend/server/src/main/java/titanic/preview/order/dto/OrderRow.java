package titanic.preview.order.dto;

import java.util.UUID;
import titanic.preview.common.FailureReason;
import titanic.preview.common.Level;
import titanic.preview.job.entity.AttemptStatus;

/** 결과 조회 질의의 한 줄. 요청의 칸은 네 줄에 똑같이 되풀이된다. actualSummary, summary, assignments, moves, robots 는 JSON 글자다 */
public interface OrderRow {

    UUID getOrderId();

    int getBaseS();

    Level getRecommendedLevel();

    String getRecommendationReason();

    Level getActualLevel();

    String getActualSummary();

    UUID getJobId();

    Level getLevel();

    AttemptStatus getStatus();

    FailureReason getFailureReason();

    String getSummary();

    String getAssignments();

    String getMoves();

    String getRobots();
}
