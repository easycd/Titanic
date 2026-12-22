// 결과 보고서가 데이터를 읽는 주소. 설정은 이것 하나다.
//
// - 문자열: 그 주소 하나만 읽는다. 결과 조회 응답에 actual 칸(level, summary, 기록 전에는 null)이 들어 있다고 본다.
// - 목록: [결과 조회 응답, 실제값] 두 주소를 읽는다. 지금의 기본값(예시 JSON)이 이 모양이다.
//
// 주소 안의 {order_id} 는 페이지 주소의 ?order_id= 값으로 바뀐다.
// 상대 주소는 이 페이지(web/result-report/index.html) 기준이다.
// 서버가 생기면 예: '/api/orders/{order_id}/report' (이름 임시, 모양 미정. 지우 님)
export const DATA_URL = [
  '../../docs/dashboard/examples/order_result.json',
  '../../docs/dashboard/examples/actual.json',
];
