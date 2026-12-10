# US-01 local login and HTTP startup

This first vertical slice implements the existing Auth interface with real bcrypt
verification, PostgreSQL accounts/sessions/login_history, and a local Crow server.
It does not implement Household HTTP routes, fee collection, registration or password changes.
The landing page is a minimal authenticated home, not the full Household UI.

## WSL Ubuntu

Install the dependencies (CMake >= 3.20; GCC with C++20):

```sh
sudo apt update
sudo apt install -y build-essential cmake git libpq-dev libcrypt-dev libasio-dev curl
```

Follow `deploy/INSTALL.md` to start and migrate a **disposable local** PostgreSQL
instance. Seed resets account/session data. Never run seed on a shared or real database.

```sh
docker compose up -d postgres
docker compose --profile tools run --rm migrate up
docker compose cp db/seed postgres:/tmp/bluemoon-seed
docker compose exec -T postgres psql -v ON_ERROR_STOP=1 -U app_user -d apartment_db -f /tmp/bluemoon-seed/seed.sql
```

From the repository root, configure in a fresh build directory if you previously
built against the system libpqxx. The server build fetches Crow and builds the
pinned libpqxx release using the same C++ standard as the application.

```sh
cmake -S . -B "$HOME/build/it3180-server" -DCMAKE_BUILD_TYPE=Debug -DIT3180_BUILD_SERVER=ON
cmake --build "$HOME/build/it3180-server" --parallel 2
ctest --test-dir "$HOME/build/it3180-server" --output-on-failure
export DATABASE_URL='postgres://app_user:dev_only_secret@127.0.0.1:5432/apartment_db?sslmode=disable'
"$HOME/build/it3180-server/apartment_server"
```

The server binds to loopback on port 8080. Open http://localhost:8080/ and sign
in with a development account from `deploy/INSTALL.md`. It uses an HttpOnly,
SameSite=Strict cookie. For a deployed system, require HTTPS and Secure cookies;
this implementation is deliberately local-only. Do not expose the development seed accounts.

From a second terminal at the repository root:

```sh
bash tests/integration/test_us01_http.sh
```

## Kiểm thử tích hợp thu phí (US-10)

Sau khi build `apartment_server` và bật PostgreSQL của Docker Compose, chạy từ
thư mục repo trên WSL:

```sh
bash tests/integration/test_us10_http.sh "$HOME/build/it3180-server/apartment_server"
# Thêm kiểm tra báo cáo US-12 trên cùng bộ dữ liệu, nếu đã có module Report:
bash tests/integration/test_us10_http.sh "$HOME/build/it3180-server/apartment_server" --with-reports
```

Script cần `curl` và `python3`. Nó chạy các migration và nạp tài khoản mẫu vào
một cơ sở dữ liệu tạm, khởi động server tại cổng 18082 rồi dọn cơ sở dữ liệu sau
khi chạy. Có thể chọn cổng khác qua `BLUEMOON_TEST_PORT`.

The standard CMake build remains available without Crow or libpqxx.

## API additions for review

- `GET /api/health`: returns 200 when the three auth tables exist, otherwise 503.
- `POST /api/auth/login`: JSON `username`, `password`. 200 with `data.username`,
  `data.role` (`BQT` or `THU_QUY`) and `Set-Cookie: session_id=...`. 400 invalid
  input, 401 invalid credentials, 423 locked (includes unlock time in UTC).
- `GET /api/auth/me`: proposed authenticated endpoint to recover username/role.
- `POST /api/auth/logout`: ends the session and expires the cookie.
- `ISessionAuthorizer` remains the server-side authority for permission checks.

Login verifies existing bcrypt hashes rather than generating new ones; password
creation and change belong to US-15 and US-02. Usernames are case-insensitive per
schema and this local slice limits usernames to 64 UTF-8 bytes and passwords to 72
UTF-8 bytes to avoid bcrypt truncation. Five consecutive invalid passwords cause
attempt six to be blocked for 15 minutes per US-01 AC #5. Sessions expire after
30 minutes of inactivity. Valid authorized calls refresh the last activity.

## Remaining work

Connect Household, Report, Fee and Payment HTTP routes with PostgreSQL-backed
repositories. Add the opt-in server build and HTTP integration test to CI. Review
session transport and security before a non-local deployment.
