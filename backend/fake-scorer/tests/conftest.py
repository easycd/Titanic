"""공통 준비.

명세 예시(M3, M4, M7, M8)는 이 브랜치에 복사하지 않고 읽어 온다. 찾는 차례:
1. 환경변수 SPEC_EXAMPLES_DIR 의 폴더
2. 작업 폴더의 docs/specs/examples/ (PR #4 가 develop 에 합쳐진 뒤)
3. git 의 SPEC_REF (쉼표로 여럿, 기본 `origin/docs/specs,e84707b`) 에서 `git show`
셋 다 없으면 그 테스트를 건너뛴다. `git fetch origin` 을 하면 3 이 된다.
"""

from __future__ import annotations

import json
import os
import subprocess
from pathlib import Path

import pytest
from fastapi.testclient import TestClient

from app.main import app, get_yard

HERE = Path(__file__).resolve().parent
REPO = HERE.parents[2]
SPEC_PATH = "docs/specs/examples"
ENV_KEYS = ["SCORER_TOKEN", "FAKE_DELAY_S", "FAKE_FAIL_STATUS", "FAKE_FAIL_RATE", "FAKE_FAIL_PATHS",
            "FAKE_FAIL_LEVELS", "FAKE_LARGE_MAX_EXTRA", "FAKE_LOAD_RATE_PER_H"]


def _from_git(name: str) -> dict | None:
    refs = os.environ.get("SPEC_REF", "origin/docs/specs,e84707b").split(",")
    for ref in (r.strip() for r in refs if r.strip()):
        try:
            out = subprocess.run(["git", "-C", str(REPO), "show", f"{ref}:{SPEC_PATH}/{name}"],
                                 capture_output=True, check=True, timeout=30)
        except (OSError, subprocess.SubprocessError):
            continue
        return json.loads(out.stdout.decode("utf-8"))
    return None


def load_spec_example(name: str) -> dict:
    env_dir = os.environ.get("SPEC_EXAMPLES_DIR")
    for folder in ([Path(env_dir)] if env_dir else []) + [REPO / SPEC_PATH]:
        p = folder / name
        if p.is_file():
            return json.loads(p.read_text(encoding="utf-8"))
    data = _from_git(name)
    if data is None:
        pytest.skip(f"명세 예시 {name} 를 찾지 못했다. `git fetch origin` 으로 PR #4 브랜치(docs/specs)를 받거나 "
                    f"SPEC_EXAMPLES_DIR 을 지정한다")
    return data


def load_dashboard_example(name: str) -> dict:
    return json.loads((REPO / "docs" / "dashboard" / "examples" / name).read_text(encoding="utf-8"))


@pytest.fixture(autouse=True)
def clean_env(monkeypatch):
    """시험용 환경변수가 밖에서 들어와 결과를 바꾸지 않게 한다."""
    for k in ENV_KEYS:
        monkeypatch.delenv(k, raising=False)


@pytest.fixture(scope="session")
def client() -> TestClient:
    return TestClient(app)


@pytest.fixture(scope="session")
def yard():
    y = get_yard()
    if y is None:
        pytest.skip("unreal/Content/Data/layout.json 이 없다 (LAYOUT_JSON 확인)")
    return y


@pytest.fixture(scope="session")
def m3() -> dict:
    return load_spec_example("M3-evaluate-request.json")


@pytest.fixture(scope="session")
def m4() -> dict:
    return load_spec_example("M4-evaluate-response.json")


@pytest.fixture(scope="session")
def m7() -> dict:
    return load_spec_example("M7-recommend-request.json")


@pytest.fixture(scope="session")
def m8() -> dict:
    return load_spec_example("M8-recommend-response.json")
