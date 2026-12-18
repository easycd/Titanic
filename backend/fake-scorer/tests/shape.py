"""응답이 명세 예시와 같은 모양인지 본다.

- 예시에 있는 칸(`_note` 제외)은 응답에도 있고, 형이 같아야 한다 (정수와 실수는 같은 수로 본다).
- 응답에만 있는 칸은 `extra` 로 허락한 것만 된다 (명세에서 "제안" 인 칸).
- 목록은 예시의 첫 항목을 본보기로 응답의 모든 항목을 본다.
- `nullable` 로 허락한 칸은 응답에서 null 이어도 된다 (api.md 에서 null 을 허용한 칸).
"""

from __future__ import annotations


def _kind(v) -> str:
    if v is None:
        return "null"
    if isinstance(v, bool):
        return "bool"
    if isinstance(v, (int, float)):
        return "number"
    if isinstance(v, str):
        return "str"
    if isinstance(v, list):
        return "list"
    if isinstance(v, dict):
        return "object"
    return type(v).__name__


def same_shape(example, actual, path: str = "$", extra: dict[str, set[str]] | None = None,
               optional: dict[str, set[str]] | None = None,
               nullable: dict[str, set[str]] | None = None) -> list[str]:
    """다른 곳을 글로 돌려준다. 빈 목록이면 같은 모양이다.

    extra: 경로 → 응답에만 있어도 되는 칸. optional: 경로 → 예시에 있어도 응답에 없어도 되는 칸.
    nullable: 경로 → 응답에서 null 이어도 되는 칸 (칸은 있어야 한다).
    경로의 목록 항목은 `[]` 로 적는다 (`$.moves[]`).
    """
    extra = extra or {}
    optional = optional or {}
    nullable = nullable or {}
    problems: list[str] = []
    ek, ak = _kind(example), _kind(actual)
    if ek != ak:
        return [f"{path}: 예시는 {ek}, 응답은 {ak}"]
    if ek == "object":
        for k, v in example.items():
            if k.startswith("_"):
                continue
            if k not in actual:
                if k not in optional.get(path, set()):
                    problems.append(f"{path}.{k}: 응답에 없다")
                continue
            if actual[k] is None and k in nullable.get(path, set()):
                continue
            problems += same_shape(v, actual[k], f"{path}.{k}", extra, optional, nullable)
        for k in actual:
            if k not in example and k not in extra.get(path, set()):
                problems.append(f"{path}.{k}: 명세 예시에 없는 칸")
    elif ek == "list" and example:
        for i, item in enumerate(actual):
            problems += same_shape(example[0], item, f"{path}[]", extra, optional, nullable)
            if problems:
                problems = [p.replace(f"{path}[]", f"{path}[{i}]", 1) for p in problems]
                break
    return problems
