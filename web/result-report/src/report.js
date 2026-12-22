// 결과 보고서 (명세 docs/specs/03-screens.md 의 S-07).
//
// 결과 조회 응답(M5)과 실제값(M6)으로 HTML 한 장과 CSV 를 만든다.
// 브라우저와 Node 어디서나 돌도록 의존성 없이, 파일이나 네트워크를 건드리지 않는 순수 함수로만 썼다.
// 화면 문구와 표 구성은 docs/dashboard/html/f4_summary.html(결과 요약)을 따르고,
// 그림에 남은 옛 말은 docs/dashboard/README.md 의 "화면 문구"로 바꿨다.

export const LEVELS = ['NONE', 'SMALL', 'MEDIUM', 'LARGE'];
export const LEVEL_NAMES = { NONE: '무대응', SMALL: '덜 바꿈', MEDIUM: '중간', LARGE: '많이 바꿈' };

// 요약 숫자 (명세 6.4). 앞의 여덟 개는 명세, 뒤의 둘은 "제안" 칸이다
export const SUMMARY_FIELDS = [
  'relocations', 'out_of_order', 'blocked', 'load_time_s', 'exit_wait_avg_s', 'exit_wait_max_s',
  'departures', 'moved', 'amr_work_s', 'amr_distance_m',
];

const MINUS = '\u2212';
export const BEFORE_ACTUAL = '실제값 기록 전';

export class ReportError extends Error {
  constructor(message) {
    super(message);
    this.name = 'ReportError';
  }
}

// ---------------------------------------------------------------- 값 다듬기

const isNum = (v) => typeof v === 'number' && Number.isFinite(v);

/** 시뮬레이션 시각(초) → `D+1 14:32`. 하루는 86400초, 계획의 첫 차가 0 이다 */
export function formatClock(s) {
  if (!isNum(s)) return '-';
  const t = Math.round(s / 60) * 60;
  const day = Math.floor(t / 86400);
  const rest = t - day * 86400;
  const hh = String(Math.floor(rest / 3600)).padStart(2, '0');
  const mm = String(Math.floor((rest % 3600) / 60)).padStart(2, '0');
  return `D+${day} ${hh}:${mm}`;
}

/** 초 → `2시간 22분`. 분 단위로 반올림한다. 부호는 붙이지 않는다 */
export function formatDuration(s) {
  if (!isNum(s)) return '-';
  const min = Math.round(Math.abs(s) / 60);
  const h = Math.floor(min / 60);
  const m = min % 60;
  if (h && m) return `${h}시간 ${m}분`;
  if (h) return `${h}시간`;
  return `${m}분`;
}

/** m → `412 km`. 10 km 아래는 소수 한 자리 */
export function formatKm(m) {
  if (!isNum(m)) return '-';
  const km = Math.abs(m) / 1000;
  return `${km >= 10 ? Math.round(km).toLocaleString('ko-KR') : km.toFixed(1).replace(/\.0$/, '')} km`;
}

const count = (n, unit) => (isNum(n) ? `${n.toLocaleString('ko-KR')}${unit}` : '-');
const sign = (n) => (n > 0 ? '+' : n < 0 ? MINUS : '');

/** 차이를 `+11분`, `−3회`, 0 이면 `동일` 로 */
function signed(diff, fmt, zeroWord = '동일') {
  if (!isNum(diff)) return '-';
  if (fmt(diff) === fmt(0)) return zeroWord;
  return `${sign(diff)}${fmt(diff)}`;
}

/** 시간이 줄었으면 `2시간 22분 단축`, 늘었으면 `10분 늘어남` */
function saved(diff) {
  if (!isNum(diff)) return '-';
  if (formatDuration(diff) === formatDuration(0)) return '동일';
  return diff > 0 ? `${formatDuration(diff)} 단축` : `${formatDuration(diff)} 늘어남`;
}

