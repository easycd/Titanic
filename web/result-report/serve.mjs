#!/usr/bin/env node
// 확인용 정적 서버. 저장소 맨 위를 내보내서 기본 설정의 예시 JSON(docs/dashboard/examples/)까지 읽히게 한다.
//   node serve.mjs          → 8000번부터 비어 있는 포트를 찾아 띄운다 (http://127.0.0.1:<포트>/web/result-report/)
//   node serve.mjs 8800     → 그 포트로만 띄운다. npm 으로는 npm run serve -- 8800
// 브라우저는 file:// 로 연 페이지에서 fetch 와 모듈을 막으므로 이것으로 띄운다. 배포용이 아니다.

import { createServer } from 'node:http';
import { readFile, stat } from 'node:fs/promises';
import { dirname, extname, join, resolve, sep } from 'node:path';
import { fileURLToPath, pathToFileURL } from 'node:url';

export const ROOT = resolve(dirname(fileURLToPath(import.meta.url)), '..', '..');
const TYPES = {
  '.html': 'text/html; charset=utf-8', '.js': 'text/javascript; charset=utf-8', '.mjs': 'text/javascript; charset=utf-8',
  '.json': 'application/json; charset=utf-8', '.css': 'text/css; charset=utf-8', '.csv': 'text/csv; charset=utf-8',
  '.png': 'image/png', '.svg': 'image/svg+xml',
};

export function makeServer(root = ROOT) {
  return createServer(async (req, res) => {
    try {
      if (req.method !== 'GET' && req.method !== 'HEAD') { res.writeHead(405).end(); return; }
      const path = decodeURIComponent(new URL(req.url, 'http://x').pathname);
      let file = resolve(join(root, path));
      if (file !== root && !file.startsWith(root + sep)) { res.writeHead(403).end(); return; }
      if ((await stat(file)).isDirectory()) file = join(file, 'index.html');
      const body = await readFile(file);
      res.writeHead(200, { 'Content-Type': TYPES[extname(file).toLowerCase()] || 'application/octet-stream', 'Cache-Control': 'no-store' });
      res.end(req.method === 'HEAD' ? undefined : body);
    } catch {
      res.writeHead(404, { 'Content-Type': 'text/plain; charset=utf-8' }).end('없음');
    }
  });
}

/** 포트를 열고 연 포트를 돌려준다. fixed 가 아니면 막힌 포트(다른 프로그램이 씀)는 건너뛰고 다음 포트를 쓴다 */
export function listen(server, port, { fixed = false, tries = 20, host = '127.0.0.1' } = {}) {
  return new Promise((ok, fail) => {
    const attempt = (p, left) => {
      const onError = (e) => {
        server.off('listening', onListening);
        if (!fixed && left > 1 && (e.code === 'EADDRINUSE' || e.code === 'EACCES')) attempt(p + 1, left - 1);
        else fail(Object.assign(e, { port: p }));
      };
      const onListening = () => { server.off('error', onError); ok(server.address().port); };
      server.once('error', onError);
      server.once('listening', onListening);
      server.listen(p, host);
    };
    attempt(port, tries);
  });
}

if (process.argv[1] && import.meta.url === pathToFileURL(resolve(process.argv[1])).href) {
  const arg = process.argv[2];
  const port = Number(arg || 8000);
  if (!Number.isInteger(port) || port < 1 || port > 65535) {
    console.error(`포트가 틀렸습니다: ${arg}`);
    process.exit(2);
  }
  try {
    const used = await listen(makeServer(), port, { fixed: Boolean(arg) });
    if (used !== port) console.log(`${port}번은 다른 프로그램이 쓰고 있어 ${used}번으로 띄웁니다.`);
    console.log(`http://127.0.0.1:${used}/web/result-report/ (끄려면 Ctrl+C)`);
  } catch (e) {
    const busy = e.code === 'EADDRINUSE' || e.code === 'EACCES';
    console.error(busy
      ? `${e.port}번 포트를 열 수 없습니다. 다른 프로그램이 쓰고 있습니다. 다른 포트로 띄우세요: npm run serve -- 8800`
      : `서버를 띄우지 못했습니다: ${e.message}`);
    process.exit(1);
  }
}
