# 가짜 계산 서버 이미지.
# 칸 목록(unreal/Content/Data/layout.json)을 함께 넣으려고 빌드 기준 폴더는 저장소 맨 위다.
# 보낼 파일은 옆의 Dockerfile.dockerignore 가 정한다 (BuildKit 이 -f 로 고른 Dockerfile 옆의 것을 쓴다).
#   docker build -f backend/fake-scorer/Dockerfile -t titanic-fake-scorer .
#   docker run --rm -p 8000:8000 titanic-fake-scorer
FROM python:3.12-slim

ENV PYTHONDONTWRITEBYTECODE=1 \
    PYTHONUNBUFFERED=1 \
    LAYOUT_JSON=/app/data/layout.json
WORKDIR /app

# 의존성은 드물게 바뀌므로 먼저 설치해 둔다
COPY backend/fake-scorer/requirements.txt .
RUN pip install --no-cache-dir -r requirements.txt

COPY unreal/Content/Data/layout.json data/layout.json
COPY backend/fake-scorer/app app

# 어느 커밋으로 만든 이미지인지. M4 의 scorer_version 으로 나간다
ARG TITANIC_REVISION=dev
ENV SCORER_VERSION=fake-scorer@${TITANIC_REVISION}

RUN useradd --system --no-create-home app
USER app

EXPOSE 8000
HEALTHCHECK --interval=10s --timeout=3s --retries=3 \
  CMD python -c "import urllib.request,sys; sys.exit(0 if urllib.request.urlopen('http://127.0.0.1:8000/health').status == 200 else 1)"

CMD ["uvicorn", "app.main:app", "--host", "0.0.0.0", "--port", "8000"]
