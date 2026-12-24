# Deployment Guide

## 1. Quickstart

### Linux (Ubuntu / Debian / Fedora / Arch)

```bash
git clone https://github.com/SonDo0111/IT3180-Group26.git
cd IT3180-Group26
./deploy/scripts/deploy.sh up
./deploy/scripts/deploy.sh seed
```

Open `http://localhost:8080/login.html`.

### Windows 10 / 11 (PowerShell + WSL2 + Docker Desktop)

```powershell
Set-ExecutionPolicy -Scope Process -ExecutionPolicy Bypass
.\deploy\scripts\deploy.ps1 up
.\deploy\scripts\deploy.ps1 seed
```

Open `http://localhost:8080/login.html`.

Requirements on Windows: WSL2 (`Ubuntu`) and Docker Desktop with **Settings → Resources → WSL Integration** enabled. When online, `deploy.ps1` installs missing components via `wsl --install -d Ubuntu` and `winget`.

Disable automatic package installation with `AUTO_INSTALL=0` (Linux) or `-NoAutoInstall` (Windows).

## 2. Script Commands

| Command   | Action                                                                                                                                  |
| --------- | --------------------------------------------------------------------------------------------------------------------------------------- |
| `setup`   | Check and install missing build/runtime dependencies.                                                                                   |
| `up`      | Run `setup`, create `.env`, start PostgreSQL 17, apply migrations `001..013`, build and start `apartment_server`, verify `/api/health`. |
| `seed`    | Load `db/seed/seed.sql` (resets demo accounts and sessions).                                                                            |
| `migrate` | Apply migrations up and print schema version (`13`).                                                                                    |
| `build`   | Configure and build CMake targets (`-DIT3180_BUILD_SERVER=ON`).                                                                         |
| `test`    | Run CTest unit suites and HTTP integration scripts.                                                                                     |
| `status`  | Print container status, migration version, and `/api/health`.                                                                           |
| `down`    | Stop `apartment_server` and Docker Compose containers (keeps `pg_data`).                                                                |
| `reset`   | Stop services, delete `pg_data`, recreate PostgreSQL, migrate, and seed.                                                                |

Overrides:

```bash
BLUEMOON_PORT=9090 BUILD_TYPE=Debug AUTO_INSTALL=0 ./deploy/scripts/deploy.sh up
```

```powershell
.\deploy\scripts\deploy.ps1 up -Port 9090 -BuildType Debug -NoAutoInstall
```

## 3. Manual Setup (Linux / WSL2)

Install packages (Ubuntu/Debian):

```bash
sudo apt-get update
sudo apt-get install -y \
  build-essential cmake git pkg-config \
  libpq-dev libcrypt-dev libasio-dev curl python3 postgresql-client
```

Create `.env`:

```bash
cp .env.example .env
```

Start PostgreSQL 17 and apply migrations `001..013`:

```bash
docker compose up -d postgres
docker compose --profile tools run --rm migrate up
docker compose --profile tools run --rm migrate version
```

Load seed data (disposable local DB only):

```bash
docker compose cp db/seed postgres:/tmp/bluemoon-seed
docker compose exec -T postgres bash -c \
  "cd /tmp/bluemoon-seed && psql -U app_user -d apartment_db -v ON_ERROR_STOP=1 -f seed.sql"
```

Build and run `apartment_server` from the repository root:

```bash
cmake -B build-server -S . -DCMAKE_BUILD_TYPE=Release -DIT3180_BUILD_SERVER=ON
cmake --build build-server -j$(nproc)
set -a && source .env && set +a
./build-server/apartment_server
```

Verify health:

```bash
curl -i http://127.0.0.1:8080/api/health
```

## 4. Environment Variables

| Variable            | Default                                                                           |
| ------------------- | --------------------------------------------------------------------------------- |
| `POSTGRES_HOST`     | `localhost`                                                                       |
| `POSTGRES_PORT`     | `5432`                                                                            |
| `POSTGRES_DB`       | `apartment_db`                                                                    |
| `POSTGRES_USER`     | `app_user`                                                                        |
| `POSTGRES_PASSWORD` | `dev_only_secret`                                                                 |
| `DATABASE_URL`      | `postgres://app_user:dev_only_secret@localhost:5432/apartment_db?sslmode=disable` |
| `BLUEMOON_PORT`     | `8080`                                                                            |

## 5. Web Routes & Sample Accounts

### Routes (`http://localhost:8080`)

| Path                     | Scope                                                        | Roles                   |
| ------------------------ | ------------------------------------------------------------ | ----------------------- |
| `/login.html`            | Auth, password change, profile, registration codes           | All / `BQT`             |
| `/household/index.html`  | Households, residents, temporary residency, lifecycle, split | `BQT` (read: `THU_QUY`) |
| `/fees.html`             | Fee catalog, unit prices, price history                      | `BQT`, `THU_QUY`        |
| `/invoices.html`         | Monthly invoices, payments, credit balance, receipt void     | `THU_QUY` (view: `BQT`) |
| `/contributions.html`    | Voluntary campaigns, receipts, Excel export                  | `BQT`, `THU_QUY`        |
| `/reports.html`          | Revenue, overdue debt, payment lookup, CSV export            | `BQT`, `THU_QUY`        |
| `/residency-report.html` | Residency statistics, Excel export                           | `BQT`                   |

### Sample Accounts (`db/seed/001_seed_accounts.sql`)

| Username        | Password       | Role      | Status     |
| --------------- | -------------- | --------- | ---------- |
| `admin`         | `Admin@123`    | `BQT`     | `ACTIVE`   |
| `thuquy01`      | `Thuquy@123`   | `THU_QUY` | `ACTIVE`   |
| `user_disabled` | `Password@123` | `THU_QUY` | `DISABLED` |
| `user_locked`   | `Password@123` | `THU_QUY` | `LOCKED`   |
| `user_expired`  | `Password@123` | `THU_QUY` | `LOCKED`   |
| `user_attempts` | `Password@123` | `THU_QUY` | `ACTIVE`   |

## 6. Tests & Backup

```bash
# Offline unit tests
cmake -B build -S . -DCMAKE_BUILD_TYPE=Debug
cmake --build build -j$(nproc)
ctest --test-dir build --output-on-failure

# Full unit + HTTP integration tests
./deploy/scripts/deploy.sh test

# Backup
docker compose exec -T postgres pg_dump -U app_user -d apartment_db > backup_$(date +%Y%m%d_%H%M%S).sql

# Restore
docker compose exec -T postgres psql -U app_user -d apartment_db -v ON_ERROR_STOP=1 < backup_YYYYMMDD_HHMMSS.sql
```

## 7. Troubleshooting

- **Port `5432` in use:** Update `POSTGRES_PORT` and `DATABASE_URL` in `.env`.
- **Port `8080` in use:** Set `BLUEMOON_PORT=8081` (Linux) or `-Port 8081` (Windows).
- **Web routes return 404:** Start `apartment_server` from the repository root.
- **Docker permission denied:** Run `sudo usermod -aG docker "$USER"` and start a new shell.
- **Logs:** Inspect `.apartment_server.log` and `docker compose logs postgres`.
