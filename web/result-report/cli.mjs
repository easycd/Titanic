#!/usr/bin/env node
// 결과 보고서 파일 만들기.
//   node cli.mjs <order_result.json> [actual.json] [--out 폴더]
// 폴더(기본 ./out)에 report.html, comparison.csv, assignments.csv, moves.csv 를 쓴다.
// 보고서 화면은 index.html(브라우저)이고, 이 CLI 는 같은 모듈로 파일을 만들어 보는 도구다.

import { mkdir, readFile, writeFile } from 'node:fs/promises';
import { join, resolve } from 'node:path';
import { pathToFileURL } from 'node:url';
import { buildReport, ReportError } from './src/report.js';

async function readJson(path) {
  const text = await readFile(path, 'utf8');
  return JSON.parse(text.replace(/^\uFEFF/, ''));
}

export async function main(argv) {
  const args = [];
  let out = 'out';
  for (let i = 0; i < argv.length; i++) {
    if (argv[i] === '--out') out = argv[++i];
    else args.push(argv[i]);
  }
  if (args.length < 1 || args.length > 2 || !out) {
    console.error('쓰는 법: node cli.mjs <order_result.json> [actual.json] [--out 폴더]');
    return 2;
  }
  try {
    const orderResult = await readJson(args[0]);
    const actual = args[1] ? await readJson(args[1]) : undefined;   // 없으면 결과 조회 응답의 actual 칸
    const { html, files } = buildReport(orderResult, actual, { generatedAt: new Date().toISOString() });
    const dir = resolve(out);
    await mkdir(dir, { recursive: true });
    await writeFile(join(dir, 'report.html'), html, 'utf8');
    for (const [name, text] of Object.entries(files)) await writeFile(join(dir, name), text, 'utf8');
    console.log(`${dir} 에 report.html 과 CSV ${Object.keys(files).length}개를 썼습니다.`);
    return 0;
  } catch (e) {
    console.error(e instanceof ReportError || e instanceof SyntaxError ? e.message : e);
    return 1;
  }
}

if (process.argv[1] && import.meta.url === pathToFileURL(resolve(process.argv[1])).href) {
  process.exitCode = await main(process.argv.slice(2));
}
