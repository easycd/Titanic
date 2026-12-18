// 예시 JSON 으로 만든 HTML 과 CSV 를 확인한다.
//   dashboard 예시: docs/dashboard/examples/order_result.json, actual.json (develop 에 있다)
//   명세 예시: docs/specs/examples/M5-order-result.json, M6-actual.json (PR #4. 브랜치에 복사하지 않고 git 에서 읽는다)
//   재배치와 칸 배정 CSV 는 docs/dashboard/api.md 의 "재배치 moves[] 와 칸 배정 assignments[]" 기준

import { test } from 'node:test';
import assert from 'node:assert/strict';
import { execFileSync } from 'node:child_process';
import { existsSync, readFileSync } from 'node:fs';
import { dirname, join } from 'node:path';
import { fileURLToPath } from 'node:url';

import {
  buildReport, comparisonRows, formatClock, formatDuration, formatKm, headlineCards, reportModel, ReportError,
} from '../src/report.js';

const HERE = dirname(fileURLToPath(import.meta.url));
const REPO = join(HERE, '..', '..', '..');
const dashboard = (name) => JSON.parse(readFileSync(join(REPO, 'docs', 'dashboard', 'examples', name), 'utf8'));

/** 명세 예시. SPEC_EXAMPLES_DIR → 작업 폴더의 docs/specs/examples → git 의 SPEC_REF(기본 origin/docs/specs, e84707b) */
function spec(name) {
  const dirs = [process.env.SPEC_EXAMPLES_DIR, join(REPO, 'docs', 'specs', 'examples')].filter(Boolean);
  for (const d of dirs) {
    if (existsSync(join(d, name))) return JSON.parse(readFileSync(join(d, name), 'utf8'));
  }
  for (const ref of (process.env.SPEC_REF || 'origin/docs/specs,e84707b').split(',')) {
    try {
      const out = execFileSync('git', ['-C', REPO, 'show', `${ref.trim()}:docs/specs/examples/${name}`],
        { stdio: ['ignore', 'pipe', 'ignore'] });
      return JSON.parse(out.toString('utf8'));
    } catch { /* 다음 ref */ }
  }
  return null;
}

const ORDER = dashboard('order_result.json');
const ACTUAL = dashboard('actual.json');
const clone = (o) => JSON.parse(JSON.stringify(o));
const text = (html) => html.replace(/<[^>]+>/g, ' ').replace(/\s+/g, ' ');
const parseCsv = (csv) => csv.trimEnd().split('\n').map((l) => l.split(','));
const withAssignments = (list) => { const o = clone(ORDER); o.jobs[2].assignments = list; return o; };

// ---------------------------------------------------------------- 값 다듬기

test('시각과 길이를 화면 문구로', () => {
  assert.equal(formatClock(138730), 'D+1 14:32');            // backend.md 의 예
  assert.equal(formatClock(158400), 'D+1 20:00');
  assert.equal(formatClock(0), 'D+0 00:00');
  assert.equal(formatDuration(8640), '2시간 24분');
  assert.equal(formatDuration(11400), '3시간 10분');
  assert.equal(formatDuration(3600), '1시간');
  assert.equal(formatDuration(-660), '11분');
  assert.equal(formatKm(412000), '412 km');
  assert.equal(formatKm(-7000), '7 km');
  assert.equal(formatKm(2500), '2.5 km');
  assert.equal(formatDuration(undefined), '-');
});

// ---------------------------------------------------------------- HTML (dashboard 예시)

