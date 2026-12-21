# 계산 서버 이미지 (C-05). 도현의 가짜 계산 서버(backend/fake-scorer/Dockerfile)와 같은 모양이라 서버는 이미지만 바꿔 끼운다.
# 운항 계획(unreal/Content/Data/sim/sailing_plan.csv)을 함께 넣으려고 빌드 기준 폴더는 저장소 맨 위다.
# 보낼 파일은 옆의 Dockerfile.dockerignore 가 정한다 (BuildKit 이 -f 로 고른 Dockerfile 옆의 것을 쓴다).
#   docker build -f backend/scorer/Dockerfile -t titanic-scorer .
#   docker run --rm -p 8000:8000 titanic-scorer
FROM python:3.12-slim

ENV PYTHONDONTWRITEBYTECODE=1 \
    PYTHONUNBUFFERED=1 \
    SAILING_PLAN=/app/data/sailing_plan.csv
WORKDIR /app

# 의존성은 드물게 바뀌므로 먼저 설치해 둔다
COPY backend/scorer/requirements.txt .
RUN pip install --no-cache-dir -r requirements.txt

# 칸 구조(yard_slots.csv, yard_access.csv)와 시연 생산계획서. 요청의 yard.plan_ref 로 data/demo 에서 찾는다(PLAN_DIR 로 바꿀 수 있다)
COPY backend/scorer/data/yard_slots.csv backend/scorer/data/yard_access.csv data/
COPY backend/scorer/data/demo/production_plan.csv data/demo/
# 운항 계획. 요청에 yard.ships 가 없거나 load_start_s 가 빠졌을 때 채운다
COPY unreal/Content/Data/sim/sailing_plan.csv data/sailing_plan.csv
COPY backend/scorer/model model
COPY backend/scorer/app app

# 어느 커밋으로 만든 이미지인지. M4 의 scorer_version 으로 나간다
ARG TITANIC_REVISION=dev
ENV SCORER_VERSION=scorer@${TITANIC_REVISION}

RUN useradd --system --no-create-home app
USER app

EXPOSE 8000
HEALTHCHECK --interval=10s --timeout=3s --retries=3 \
  CMD python -c "import urllib.request,sys; sys.exit(0 if urllib.request.urlopen('http://127.0.0.1:8000/health').status == 200 else 1)"

CMD ["uvicorn", "app.main:app", "--host", "0.0.0.0", "--port", "8000"]
