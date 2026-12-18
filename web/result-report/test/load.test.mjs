// 데이터 읽기(src/load.js), 기본 설정(config.js), 확인용 서버(serve.mjs).

import { test } from 'node:test';
import assert from 'node:assert/strict';
import { existsSync, readFileSync } from 'node:fs';
import { dirname, join, resolve } from 'node:path';
import { fileURLToPath } from 'node:url';

import { DATA_URL } from '../config.js';
import { loadReportData, resolveUrls } from '../src/load.js';
import { buildReport, ReportError } from '../src/report.js';
import { makeServer } from '../serve.mjs';

const HERE = dirname(fileURLToPath(import.meta.url));
const PAGE_DIR = resolve(HERE, '..');                 // index.html 이 있는 곳. 상대 주소의 기준
const EXAMPLES = join(PAGE_DIR, '..', '..', 'docs', 'dashboard', 'examples');
const ORDER = JSON.parse(readFileSync(join(EXAMPLES, 'order_result.json'), 'utf8'));
const ACTUAL = JSON.parse(readFileSync(join(EXAMPLES, 'actual.json'), 'utf8'));

/** 주소 → 본문 표로 흉내 낸 fetch. 부른 주소를 남긴다 */
function fakeFetch(table) {
  const calls = [];
  const fn = async (url) => {
    calls.push(url);
    if (!(url in table)) return { ok: false, status: 404, json: async () => ({}) };
    const body = table[url];
    if (body instanceof Error) throw body;
    return { ok: true, status: 200, json: async () => { if (body === 'not json') throw new SyntaxError('x'); return body; } };
  };
  fn.calls = calls;
  return fn;
}

test('기본 설정은 예시 order_result.json 과 actual.json 두 파일이다', () => {
  assert.ok(Array.isArray(DATA_URL) && DATA_URL.length === 2);
  assert.deepEqual(DATA_URL.map((u) => resolve(PAGE_DIR, u)), [join(EXAMPLES, 'order_result.json'), join(EXAMPLES, 'actual.json')]);
  for (const u of DATA_URL) assert.ok(existsSync(resolve(PAGE_DIR, u)), `${u} 가 없다`);
});

test('두 주소: 첫째는 결과 조회 응답, 둘째는 실제값', async () => {
  const fetch = fakeFetch({ 'a.json': ORDER, 'b.json': ACTUAL });
  const { orderResult, actual } = await loadReportData(['a.json', 'b.json'], { fetch });
  assert.deepEqual(buildReport(orderResult, actual).model, buildReport(ORDER, ACTUAL).model);
  assert.deepEqual(fetch.calls, ['a.json', 'b.json']);
});

test('주소 하나: 응답의 actual 칸을 쓰고, null 이면 기록 전', async () => {
  const url = '/api/orders/{order_id}/report';
  for (const [embedded, expectMoved] of [[ACTUAL, 212], [null, null]]) {
    const fetch = fakeFetch({ '/api/orders/6f1c%2F%3F/report': { ...ORDER, actual: embedded } });
    const { orderResult, actual } = await loadReportData(url, { fetch, orderId: '6f1c/?' });
    assert.equal(actual, undefined);                 // 두 번째 인자 없음 → orderResult.actual
    const { model, html } = buildReport(orderResult, actual);
    assert.equal(model.actual ? model.actual.moved : null, expectMoved);
    if (!embedded) assert.match(html, /실제값 기록 전/);
  }
});

test('{order_id} 가 있는데 값이 없으면 알려 준다', () => {
  assert.throws(() => resolveUrls('/api/orders/{order_id}'), /order_id/);
  assert.deepEqual(resolveUrls(DATA_URL), DATA_URL); // 예시 주소에는 {order_id} 가 없어도 된다
});

test('설정이 틀렸거나 읽지 못하면 이유를 알려 준다', async () => {
  assert.throws(() => resolveUrls([]), ReportError);
  assert.throws(() => resolveUrls(['a', 'b', 'c']), ReportError);
  await assert.rejects(loadReportData('none.json', { fetch: fakeFetch({}) }), /HTTP 404/);
  await assert.rejects(loadReportData('x.json', { fetch: fakeFetch({ 'x.json': new TypeError('offline') }) }), /닿지 못했습니다/);
  await assert.rejects(loadReportData('x.json', { fetch: fakeFetch({ 'x.json': 'not json' }) }), /JSON 이 아닙니다/);
  await assert.rejects(loadReportData('x.json', {}), /fetch/);
});

test('확인용 서버: 페이지와 예시를 내주고, 저장소 밖은 막는다', async () => {
  const server = makeServer();
  await new Promise((ok) => server.listen(0, '127.0.0.1', ok));
  const base = `http://127.0.0.1:${server.address().port}`;
  try {
    const page = await fetch(`${base}/web/result-report/`);
    assert.equal(page.status, 200);
    assert.match(page.headers.get('content-type'), /text\/html/);
    assert.match(await page.text(), /<script type="module" src="src\/app.js">/);
    const js = await fetch(`${base}/web/result-report/src/report.js`);
    assert.match(js.headers.get('content-type'), /javascript/);
    const ex = await fetch(`${base}/docs/dashboard/examples/order_result.json`);
    assert.equal((await ex.json()).order_id, ORDER.order_id);
    assert.equal((await fetch(`${base}/..%2f..%2fwindows%2fwin.ini`)).status, 403);
    assert.equal((await fetch(`${base}/nope.txt`)).status, 404);
    assert.equal((await fetch(`${base}/web/result-report/`, { method: 'POST' })).status, 405);
  } finally {
    await new Promise((ok) => server.close(ok));
  }
});

test('확인용 서버: 포트가 막혀 있으면 다음 포트로, 포트를 정했으면 실패를 알린다', async () => {
  const { listen } = await import('../serve.mjs');
  const blocker = makeServer();
  const busy = await listen(blocker, 0);              // 아무 빈 포트를 하나 막아 둔다
  const next = makeServer();
  const fixed = makeServer();
  try {
    const used = await listen(next, busy);
    assert.ok(used > busy && used <= busy + 20);
    await assert.rejects(listen(fixed, busy, { fixed: true }), (e) => ['EADDRINUSE', 'EACCES'].includes(e.code) && e.port === busy);
  } finally {
    await new Promise((ok) => blocker.close(ok));
    await new Promise((ok) => next.close(ok));
  }
});