test('HTML: 큰 숫자와 비교표 (숫자는 f4_summary.html, 배치는 결과 보고서 시안)', () => {
  const { html } = buildReport(ORDER, ACTUAL, { generatedAt: '2026-12-18T00:00:00Z' });
  const t = text(html);
  assert.match(html, /^<!doctype html>/);
  assert.match(html, /<title>결과 보고서 · 6f1c2a9e-0000-4000-8000-000000000001<\/title>/);
  assert.match(t, /결과 보고서 중간 대응안 실행 결과와 예측값 비교 기준 시각 D\+1 14:32 선택한 대응안 중간 추천 대응안 중간 요청 ID 6f1c2a9e-0000-4000-8000-000000000001/);
  // 큰 숫자: 배 출항(실제 출항 시각과 계획과의 차이), 단축 시간, 재배치 차량
  assert.match(t, /S1 출항 결과 정시 출항 D\+1 19:55 출항 · 계획 시각보다 5분 빠름 무대응 시 2시간 10분 지연/);
  assert.match(t, /선적 소요 시간 단축 무대응 대비 · 예측 2시간 24분 2시간 21분 재배치 차량 예측 214대 212대/);

  // 큰 숫자 세 개 (f4: 단축 시간, S1 출항, 재배치 차량)
  assert.deepEqual(headlineCards(reportModel(ORDER, ACTUAL)), [
    { label: '단축 시간', value: '2시간 21분', sub: '예측 2시간 24분' },
    { label: 'S1 출항', value: '정시 출항', sub: '무대응 시 2시간 10분 지연' },
    { label: '재배치 차량', value: '212대', sub: '예측 214대' },
  ]);

  // 표 머리 (f4 의 차례, 미대응 → 무대응)
  const heads = [...html.matchAll(/<th[^>]*>([^<]*)<\/th>/g)].map((m) => m[1]);
  assert.deepEqual(heads.slice(0, 6), ['지표', '무대응', '예측값', '실제값', '예측 오차', '무대응 대비']);

  // 표 줄: f4 의 숫자와 같다 (선적 완료 시각은 데이터에 없어 선적 소요 시간으로)
  const rows = comparisonRows(reportModel(ORDER, ACTUAL)).map((r) => [r.label, ...r.values.map((v) => v.text), r.error, r.vsNone]);
  assert.deepEqual(rows, [
    ['선적 소요 시간', '13시간 8분', '10시간 44분', '10시간 47분', '+3분', '2시간 21분 단축'],
    ['S1 출항 (계획 D+1 20:00)', 'D+1 22:10 · 지연', 'D+1 19:52 · 정시', 'D+1 19:55 · 정시', '+3분', '2시간 15분 단축'],
    ['S2 출항 (계획 D+2 06:00)', '정시', '정시', '정시', '동일', '동일'],
    ['재배치 차량', '0대', '214대', '212대', '\u22122대', '+212대'],
    ['AMR 작업 시간', '0', '3시간 10분', '3시간 21분', '+11분', '+3시간 21분'],
    ['옮겨 세움', '285회', '44회', '41회', '\u22123회', '\u2212244회'],
    ['AMR 이동 거리', '412 km', '325 km', '318 km', '\u22127 km', '\u221294 km'],
  ]);
  assert.match(html, /<td>S1 출항<span class="time-plan">계획 D\+1 20:00<\/span><\/td>/);
  assert.match(html, /<td class="quiet bad">D\+1 22:10 · 지연<\/td>/);
  assert.match(html, /<td class="actual ok">D\+1 19:55 · 정시<\/td>/);
  // 무대응 대비: 좋아진 것은 녹색, 비용(재배치 차량, AMR 작업 시간)은 칠하지 않는다, 같으면 옅게
  assert.deepEqual(comparisonRows(reportModel(ORDER, ACTUAL)).map((r) => r.vsNoneTone),
    ['positive', 'positive', '', '', '', 'positive', 'positive']);
  assert.match(html, /<td class="positive">2시간 21분 단축<\/td>/);
  assert.match(html, /<td class="quiet">동일<\/td><td class="quiet">동일<\/td>/);
  assert.match(html, /<td>\+212대<\/td>/);
});

test('HTML: 배 출항 설명은 데이터에서 만든다 (늦으면 지연, 실제값 기록 전이면 예측 시각)', () => {
  const late = clone(ACTUAL);
  late.summary.ships[0].expected_s = late.summary.ships[0].planned_s + 600;
  late.summary.ships[0].on_time = false;
  assert.match(text(buildReport(ORDER, late).html), /S1 출항 결과 지연 출항 D\+1 20:10 출항 · 계획 시각보다 10분 지연/);
  const before = text(buildReport({ ...clone(ORDER), actual: null }).html);
  assert.match(before, /중간 대응안의 예측값 \(실제값 기록 전\)/);
  assert.match(before, /S1 출항 결과 기록 전 예측 D\+1 19:52 출항 무대응 시 2시간 10분 지연/);
});

