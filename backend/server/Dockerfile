# 미리 보기 서버 이미지.
# 빌드 기준 폴더는 backend/server 다 (.dockerignore 가 여기에 있다).
#   cd backend/server
#   docker build -t titanic-server .

# ---------- 1단계: jar 만들기 ----------
# 컴파일러가 필요해 JDK 를 쓴다. 이 단계는 jar 만 넘기고 버려진다
FROM eclipse-temurin:21-jdk AS build
WORKDIR /workspace

# 빌드 설정 파일만 먼저 복사한다.
# Docker 는 줄마다 결과를 저장해 두고, 그 줄에 들어간 파일이 바뀌지 않았으면 다시 실행하지 않는다.
# 설정 파일은 드물게 바뀌므로, 소스만 고쳤을 때는 아래의 내려받기를 건너뛴다
COPY gradlew settings.gradle build.gradle ./
COPY gradle gradle

# 윈도우에서 받은 저장소는 gradlew 의 줄 끝이 CRLF 일 수 있어 LF 로 고치고, 실행 권한을 준다.
# 그다음 Gradle 과 의존성 정보를 미리 받아 둔다 (출력은 길어서 버린다)
RUN sed -i 's/\r$//' gradlew \
 && chmod +x gradlew \
 && ./gradlew --no-daemon dependencies > /dev/null

# 소스는 자주 바뀌므로 맨 나중에 복사한다
COPY src src

# 실행 가능한 jar 하나를 만든다 (build/libs 아래).
# 테스트는 Testcontainers 가 Docker 를 필요로 해서 여기서 돌리지 않는다. 노트북과 CI 에서 따로 돌린다
RUN ./gradlew --no-daemon bootJar -x test

# ---------- 2단계: 실행 ----------
# 실행에는 컴파일러가 필요 없어 JRE 만 쓴다. 최종 이미지는 이 단계다
FROM eclipse-temurin:21-jre
WORKDIR /app

# 서버를 root 가 아닌 사용자로 돌린다. 서버가 뚫려도 컨테이너 안에서 할 수 있는 일을 줄인다
RUN useradd --system --no-create-home app

# 1단계에서 만든 jar 만 가져온다. bootJar 만 실행했으므로 jar 는 하나다
COPY --from=build /workspace/build/libs/*.jar app.jar

USER app

# 서버는 컨테이너 안에서 8080 으로 뜬다. 문서용 표시이고, 실제로 여는 것은 compose 의 ports 다
EXPOSE 8080

ENTRYPOINT ["java", "-jar", "app.jar"]