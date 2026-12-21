package titanic.preview.order.dto;

import java.util.UUID;

/** 같은 키의 요청이 있는지 볼 때 쓰는 두 칸. 1~2 MB 인 request_body 를 읽지 않으려고 따로 둔다 */
public interface OrderKey {

    UUID getId();

    String getRequestHash();
}