test('HTML: 생산계획 수정과 재배치 목록', () => {
  const { html } = buildReport(ORDER, ACTUAL);
  const t = text(html);
  assert.match(t, /생산계획 수정 1대 순번 VIN 배정 칸 - KMTGV9EA1TU005530 B3-120-7/);
  assert.match(t, /재배치 목록 2대 순서 VIN 지금 칸 옮길 칸 1 KMTGV9EA7TU004821 A4-012-3 A5-031-1 2 KMHKN81AXTU001133 A4-012-4 A5-031-2/);
});

test('HTML: 쓰지 않는 말이 없다 (docs/dashboard/README.md 의 화면 문구)', () => {
  const t = text(buildReport(ORDER, ACTUAL).html);
  for (const word of ['미대응', '재이동', '주차면', '차례 어김', '절약 시간', '대응안 1', '2단계', '제때', '늦음', '예상']) {
    assert.ok(!t.includes(word), `${word} 가 들어 있다`);
  }
});

test('HTML: 한 장으로 열린다 (밖의 파일, 스크립트 없음)', () => {
  const { html } = buildReport(ORDER, ACTUAL);
  assert.doesNotMatch(html, /<script|<link|src=|https?:\/\//i);
});

test('HTML: 받은 값의 태그는 글자로 나온다', () => {
  const order = clone(ORDER);
  order.order_id = '<script>alert(1)</script>';
  order.jobs[2].moves[0].vin = '"><img onerror=x>';
  const { html } = buildReport(order, ACTUAL);
  assert.doesNotMatch(html, /<script>alert|<img/);
  assert.match(html, /&lt;script&gt;alert\(1\)&lt;\/script&gt;/);
});

test('같은 입력에 같은 결과', () => {
  assert.deepEqual(buildReport(ORDER, ACTUAL, { generatedAt: 'x' }), buildReport(clone(ORDER), clone(ACTUAL), { generatedAt: 'x' }));
});

// ---------------------------------------------------------------- CSV (dashboard 예시)

test('CSV: comparison.csv 는 소문자와 밑줄 칸, 원래 단위의 값', () => {
  const rows = parseCsv(buildReport(ORDER, ACTUAL).files['comparison.csv']);
  assert.deepEqual(rows[0], ['metric', 'ship', 'none', 'predicted', 'actual', 'error', 'vs_none']);
  const by = Object.fromEntries(rows.slice(1).map((r) => [`${r[0]}/${r[1]}`, r.slice(2)]));
  assert.deepEqual(by['load_time_s/'], ['47270', '38630', '38790', '160', '-8480']);
  assert.deepEqual(by['moved/'], ['0', '214', '212', '-2', '212']);
  assert.deepEqual(by['amr_distance_m/'], ['412000', '325000', '318000', '-7000', '-94000']);
  assert.deepEqual(by['expected_s/S1'], ['166200', '157920', '158100', '180', '-8100']);
  assert.deepEqual(by['on_time/S1'], ['false', 'true', 'true', '', '']);
  assert.deepEqual(by['planned_s/S2'], ['194400', '194400', '194400', '', '']);
  for (const name of rows[0]) assert.match(name, /^[a-z][a-z0-9_]*$/);
});

test('CSV: 생산계획 수정은 api.md 의 assignments[].vin 또는 seq, slot (parking_assignment.csv 와 같은 내용)', () => {
  const csv = (list) => buildReport(withAssignments(list), ACTUAL).files['assignments.csv'];
  // dashboard 예시: vin 만 있다
  assert.equal(buildReport(ORDER, ACTUAL).files['assignments.csv'], 'vin,slot\nKMTGV9EA1TU005530,B3-120-7\n');
  // seq 만 있으면 seq,slot (docs/simulation.md 의 다른 제목)
  assert.equal(csv([{ seq: 1006, slot: 'B4-012-8' }, { seq: 1007, slot: 'B4-013-8' }]), 'seq,slot\n1006,B4-012-8\n1007,B4-013-8\n');
  // 섞여 있으면 둘 다 둔다. 둘 다 있는 차는 vin 을 쓴다
  assert.equal(csv([{ vin: 'V1', seq: 1, slot: 'A1-001-1' }, { seq: 2, slot: 'A1-001-2' }]), 'vin,seq,slot\nV1,1,A1-001-1\n,2,A1-001-2\n');
  assert.equal(csv([]), 'vin,slot\n');
});

test('CSV: 재배치 목록은 api.md 의 moves[] 그대로 order, vin, from_slot, to_slot, order 순서', () => {
  assert.equal(buildReport(ORDER, ACTUAL).files['moves.csv'],
    'order,vin,from_slot,to_slot\n1,KMTGV9EA7TU004821,A4-012-3,A5-031-1\n2,KMHKN81AXTU001133,A4-012-4,A5-031-2\n');
  const order = clone(ORDER);
  order.jobs[2].moves.reverse();                     // 받은 차례가 뒤섞여 있어도 order 순서로
  assert.match(buildReport(order, ACTUAL).files['moves.csv'], /^order,vin,from_slot,to_slot\n1,KMTGV9EA7TU004821,/);
});

test('CSV: 생산계획 수정 CSV 는 Unreal 의 배치 결과 읽기로 읽힌다 (열 이름으로 찾고, vin 이 비면 seq)', () => {
  // unreal/Source/Titanic/Core/TwinPlan.cpp 의 FSlotAssignment::Parse 와 같은 규칙
  const unrealRead = (csv) => {
    const [head, ...rows] = parseCsv(csv);
    const names = head.map((h) => h.trim().toLowerCase());
    const cv = names.indexOf('vin'); const cs = names.indexOf('seq'); const cl = names.indexOf('slot');
    assert.ok(cl >= 0 && (cv >= 0 || cs >= 0), 'slot 열과, seq 나 vin 열이 있어야 한다');
    const slots = new Set();
    return rows.map((r) => {
      const slot = r[cl]; const key = (cv >= 0 && r[cv]) || (cs >= 0 && r[cs]);
      assert.ok(key, '차를 가리키는 seq 나 vin 이 비었다');
      assert.ok(!slots.has(slot), '같은 칸을 두 번 썼다');
      slots.add(slot);
      return [key, slot];
    });
  };
  assert.deepEqual(unrealRead(buildReport(ORDER, ACTUAL).files['assignments.csv']), [['KMTGV9EA1TU005530', 'B3-120-7']]);
  const mixed = withAssignments([{ vin: 'V1', slot: 'A1-001-1' }, { seq: 2, slot: 'A1-001-2' }]);
  assert.deepEqual(unrealRead(buildReport(mixed, ACTUAL).files['assignments.csv']), [['V1', 'A1-001-1'], ['2', 'A1-001-2']]);
});

test('CSV: 쉼표나 따옴표가 든 값은 따옴표로 감싼다', () => {
  const order = clone(ORDER);
  order.jobs[2].moves[0].vin = 'A,"B"';
  assert.match(buildReport(order, ACTUAL).files['moves.csv'], /^1,"A,""B""",A4-012-3/m);
});

// ---------------------------------------------------------------- 실제값 기록 전, 모자란 입력

test('실제값은 결과 조회 응답의 actual 칸에서도 읽는다 (지우 님 안내: GET /api/orders/{order_id} 에 actual)', () => {
  const embedded = { ...clone(ORDER), actual: clone(ACTUAL) };
  assert.deepEqual(buildReport(embedded).model, buildReport(ORDER, ACTUAL).model);
  // 두 번째 인자가 있으면 그것이 먼저다
  assert.equal(buildReport({ ...clone(ORDER), actual: null }, ACTUAL).model.actual.moved, 212);
});

test('actual 이 null 이면 "실제값 기록 전"으로 그리고, 화면은 그대로 나온다', () => {
  for (const order of [{ ...clone(ORDER), actual: null }, clone(ORDER)]) {     // null, 칸이 아예 없음
    const { html, files, model } = buildReport(order);
    const t = text(html);
    assert.equal(model.actual, null);
    assert.equal(model.level, 'MEDIUM');                                         // 추천 단계로 그린다
    assert.match(t, /실제값 기록 전/);
    assert.deepEqual(headlineCards(model).map((c) => [c.label, c.value, c.sub]), [
      ['단축 시간', '기록 전', '예측 2시간 24분'],
      ['S1 출항', '기록 전', '무대응 시 2시간 10분 지연'],
      ['재배치 차량', '기록 전', '예측 214대'],
    ]);
    const rows = comparisonRows(model);
    assert.equal(rows.length, 7);
    assert.ok(rows.every((r) => r.values[2].text === '기록 전' && r.error === '-' && r.vsNone === '-'));
    assert.match(t, /재배치 목록 2대/);                                          // 예측 목록은 그대로 보인다
    const load = parseCsv(files['comparison.csv']).find((r) => r[0] === 'load_time_s');
    assert.deepEqual(load.slice(2), ['47270', '38630', '', '', '']);
    assert.doesNotMatch(html, /undefined|NaN|null/);
  }
});

test('고른 단계의 계산이 실패했으면 그렇게 적고 목록은 비운다', () => {
  const { html, files } = buildReport(ORDER, { level: 'LARGE', summary: ACTUAL.summary });
  const t = text(html);
  assert.match(t, /선택한 대응안의 계산이 실패했습니다 \(TIMEOUT\)/);
  assert.match(t, /선택한 대응안 많이 바꿈/);
  assert.match(t, /재배치 목록 0대 순서 VIN 지금 칸 옮길 칸 없음/);
  assert.equal(files['moves.csv'], 'order,vin,from_slot,to_slot\n');
});

test('무대응을 고르면 예측값은 무대응의 값이다', () => {
  const { model } = buildReport(ORDER, { level: 'NONE', summary: ACTUAL.summary });
  assert.deepEqual(model.predicted, model.none);
  assert.deepEqual(model.moves, []);
});

test('틀린 입력은 이유를 알려 준다', () => {
  assert.throws(() => buildReport({}), ReportError);
  assert.throws(() => buildReport(ORDER, { level: 2, summary: {} }), /NONE, SMALL, MEDIUM, LARGE/);
  const bad = clone(ORDER); bad.jobs[0].level = '1단계';
  assert.throws(() => buildReport(bad), /level/);
});

// ---------------------------------------------------------------- 명세 예시 (PR #4)

test('명세 예시 M5, M6 으로도 만든다 (제안 칸 ships, amr_* 가 없음)', (t) => {
  const m5 = spec('M5-order-result.json'); const m6 = spec('M6-actual.json');
  if (!m5 || !m6) { t.skip('명세 예시를 찾지 못했다. git fetch origin 으로 PR #4 브랜치(docs/specs)를 받는다'); return; }
  const { html, files } = buildReport(m5, m6);
  const rows = comparisonRows(reportModel(m5, m6)).map((r) => [r.label, ...r.values.map((v) => v.text), r.error, r.vsNone]);
  assert.deepEqual(rows, [
    ['선적 소요 시간', '30시간', '26시간', '26시간 30분', '+30분', '3시간 30분 단축'],
    ['재배치 차량', '0대', '2대', '2대', '동일', '+2대'],
    ['AMR 작업 시간', '-', '-', '-', '-', '-'],
    ['옮겨 세움', '285회', '180회', '193회', '+13회', '\u221292회'],
    ['AMR 이동 거리', '-', '-', '-', '-', '-'],
  ]);
  assert.match(text(html), /선박 출항 결과 -/);
  assert.equal(files['assignments.csv'], 'seq,slot\n1006,B4-12-8\n1007,B4-13-8\n');
  assert.equal(files['moves.csv'], 'order,vin,from_slot,to_slot\n1,KMHR381A7TU001000,B3-117-2,B5-40-8\n');
  assert.ok(!parseCsv(files['comparison.csv']).some((r) => r[0] === 'amr_work_s'), '모든 값이 없는 지표는 줄을 넣지 않는다');
});
