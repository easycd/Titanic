package titanic.preview.job.entity;

/** 시도의 상태. QUEUED → RUNNING → DONE 또는 FAILED 로만 바뀐다 */
public enum AttemptStatus {
    QUEUED, RUNNING, DONE, FAILED
}
