"""시험용 설정: 지연, 503/500 을 항상 또는 확률로."""

from __future__ import annotations

import time

import app.main as main


def test_always_503(client, m3, m7, monkeypatch):
    monkeypatch.setenv("FAKE_FAIL_STATUS", "503")
    assert client.post("/evaluate", json=m3).status_code == 503
    assert client.post("/recommend", json=m7).status_code == 503
    assert client.get("/health").status_code == 200


def test_always_500(client, m3, monkeypatch):
    monkeypatch.setenv("FAKE_FAIL_STATUS", "500")
    r = client.post("/evaluate", json=m3)
    assert r.status_code == 500
    assert r.json()["code"] == "INTERNAL"


def test_rate_zero_never_fails(client, m3, monkeypatch):
    monkeypatch.setenv("FAKE_FAIL_STATUS", "503")
    monkeypatch.setenv("FAKE_FAIL_RATE", "0")
    assert client.post("/evaluate", json=m3).status_code == 200


def test_rate_half_fails_sometimes(client, m3, monkeypatch):
    monkeypatch.setenv("FAKE_FAIL_STATUS", "503")
    monkeypatch.setenv("FAKE_FAIL_RATE", "0.5")
    main._rng.seed(1)
    codes = [client.post("/evaluate", json=m3).status_code for _ in range(40)]
    assert set(codes) == {200, 503}


def test_fail_only_some_levels(client, m3, monkeypatch):
    monkeypatch.setenv("FAKE_FAIL_STATUS", "500")
    monkeypatch.setenv("FAKE_FAIL_LEVELS", "LARGE")
    assert client.post("/evaluate", json=dict(m3, level="LARGE")).status_code == 500
    assert client.post("/evaluate", json=dict(m3, level="MEDIUM")).status_code == 200


def test_fail_only_some_paths(client, m3, m7, monkeypatch):
    monkeypatch.setenv("FAKE_FAIL_STATUS", "503")
    monkeypatch.setenv("FAKE_FAIL_PATHS", "recommend")
    assert client.post("/evaluate", json=m3).status_code == 200
    assert client.post("/recommend", json=m7).status_code == 503


def test_delay(client, m3, monkeypatch):
    monkeypatch.setenv("FAKE_DELAY_S", "0.3")
    t = time.perf_counter()
    r = client.post("/evaluate", json=m3)
    assert time.perf_counter() - t >= 0.3
    assert r.json()["elapsed_ms"] >= 300


def test_token_checked_before_faults(client, m3, monkeypatch):
    monkeypatch.setenv("SCORER_TOKEN", "t")
    monkeypatch.setenv("FAKE_FAIL_STATUS", "503")
    assert client.post("/evaluate", json=m3).status_code == 401
