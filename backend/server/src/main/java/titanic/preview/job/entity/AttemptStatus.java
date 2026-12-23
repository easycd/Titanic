package titanic.preview.job.entity;

import java.util.Collection;

/** 시도의 상태. QUEUED → RUNNING → DONE 또는 FAILED 로 바뀌고, 끝나기 전에는 CANCELLED 로도 바뀐다 */
public enum AttemptStatus {
    QUEUED, RUNNING, DONE, FAILED, CANCELLED;

    /**
     * 작업마다 마지막 시도의 상태로 요청의 상태를 정한다.
     * 하나라도 안 끝났으면 RUNNING, 다 끝났는데 취소가 있으면 CANCELLED, 나머지는 실패가 섞여도 DONE 이다.
     */
    public static AttemptStatus ofOrder(Collection<AttemptStatus> jobs) {
        if (jobs.contains(QUEUED) || jobs.contains(RUNNING)) {
            return RUNNING;
        }
        return jobs.contains(CANCELLED) ? CANCELLED : DONE;
    }
}
