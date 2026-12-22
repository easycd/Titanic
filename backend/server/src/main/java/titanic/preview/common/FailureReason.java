package titanic.preview.common;

/** 작업이 실패한 이유 (명세 7절) */
public enum FailureReason {
    TIMEOUT, SCORER_UNREACHABLE, SCORER_ERROR, INTERRUPTED
}
