import { test } from 'node:test';
import assert from 'node:assert/strict';
import { mkdtempSync, readdirSync, readFileSync, rmSync, writeFileSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { dirname, join } from 'node:path';
import { fileURLToPath } from 'node:url';

import { main } from '../cli.mjs';

const HERE = dirname(fileURLToPath(import.meta.url));
const EXAMPLES = join(HERE, '..', '..', '..', 'docs', 'dashboard', 'examples');

test('CLI: 예시 JSON 으로 HTML 한 장과 CSV 셋을 쓴다', async () => {
  const out = mkdtempSync(join(tmpdir(), 'result-report-'));
  try {
    const code = await main([join(EXAMPLES, 'order_result.json'), join(EXAMPLES, 'actual.json'), '--out', out]);
    assert.equal(code, 0);
    assert.deepEqual(readdirSync(out).sort(), ['assignments.csv', 'comparison.csv', 'moves.csv', 'report.html']);
    assert.match(readFileSync(join(out, 'report.html'), 'utf8'), /예측과 실제/);
    assert.match(readFileSync(join(out, 'moves.csv'), 'utf8'), /^order,vin,from_slot,to_slot\n/);
  } finally {
    rmSync(out, { recursive: true, force: true });
  }
});

test('CLI: 실제값 파일이 없으면 결과 조회 응답의 actual 칸을 쓴다', async () => {
  const dir = mkdtempSync(join(tmpdir(), 'result-report-'));
  try {
    const order = JSON.parse(readFileSync(join(EXAMPLES, 'order_result.json'), 'utf8'));
    writeFileSync(join(dir, 'order.json'), JSON.stringify({ ...order, actual: null }));
    assert.equal(await main([join(dir, 'order.json'), '--out', join(dir, 'out')]), 0);
    assert.match(readFileSync(join(dir, 'out', 'report.html'), 'utf8'), /실제값 기록 전/);
  } finally {
    rmSync(dir, { recursive: true, force: true });
  }
});

test('CLI: 틀린 입력은 0 이 아닌 값으로 끝난다', async () => {
  const dir = mkdtempSync(join(tmpdir(), 'result-report-'));
  try {
    writeFileSync(join(dir, 'bad.json'), '{"jobs": "x"}');
    assert.equal(await main([join(dir, 'bad.json'), '--out', join(dir, 'out')]), 1);
    assert.equal(await main([]), 2);
  } finally {
    rmSync(dir, { recursive: true, force: true });
  }
});
