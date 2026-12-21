# infra

서버, DB, Prometheus, Grafana를 Docker Compose로 띄우는 구성이다.

## 파일

| 파일 | 쓰는 곳 | 서버 이미지 |
|---|---|---|
| `compose.yaml` | 노트북 | `backend/server`를 그 자리에서 빌드한다 |
| `compose.prod.yaml` | EC2 | GHCR에서 받는다 (`SERVER_TAG`, 기본 `develop`) |
| `.env.example` | 둘 다 | `.env`로 복사해서 값을 채운다. `.env`는 커밋하지 않는다 |
| `prometheus/prometheus.yml` | 둘 다 | Prometheus가 서버 지표를 모으는 설정 |

두 compose 파일은 server의 `build:`와 `image:` 한 줄만 다르다. 한쪽을 고치면 다른 쪽도 같이 고친다.

## 노트북에서 띄우기

```bash
cd infra
cp .env.example .env
# .env 에서 POSTGRES_PASSWORD, GRAFANA_ADMIN_PASSWORD 를 채운다
docker compose up -d --build
```

| 무엇 | 주소 |
|---|---|
| 서버 | http://localhost:8080 (`SERVER_PORT`) |
| Grafana | http://localhost:3000 |
| Prometheus | http://localhost:9090 |
| DB | localhost:5432 (`DB_HOST_PORT`) |

아직 develop에 합치지 않은 서버 코드를 시험할 때도 이 파일을 쓴다.

## 자동 배포

develop에 push되면(PR을 합칠 때 포함) `.github/workflows/server.yml`이 돈다. `backend/`, `infra/`, `.github/workflows/` 중 하나가 바뀌었을 때만 돈다.

1. **test-and-build**: `./gradlew test` → `docker build` → GHCR에 올린다
   - 이미지: `ghcr.io/hyundai-autoeversw/titanic-server`
   - 태그: 커밋 SHA와 `develop` 두 개
2. **deploy**: SSH로 EC2에 들어가서
   - `compose.prod.yaml`과 `prometheus/`를 `~/titanic/`에 복사한다
   - `docker compose -f compose.prod.yaml pull`
   - `docker compose -f compose.prod.yaml up -d --wait`

PR에서는 테스트와 이미지 빌드까지만 하고, GHCR에 올리기와 배포는 하지 않는다.

### GitHub Secrets

저장소 Settings → Secrets and variables → Actions에 넣는다.

| 이름 | 내용 |
|---|---|
| `EC2_HOST` | EC2 공인 IP |
| `EC2_USER` | `ubuntu` |
| `EC2_SSH_KEY` | 배포 전용 키의 비밀키. 짝인 공개키는 EC2의 `~/.ssh/authorized_keys`에 있다 |
| `EC2_KNOWN_HOSTS` | EC2의 호스트 키. 한 번 SSH로 접속한 PC의 `known_hosts`에서 그 IP로 시작하는 줄 |

EC2를 **중지했다가 다시 시작하면 공인 IP가 바뀐다**(탄력적 IP를 붙이지 않음). 그때는 `EC2_HOST`와 `EC2_KNOWN_HOSTS`를 다시 넣는다. 재부팅은 괜찮다.

### 새 EC2를 처음 준비할 때

1. Docker와 Docker Compose를 설치한다
2. `mkdir ~/titanic`
3. `.env.example`을 보고 `~/titanic/.env`를 만든다. `SERVER_PORT=80`으로 하고, 비밀번호는 노트북과 다른 값을 쓴다. `chmod 600 ~/titanic/.env`
4. 배포 키의 공개키를 `~/.ssh/authorized_keys`에 한 줄 추가한다
5. GHCR에 로그인한다. `read:packages` 권한만 있는 GitHub 토큰(classic)을 만들어서
   ```bash
   docker login ghcr.io -u <GitHub 아이디>
   ```
   비밀번호 칸에 토큰을 넣는다
6. 보안 그룹 인바운드
   - 22 (SSH): `0.0.0.0/0`. GitHub Actions 서버는 매번 IP가 바뀌어서 한 주소로 막을 수 없다. 비밀번호 로그인은 꺼져 있고 키로만 들어온다
   - 80 (HTTP): `0.0.0.0/0`

DB(5432), Prometheus(9090), Grafana(3000)는 `127.0.0.1`에만 열려 있어서 밖에서는 안 보인다. 볼 때는 SSH 터널을 쓴다.

```bash
ssh -i <키 파일> -L 3000:localhost:3000 -L 9090:localhost:9090 ubuntu@<EC2 주소>
# 그다음 노트북 브라우저에서 http://localhost:3000
```

### 손으로 다시 띄우기

자동 배포가 실패했거나 `.env`를 고친 뒤에는 EC2에서 직접 띄운다.

```bash
cd ~/titanic
docker compose -f compose.prod.yaml pull
docker compose -f compose.prod.yaml up -d --wait
docker compose -f compose.prod.yaml ps
docker compose -f compose.prod.yaml logs -f server
```

### 예전 이미지로 되돌리기

GHCR에는 커밋마다 이미지가 남아 있다. 되돌릴 커밋의 SHA(40자)를 넣는다.

```bash
cd ~/titanic
SERVER_TAG=<커밋 SHA> docker compose -f compose.prod.yaml up -d --wait
```

다음 자동 배포 때는 다시 `develop` 태그로 돌아간다. `SERVER_TAG`는 `.env`에 적지 않는다(적으면 자동 배포가 늘 그 이미지를 띄운다).

## 나중에 바꿀 것

- SSH 대신 SSM과 OIDC로 배포하면 22번을 닫을 수 있다