function escapeHtml(v) {
  return String(v ?? '')
    .replace(/&/g, '&amp;').replace(/</g, '&lt;').replace(/>/g, '&gt;')
    .replace(/"/g, '&quot;').replace(/'/g, '&#39;');
}

// ---------------------------------------------------------------- 입력 읽기

function jobOf(orderResult, level) {
  return (orderResult.jobs || []).find((j) => j && j.level === level) || null;
}

function summaryOf(job) {
  return job && job.status === 'DONE' && job.summary ? job.summary : null;
}

/**
 * 보고서에 쓸 값만 모은다. 다른 화면(React 등)에서 이 결과로 직접 그려도 된다.
 * 실제값은 두 번째 인자로 주거나, 결과 조회 응답의 `actual` 칸(지우 님 안내: level, summary, 기록 전에는 null)에서 읽는다.
 * 실제값이 없으면(기록 전) 고른 단계는 추천 단계로 하고 실제값은 비운다.
 */
export function reportModel(orderResult, actualArg = undefined) {
  if (!orderResult || typeof orderResult !== 'object' || !Array.isArray(orderResult.jobs)) {
    throw new ReportError('결과 조회 응답에 jobs 목록이 없습니다.');
  }
  for (const j of orderResult.jobs) {
    if (!j || !LEVELS.includes(j.level)) {
      throw new ReportError(`jobs 의 level 은 ${LEVELS.join(', ')} 가운데 하나여야 합니다: ${j && j.level}`);
    }
  }
  const actual = actualArg !== undefined ? actualArg : (orderResult.actual ?? null);
  if (actual && !LEVELS.includes(actual.level)) {
    throw new ReportError(`실제값의 level 은 ${LEVELS.join(', ')} 가운데 하나여야 합니다: ${actual.level}`);
  }
  const level = actual ? actual.level : (orderResult.recommendation && orderResult.recommendation.level) || null;
  const chosen = level ? jobOf(orderResult, level) : null;
  const noneJob = jobOf(orderResult, 'NONE');
  return {
    orderId: orderResult.order_id ?? null,
    baseS: orderResult.base_s ?? null,
    status: orderResult.status ?? null,
    recommendation: orderResult.recommendation ?? null,
    level,
    chosenStatus: chosen ? chosen.status : null,
    failureReason: chosen && chosen.status === 'FAILED' ? chosen.failure_reason || null : null,
    none: summaryOf(noneJob),
    predicted: summaryOf(chosen),
    actual: actual && actual.summary ? actual.summary : null,
    assignments: chosen && Array.isArray(chosen.assignments) ? chosen.assignments : [],
    moves: chosen && Array.isArray(chosen.moves)
      ? chosen.moves.map((m, i) => [m, i]).sort((a, b) => (a[0].order ?? 0) - (b[0].order ?? 0) || a[1] - b[1]).map(([m]) => m)
      : [],
  };
}

/** 세 값(무대응, 예측값, 실제값)에 나오는 배를 계획 출항 순서로 */
function shipsOf(model) {
  const byShip = new Map();
  for (const key of ['none', 'predicted', 'actual']) {
    for (const s of (model[key] && model[key].ships) || []) {
      if (!byShip.has(s.ship)) byShip.set(s.ship, s.planned_s);
    }
  }
  return [...byShip.entries()].sort((a, b) => (a[1] ?? 0) - (b[1] ?? 0) || String(a[0]).localeCompare(String(b[0])))
    .map(([ship, planned]) => ({ ship, planned }));
}

function shipIn(summary, ship) {
  return ((summary && summary.ships) || []).find((s) => s.ship === ship) || null;
}

const field = (summary, name) => (summary && isNum(summary[name]) ? summary[name] : null);
const diff = (a, b) => (isNum(a) && isNum(b) ? a - b : null);

// ---------------------------------------------------------------- 결과 요약 표 (f4_summary.html)

function shipCell(s) {
  if (!s) return { text: '-', cls: '' };
  const cls = s.on_time ? 'ok' : 'bad';
  if (s.on_time && s.expected_s === s.planned_s) return { text: '정시', cls };
  return { text: `${formatClock(s.expected_s)} · ${s.on_time ? '정시' : '지연'}`, cls };
}

/** 표의 줄. 화면 문구는 f4 의 차례를 따르고, 데이터에 없는 "선적 완료 시각" 대신 "선적 소요 시간"을 쓴다 */
export function comparisonRows(model) {
  const { none, predicted, actual } = model;
  const rows = [];
  const lt = (s) => field(s, 'load_time_s');
  rows.push({
    label: '선적 소요 시간',
    name: '선적 소요 시간',
    values: [none, predicted, actual].map((s) => ({ text: formatDuration(lt(s)), cls: '' })),
    error: signed(diff(lt(actual), lt(predicted)), formatDuration),
    vsNone: saved(diff(lt(none), lt(actual))),
    vsNoneTone: tone(diff(lt(actual), lt(none)), 'lower'),
  });
  for (const { ship, planned } of shipsOf(model)) {
    const [n, p, a] = [none, predicted, actual].map((s) => shipIn(s, ship));
    rows.push({
      label: `${ship} 출항 (계획 ${formatClock(planned)})`,
      name: `${ship} 출항`,
      plan: `계획 ${formatClock(planned)}`,
      values: [n, p, a].map(shipCell),
      error: signed(diff(a && a.expected_s, p && p.expected_s), formatDuration),
      vsNone: saved(diff(n && n.expected_s, a && a.expected_s)),
      vsNoneTone: tone(diff(a && a.expected_s, n && n.expected_s), 'lower'),
    });
  }
  const simple = [
    // 마지막 칸: 적을수록 좋은 지표는 'lower'. 재배치 차량과 AMR 작업 시간은 대응의 비용이라 좋고 나쁨을 칠하지 않는다
    ['재배치 차량', 'moved', (v) => count(v, '대'), (d) => signed(d, (x) => count(Math.abs(x), '대')), null],
    ['AMR 작업 시간', 'amr_work_s', (v) => (v === 0 ? '0' : formatDuration(v)), (d) => signed(d, formatDuration), null],
    ['옮겨 세움', 'relocations', (v) => count(v, '회'), (d) => signed(d, (x) => count(Math.abs(x), '회')), 'lower'],
    ['AMR 이동 거리', 'amr_distance_m', formatKm, (d) => signed(d, formatKm), 'lower'],
  ];
  for (const [label, name, fmt, fmtDiff, better] of simple) {
    const [n, p, a] = [none, predicted, actual].map((s) => field(s, name));
    rows.push({
      label,
      name: label,
      values: [n, p, a].map((v) => ({ text: v === null ? '-' : fmt(v), cls: '' })),
      error: fmtDiff(diff(a, p)),
      vsNone: fmtDiff(diff(a, n)),
      vsNoneTone: tone(diff(a, n), better),
    });
  }
  if (!actual) {
    for (const r of rows) {
      r.values[2] = { text: '기록 전', cls: 'mut' };
      r.error = '-';
      r.vsNone = '-';
      r.vsNoneTone = '';
    }
  }
  return rows;
}

/** 무대응 대비 칸의 색. 실제값 − 무대응이 좋은 쪽이면 positive, 나쁜 쪽이면 negative */
function tone(d, better) {
  if (!better || !isNum(d) || d === 0) return '';
  return (better === 'lower' ? d < 0 : d > 0) ? 'positive' : 'negative';
}

/** 위의 큰 숫자 세 개: 단축 시간, 배 출항, 재배치 차량 */
/** 큰 숫자로 보일 배: 무대응에서 늦는 첫 배, 없으면 첫 배 */
function focusShip(model) {
  const ships = shipsOf(model);
  return ships.find(({ ship }) => { const s = shipIn(model.none, ship); return s && !s.on_time; }) || ships[0];
}

/** 큰 숫자 칸의 배 출항 설명 한 줄: 실제 출항 시각과 계획과의 차이 (실제값 기록 전이면 예측 시각) */
function shipDetail(model) {
  const focus = focusShip(model);
  if (!focus) return '';
  const a = shipIn(model.actual, focus.ship);
  if (model.actual && a && isNum(a.expected_s)) {
    const d = isNum(a.planned_s) ? a.expected_s - a.planned_s : null;
    let plan = '';
    if (isNum(d)) {
      plan = formatDuration(d) === formatDuration(0) ? ' · 계획 시각에 출항'
        : ` · 계획 시각보다 ${formatDuration(d)} ${d < 0 ? '빠름' : '지연'}`;
    }
    return `${formatClock(a.expected_s)} 출항${plan}`;
  }
  const p = shipIn(model.predicted, focus.ship);
  return !model.actual && p && isNum(p.expected_s) ? `예측 ${formatClock(p.expected_s)} 출항` : '';
}

export function headlineCards(model) {
  const { none, predicted, actual } = model;
  const lt = (s) => field(s, 'load_time_s');
  const cards = [];
  const savedActual = diff(lt(none), lt(actual));
  const savedPredicted = diff(lt(none), lt(predicted));
  cards.push({
    label: '단축 시간',
    value: !actual ? '기록 전' : isNum(savedActual) ? `${savedActual < 0 ? MINUS : ''}${formatDuration(savedActual)}` : '-',
    sub: isNum(savedPredicted) ? `예측 ${savedPredicted < 0 ? MINUS : ''}${formatDuration(savedPredicted)}` : '',
  });
  const focus = focusShip(model);
  if (focus) {
    const a = shipIn(actual, focus.ship) || null;
    const n = shipIn(none, focus.ship);
    let sub = '';
    if (n) {
      const late = isNum(n.expected_s) && isNum(n.planned_s) ? n.expected_s - n.planned_s : null;
      sub = n.on_time ? '무대응 시 정시 출항' : `무대응 시 ${isNum(late) && late > 0 ? `${formatDuration(late)} ` : ''}지연`;
    }
    const value = !actual ? '기록 전' : a ? (a.on_time ? '정시 출항' : '지연 출항') : '-';
    cards.push({ label: `${focus.ship} 출항`, value, sub });
  } else {
    cards.push({ label: '선박 출항', value: actual ? '-' : '기록 전', sub: '' });
  }
  const movedA = field(actual, 'moved');
  const movedP = field(predicted, 'moved');
  cards.push({ label: '재배치 차량', value: actual ? count(movedA, '대') : '기록 전', sub: isNum(movedP) ? `예측 ${count(movedP, '대')}` : '' });
  return cards;
}

// ---------------------------------------------------------------- CSV

function csvCell(v) {
  if (v === null || v === undefined) return '';
  const s = String(v);
  return /[",\r\n]/.test(s) ? `"${s.replace(/"/g, '""')}"` : s;
}

function toCsv(header, rows) {
  return [header, ...rows].map((r) => r.map(csvCell).join(',')).join('\n') + '\n';
}

/**
 * 무대응·예측값·실제값 비교. 한 줄에 지표 하나. 값은 다듬지 않은 원래 단위(초, m, 대, 회)다.
 * error = actual - predicted, vs_none = actual - none. 배마다 expected_s 와 on_time 줄이 있다.
 */
export function comparisonCsv(model) {
  const header = ['metric', 'ship', 'none', 'predicted', 'actual', 'error', 'vs_none'];
  const { none, predicted, actual } = model;
  const rows = [];
  for (const name of SUMMARY_FIELDS) {
    const [n, p, a] = [none, predicted, actual].map((s) => field(s, name));
    if (n === null && p === null && a === null) continue;
    rows.push([name, '', n, p, a, diff(a, p), diff(a, n)]);
  }
  for (const { ship, planned } of shipsOf(model)) {
    const [n, p, a] = [none, predicted, actual].map((s) => shipIn(s, ship));
    const ex = (s) => (s && isNum(s.expected_s) ? s.expected_s : null);
    const ot = (s) => (s && typeof s.on_time === 'boolean' ? s.on_time : null);
    rows.push(['planned_s', ship, planned, planned, planned, null, null]);
    rows.push(['expected_s', ship, ex(n), ex(p), ex(a), diff(ex(a), ex(p)), diff(ex(a), ex(n))]);
    rows.push(['on_time', ship, ot(n), ot(p), ot(a), null, null]);
  }
  return toCsv(header, rows);
}

/**
 * 생산계획 수정(칸 배정, assignments). docs/dashboard/api.md 의 `assignments[].vin 또는 seq, slot` 이고,
 * docs/simulation.md 의 parking_assignment.csv 와 같은 내용이다 (제목 `vin,slot` 또는 `seq,slot`).
 * 모두 vin 이 있으면 `vin,slot`, 모두 seq 만 있으면 `seq,slot`, 섞여 있으면 `vin,seq,slot` 이다.
 * 마지막 경우도 Unreal 은 읽는다 (vin 이 있으면 vin 으로, 비었으면 seq 로 찾는다).
 */
export function assignmentsCsv(model) {
  const list = model.assignments;
  const hasVin = (a) => a.vin !== undefined && a.vin !== null && a.vin !== '';
  if (list.every(hasVin)) return toCsv(['vin', 'slot'], list.map((a) => [a.vin, a.slot]));
  if (!list.some(hasVin)) return toCsv(['seq', 'slot'], list.map((a) => [a.seq ?? null, a.slot]));
  return toCsv(['vin', 'seq', 'slot'], list.map((a) => [hasVin(a) ? a.vin : null, a.seq ?? null, a.slot]));
}

/** 재배치 목록(moves). docs/dashboard/api.md 의 `moves[]` 그대로 `order,vin,from_slot,to_slot`, order 순서 */
export function movesCsv(model) {
  return toCsv(['order', 'vin', 'from_slot', 'to_slot'], model.moves.map((m) => [m.order, m.vin, m.from_slot, m.to_slot]));
}

// ---------------------------------------------------------------- HTML

export const REPORT_STYLE = `
/* 결과 보고서 시안(result-report-redesign.html)의 디자인. 스타일은 여기 한 곳이다 (페이지와 "HTML 내보내기" 파일이 같이 쓴다) */
:root{color-scheme:light;--paper:#ffffff;--ink:#202621;--muted:#647069;--line:#d8ddd5;--green:#215947;--green-pale:#e9eee9;
 --red:#9e493b;--number:"Arial Narrow","Roboto Condensed","Malgun Gothic",sans-serif}
*{box-sizing:border-box}
body{margin:0;background:var(--paper);color:var(--ink);font:15px/1.6 Pretendard,"Noto Sans KR","Malgun Gothic",sans-serif}
.sheet{width:min(1200px,calc(100% - 64px));margin:0 auto;padding:46px 0 72px}
.eyebrow,.section-kicker,.label{font-size:11px;font-weight:750;letter-spacing:.11em;text-transform:uppercase}
.masthead{display:flex;justify-content:space-between;align-items:flex-start;gap:30px;padding-bottom:23px;border-bottom:2px solid var(--ink)}
.eyebrow{color:var(--green);margin:0 0 10px}
h1{font-size:clamp(29px,3.5vw,44px);line-height:1.22;letter-spacing:-.055em;margin:0;font-weight:750}
.subtitle{color:var(--muted);margin:12px 0 0;font-size:14px}
.report-meta{min-width:285px;margin:3px 0 0;display:grid;grid-template-columns:auto 1fr;column-gap:18px;row-gap:5px;font-size:12px}
.report-meta dt{color:var(--muted)}
.report-meta dd{margin:0;text-align:right;font-weight:650}
.report-meta .id{max-width:200px;justify-self:end;overflow-wrap:anywhere;font-size:11px;font-family:Consolas,monospace;font-weight:400}
.notes{margin-top:18px}
.note{margin:6px 0 0;font-size:13px}
.note.bad{color:var(--red);font-weight:650}
.hero{display:grid;grid-template-columns:1.1fr .9fr;margin-top:25px;background:var(--green);color:#fff;min-height:247px}
.hero-main{padding:28px 34px 30px;display:flex;flex-direction:column;justify-content:space-between}
.hero .label{color:#bdd3c6}
.hero h2{font-size:clamp(38px,5vw,62px);line-height:1.1;margin:13px 0 5px;letter-spacing:-.065em;font-weight:730}
.hero p{margin:0;color:#e2eee6;font-size:14px}
.hero p.sub{color:#bdd3c6;font-size:12.5px;margin-top:2px}
.hero-detail{border-left:1px solid rgba(255,255,255,.23);display:grid;grid-template-rows:1fr 1fr}
.hero-detail>div{padding:26px 30px;display:flex;justify-content:space-between;align-items:end;gap:15px}
.hero-detail>div+div{border-top:1px solid rgba(255,255,255,.23)}
.hero-detail strong{font:700 clamp(24px,3vw,35px)/1.1 var(--number);letter-spacing:-.045em;white-space:nowrap}
.hero-detail small{display:block;color:#d0dfd5;font-size:12px;margin-top:5px}
.section{margin-top:54px}
.section-head{display:flex;justify-content:space-between;align-items:end;gap:20px;margin-bottom:17px}
.section-kicker{color:var(--green);margin:0 0 4px}
h3{margin:0;font-size:24px;line-height:1.3;letter-spacing:-.045em}
.section-note{margin:0;font-size:12px;color:var(--muted);text-align:right}
.table-wrap{overflow-x:auto;border-top:1px solid var(--ink)}
table{width:100%;border-collapse:collapse;font-variant-numeric:tabular-nums}
th,td{padding:15px 12px;text-align:right;vertical-align:middle;border-bottom:1px solid var(--line);white-space:nowrap}
th:first-child,td:first-child{padding-left:0;text-align:left}
th:last-child,td:last-child{padding-right:0}
th{color:var(--muted);font-size:11px;font-weight:650}
td{font-size:13px}
td:first-child{font-weight:650}
.actual{background:var(--green-pale);font-weight:750;color:var(--green)}
th.actual{color:var(--green)}
.actual,th.actual{padding-left:16px;padding-right:16px}
.quiet{color:var(--muted)}
.positive{color:var(--green);font-weight:700}
.negative,.bad{color:var(--red)}
.time-plan{display:block;font-size:11px;font-weight:400;color:var(--muted);margin-top:1px}
.actions{display:grid;grid-template-columns:1fr 1fr;gap:24px}
.action-panel{background:var(--paper);border:1px solid var(--line);padding:25px 27px 22px;min-width:0}
.action-panel .section-head{margin-bottom:14px}
.count{color:var(--green);font:700 26px/1 var(--number)}
.action-panel .table-wrap{border-top-color:var(--line)}
.action-panel table th,.action-panel table td{padding-top:10px;padding-bottom:10px}
.action-panel table td{font-size:12px}
.action-panel h3{font-size:19px}
.vin{font-family:Consolas,"Malgun Gothic",monospace;letter-spacing:-.025em}
.route{color:var(--green);font-weight:700}
.footer{border-top:1px solid var(--line);margin-top:52px;padding-top:16px;color:var(--muted);font-size:11px;display:flex;justify-content:space-between;gap:12px;flex-wrap:wrap}
/* 내려받기 버튼 (페이지에만 있다) */
.toolbar{width:min(1200px,calc(100% - 64px));margin:0 auto;padding-top:20px;display:flex;gap:8px;justify-content:flex-end;flex-wrap:wrap}
.toolbar+main .sheet{padding-top:22px}
.toolbar button{font:inherit;font-size:12px;font-weight:650;color:var(--ink);background:var(--paper);border:1px solid var(--line);
 padding:7px 14px;cursor:pointer}
.toolbar button:hover,.toolbar button:focus-visible{border-color:var(--green);color:var(--green);background:var(--green-pale);outline:none}
@media (max-width:900px){
 .hero{grid-template-columns:1fr}
 .hero-main{min-height:214px}
 .hero-detail{border-left:0;border-top:1px solid rgba(255,255,255,.23);grid-template-columns:1fr 1fr;grid-template-rows:1fr}
 .hero-detail>div+div{border-top:0;border-left:1px solid rgba(255,255,255,.23)}
 .hero-detail>div{display:block}
 .hero-detail strong{display:block;margin-top:14px}
 .actions{grid-template-columns:1fr}
}
@media (max-width:650px){
 .sheet,.toolbar{width:calc(100% - 32px)}
 .sheet{padding-top:25px}
 .masthead{display:block}
 .report-meta{margin-top:23px;min-width:0;max-width:350px}
 .report-meta dd,.report-meta .id{text-align:left;justify-self:start}
 .hero{margin-top:18px}
 .hero-main{padding:25px;min-height:205px}
 .hero-detail>div{padding:19px}
 .hero-detail strong{font-size:23px;white-space:normal}
 .section{margin-top:42px}
 .section-head{align-items:start}
 h3{font-size:21px}
 .comparison{min-width:790px}
 .action-panel{padding:20px;overflow-x:auto}
 .action-panel table{min-width:400px}
 .action-panel.assignments table{min-width:300px}
}
@media print{
 @page{size:A4 landscape;margin:15mm}
 body{background:#fff;print-color-adjust:exact;-webkit-print-color-adjust:exact}
 .toolbar{display:none}
 .sheet,.toolbar+main .sheet{width:100%;padding:0}
 .section{margin-top:28px}
 .hero{min-height:160px}
 .hero-main{padding:20px 25px}
 .hero h2{font-size:40px}
 .hero-detail>div{padding:17px 22px}
 .action-panel,.hero,.table-wrap{break-inside:avoid}
 th,td{padding-top:9px;padding-bottom:9px}
 .footer{margin-top:25px}
}
`;

function td(text, cls = '') {
  return `<td${cls ? ` class="${cls}"` : ''}>${escapeHtml(text)}</td>`;
}

function valueTd(v, extra) {
  const cls = [extra, v.cls].filter(Boolean).join(' ');
  return td(v.text, cls);
}

const SECTION_NOTE = `실제값은 옅은 녹색으로 표시했습니다.<br>오차 = 실제값 ${MINUS} 예측값`;

/** 보고서 본문(`<div class="sheet">`). 페이지에 끼워 넣을 때 쓰고, 스타일은 REPORT_STYLE 이다 */
export function renderSheet(model, { generatedAt = null } = {}) {
  const levelName = model.level ? LEVEL_NAMES[model.level] : '-';
  const recommended = model.recommendation && LEVEL_NAMES[model.recommendation.level];
  const plan = model.level === 'NONE' ? '무대응' : `${levelName} 대응안`;
  const subtitle = model.actual ? `${plan} 실행 결과와 예측값 비교` : `${plan}의 예측값 (${BEFORE_ACTUAL})`;
  const meta = [
    isNum(model.baseS) ? ['기준 시각', formatClock(model.baseS)] : null,
    ['선택한 대응안', levelName],
    recommended ? ['추천 대응안', recommended] : null,
    model.orderId ? ['요청 ID', model.orderId, 'id'] : null,
  ].filter(Boolean).map(([k, v, cls]) => `<dt>${escapeHtml(k)}</dt><dd${cls ? ` class="${cls}"` : ''}>${escapeHtml(v)}</dd>`).join('');

  const notes = [];
  if (model.failureReason || model.chosenStatus === 'FAILED') {
    notes.push(`<p class="note bad">선택한 대응안의 계산이 실패했습니다${model.failureReason ? ` (${escapeHtml(model.failureReason)})` : ''}.</p>`);
  } else if (model.level && !model.predicted) {
    notes.push('<p class="note quiet">선택한 대응안의 예측값이 아직 없습니다.</p>');
  }
  if (!model.actual) notes.push(`<p class="note quiet">${BEFORE_ACTUAL}</p>`);
  if (!model.none) notes.push('<p class="note quiet">무대응의 예측값이 없습니다.</p>');

  // 큰 숫자: 왼쪽은 배 출항, 오른쪽은 단축 시간과 재배치 차량 (값은 headlineCards 와 같다)
  const [savedCard, shipCard, movedCard] = headlineCards(model);
  const detail = shipDetail(model);
  const hero = `<section class="hero" aria-label="핵심 결과">
<div class="hero-main"><span class="label">${escapeHtml(shipCard.label)} 결과</span>
<div><h2>${escapeHtml(shipCard.value)}</h2>${detail ? `<p>${escapeHtml(detail)}</p>` : ''}${shipCard.sub ? `<p class="sub">${escapeHtml(shipCard.sub)}</p>` : ''}</div></div>
<div class="hero-detail">
<div><span><span class="label">선적 소요 시간 단축</span><small>무대응 대비${savedCard.sub ? ` · ${escapeHtml(savedCard.sub)}` : ''}</small></span><strong>${escapeHtml(savedCard.value)}</strong></div>
<div><span><span class="label">${escapeHtml(movedCard.label)}</span><small>${escapeHtml(movedCard.sub)}</small></span><strong>${escapeHtml(movedCard.value)}</strong></div>
</div></section>`;

  const quietIf = (t) => (t === '동일' || t === '-' ? 'quiet' : '');
  const rows = comparisonRows(model).map((r) => {
    const name = `${escapeHtml(r.name || r.label)}${r.plan ? `<span class="time-plan">${escapeHtml(r.plan)}</span>` : ''}`;
    return `<tr><td>${name}</td>${valueTd(r.values[0], 'quiet')}${valueTd(r.values[1])}${valueTd(r.values[2], 'actual')}`
      + `${td(r.error, quietIf(r.error))}${td(r.vsNone, r.vsNoneTone || quietIf(r.vsNone))}</tr>`;
  }).join('\n');

  const assignRows = model.assignments.map((a) => `<tr>${td(a.seq ?? '-')}${td(a.vin ?? '-', 'vin')}${td(a.slot, 'route')}</tr>`).join('');
  const moveRows = model.moves.map((m) => `<tr>${td(m.order)}${td(m.vin, 'vin')}${td(m.from_slot)}${td(m.to_slot, 'route')}</tr>`).join('');
  const empty = (n) => `<tr><td class="quiet" colspan="${n}">없음</td></tr>`;
  const panel = (cls, title, n, head, body) => `<article class="action-panel ${cls}">
<div class="section-head"><h3>${title}</h3><span class="count">${n.toLocaleString('ko-KR')}대</span></div>
<div class="table-wrap"><table><thead><tr>${head.map((h) => `<th scope="col">${h}</th>`).join('')}</tr></thead><tbody>${body}</tbody></table></div>
</article>`;

  return `<div class="sheet">
<header class="masthead">
<div><p class="eyebrow">Operations / Outcome report</p><h1>결과 보고서</h1><p class="subtitle">${escapeHtml(subtitle)}</p></div>
<dl class="report-meta">${meta}</dl>
</header>
${notes.length ? `<div class="notes">${notes.join('')}</div>` : ''}
${hero}
<section class="section" aria-labelledby="comparison-heading">
<div class="section-head"><div><p class="section-kicker">01 / Performance</p><h3 id="comparison-heading">예측과 실제</h3></div>
<p class="section-note">${SECTION_NOTE}</p></div>
<div class="table-wrap"><table class="comparison">
<thead><tr><th scope="col">지표</th><th scope="col">무대응</th><th scope="col">예측값</th><th scope="col" class="actual">실제값</th><th scope="col">예측 오차</th><th scope="col">무대응 대비</th></tr></thead>
<tbody>
${rows}
</tbody></table></div>
</section>
<section class="section" aria-label="작업 내역">
<div class="section-head"><div><p class="section-kicker">02 / Work orders</p><h3>작업 내역</h3></div></div>
<div class="actions">
${panel('assignments', '생산계획 수정', model.assignments.length, ['순번', 'VIN', '배정 칸'], assignRows || empty(3))}
${panel('moves', '재배치 목록', model.moves.length, ['순서', 'VIN', '지금 칸', '옮길 칸'], moveRows || empty(4))}
</div>
</section>
<footer class="footer"><span>관련 CSV · comparison.csv / assignments.csv / moves.csv</span>${generatedAt ? `<span>만든 시각 · ${escapeHtml(generatedAt)}</span>` : ''}</footer>
</div>`;
}

/** 내려받기용 HTML 한 장. 스타일을 안에 담고 밖의 파일이나 스크립트는 쓰지 않는다 */
export function renderHtml(model, options = {}) {
  return `<!doctype html>
<html lang="ko"><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>${escapeHtml(reportTitle(model))}</title>
<style>${REPORT_STYLE}</style></head><body>
${renderSheet(model, options)}
</body></html>
`;
}

export function reportTitle(model) {
  return `결과 보고서${model.orderId ? ` · ${model.orderId}` : ''}`;
}

// ---------------------------------------------------------------- 한 번에

/**
 * @param {object} orderResult 결과 조회 응답 (M5)
 * @param {object|null} [actual] 실제값 (level, summary). 주지 않으면 orderResult.actual 을 쓰고, null 이면 기록 전이다
 * @param {{generatedAt?: string}} options generatedAt 은 꼬리말에 적을 만든 시각 (같은 입력에 같은 결과를 내려고 밖에서 받는다)
 * @returns {{model: object, html: string, files: Record<string, string>}}
 */
export function buildReport(orderResult, actual = undefined, options = {}) {
  const model = reportModel(orderResult, actual);
  return {
    model,
    html: renderHtml(model, options),
    files: {
      'comparison.csv': comparisonCsv(model),
      'assignments.csv': assignmentsCsv(model),
      'moves.csv': movesCsv(model),
    },
  };
}
