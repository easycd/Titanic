// 보고서 데이터 읽기. fetch 를 밖에서 받아 브라우저와 테스트에서 같이 쓴다.

import { ReportError } from './report.js';

/** 설정(문자열 또는 목록)을 실제로 읽을 주소 목록으로. {order_id} 를 바꾼다 */
export function resolveUrls(dataUrl, { orderId = null } = {}) {
  const list = Array.isArray(dataUrl) ? dataUrl : [dataUrl];
  if (list.length < 1 || list.length > 2 || list.some((u) => typeof u !== 'string' || !u)) {
    throw new ReportError('DATA_URL 은 주소 하나이거나 [결과 조회 응답, 실제값] 두 주소여야 합니다.');
  }
  return list.map((u) => {
    if (!u.includes('{order_id}')) return u;
    if (!orderId) throw new ReportError('주소에 {order_id} 가 있어 페이지 주소에 ?order_id= 가 필요합니다.');
    return u.split('{order_id}').join(encodeURIComponent(orderId));
  });
}

async function getJson(fetchFn, url) {
  let res;
  try {
    res = await fetchFn(url, { headers: { Accept: 'application/json' } });
  } catch (e) {
    throw new ReportError(`${url} 에 닿지 못했습니다.`);
  }
  if (!res.ok) throw new ReportError(`${url} 를 읽지 못했습니다 (HTTP ${res.status}).`);
  try {
    return await res.json();
  } catch (e) {
    throw new ReportError(`${url} 의 내용이 JSON 이 아닙니다.`);
  }
}

/**
 * @returns {Promise<{orderResult: object, actual: object|null|undefined}>}
 *   actual 이 undefined 이면 orderResult.actual 칸을 쓴다는 뜻이다 (reportModel 이 처리한다)
 */
export async function loadReportData(dataUrl, { fetch: fetchFn, orderId = null } = {}) {
  if (typeof fetchFn !== 'function') throw new ReportError('fetch 가 없습니다.');
  const urls = resolveUrls(dataUrl, { orderId });
  const [orderResult, actual] = await Promise.all(urls.map((u) => getJson(fetchFn, u)));
  return { orderResult, actual: urls.length > 1 ? actual : undefined };
}
