// 결과 보고서 페이지. 데이터를 읽어 보고서를 그리고, HTML 과 CSV 를 브라우저에서 내려받게 한다.

import { DATA_URL } from '../config.js';
import { loadReportData } from './load.js';
import { buildReport, renderSheet, reportTitle, REPORT_STYLE } from './report.js';

const DOWNLOADS = [
  ['html', 'HTML 내보내기'],
  ['comparison.csv', '비교 CSV 내보내기'],
  ['assignments.csv', '생산계획 수정 CSV 내보내기'],
  ['moves.csv', '재배치 목록 CSV 내보내기'],
];

function download(name, text, type) {
  const url = URL.createObjectURL(new Blob([text], { type }));
  const a = document.createElement('a');
  a.href = url;
  a.download = name;
  document.body.appendChild(a);
  a.click();
  a.remove();
  setTimeout(() => URL.revokeObjectURL(url), 1000);
}

function showError(target, message) {
  const p = document.createElement('p');
  p.className = 'note bad';
  p.textContent = message;
  const sheet = document.createElement('div');
  sheet.className = 'sheet';
  const h1 = document.createElement('h1');
  h1.textContent = '결과 보고서';
  sheet.append(h1, p);
  target.replaceChildren(sheet);
}

async function main() {
  document.getElementById('report-style').textContent = REPORT_STYLE;
  const target = document.getElementById('report');
  const toolbar = document.getElementById('toolbar');
  const orderId = new URLSearchParams(window.location.search).get('order_id');
  try {
    const { orderResult, actual } = await loadReportData(DATA_URL, { fetch: window.fetch.bind(window), orderId });
    const generatedAt = new Date().toLocaleString('ko-KR');
    const report = buildReport(orderResult, actual, { generatedAt });
    target.innerHTML = renderSheet(report.model, { generatedAt });   // 받은 값은 모두 이스케이프돼 있다
    document.title = reportTitle(report.model);
    const prefix = report.model.orderId ? `${String(report.model.orderId).replace(/[^\w.-]/g, '_')}_` : '';
    for (const [key, label] of DOWNLOADS) {
      const button = document.createElement('button');
      button.type = 'button';
      button.textContent = label;
      button.dataset.file = key;
      button.addEventListener('click', () => (key === 'html'
        ? download(`${prefix}report.html`, report.html, 'text/html;charset=utf-8')
        : download(`${prefix}${key}`, report.files[key], 'text/csv;charset=utf-8')));
      toolbar.appendChild(button);
    }
    toolbar.hidden = false;
    document.body.dataset.state = 'ready';
  } catch (e) {
    showError(target, e && e.name === 'ReportError' ? e.message : `보고서를 만들지 못했습니다: ${e}`);
    document.body.dataset.state = 'error';
  }
}

main();
