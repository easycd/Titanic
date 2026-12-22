# backend

생산계획서를 받아 차량별 야적장 칸을 배정하고, 그 결과를 언리얼에 넘기는 서버가 들어갈 자리.

- `server/`: 미리 보기 서버(Spring Boot 4.1, Java 21, PostgreSQL). 만드는 순서와 확인 방법은 [`server/README.md`](server/README.md). 띄우는 구성은 `../infra/`, CI 는 `.github/workflows/server.yml`
- `fake-scorer/`: 진짜 계산 서버가 나오기 전에 서버와 Unreal 연결을 시험하는 가짜 계산 서버(Python FastAPI). 명세 `docs/specs/02-interface.md` 4절의 `/evaluate`, `/recommend`, `/health`. [`fake-scorer/README.md`](fake-scorer/README.md)
- `yardsim/`: Unreal 을 켜지 않고 대응안의 실제값을 재는 콘솔 프로그램(C-11). [`yardsim/README.md`](yardsim/README.md)
- 맡는 일: 생산계획서 입력, 차량→칸 배정과 생산 지연·품질 보류 때의 재배치 계산, 언리얼에 결과 전송
- 맡지 않는 일: 로봇과 차량의 교통 정리, 화면 표시 (언리얼 담당)
- 주고받는 데이터 형식은 [`../docs/simulation.md`](../docs/simulation.md)를 따른다.
- 이 폴더에서 무시할 파일은 `backend/.gitignore`에 적는다.
- 비밀 값은 `.env`에 두고 커밋하지 않는다. 필요한 항목은 `.env.example`로 알린다.
