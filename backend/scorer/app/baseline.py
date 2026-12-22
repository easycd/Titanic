"""무대응(NONE) 계산을 한 주문의 단계들이 나눠 쓴다.

서버는 한 주문의 네 단계를 따로 부른다(M3). SMALL·MEDIUM·LARGE 는 기본 주차 조 수(detail.reserve)를 알려고
무대응을 한 번 돌리는데, B1 끝까지 폐쇄에서 한 번에 약 1초라(연창 측정, #19 리뷰) 단계마다 다시 돌리지 않게 한다.
대응안 생성(planner)도 무대응이 필요하면 none_detail 을 부르면 된다.

열쇠는 단계(level)와 job_id 를 뺀 요청 전체다. 같은 시각에 두 단계가 함께 오면 둘 다 계산할 수 있지만 결과는 같다.
"""
from __future__ import annotations

import hashlib
import json
import threading
from collections import OrderedDict

KEEP = 16                                   # 최근 주문 몇 개까지 남길지. 동시 주문이 많지 않다 (큐 상한, backend.md)
_cache: OrderedDict[str, tuple] = OrderedDict()
_lock = threading.Lock()


def _key(body: dict) -> str:
    rest = {k: v for k, v in body.items() if k not in ("level", "job_id")}
    return hashlib.sha1(json.dumps(rest, sort_keys=True, ensure_ascii=False).encode("utf-8")).hexdigest()


def none_result(body: dict, plan, yard, evaluate) -> tuple:
    """무대응으로 돌린 (summary, detail). evaluate 는 simple_model.evaluate."""
    key = _key(body)
    with _lock:
        if key in _cache:
            _cache.move_to_end(key)
            return _cache[key]
    out = evaluate(dict(body, level="NONE"), plan, yard=yard)
    with _lock:
        _cache[key] = out
        while len(_cache) > KEEP:
            _cache.popitem(last=False)
    return out


def clear() -> None:
    with _lock:
        _cache.clear()
