
# Installation Guide — IT3180 Group 26

## 1. Prerequisites

- Git
- Docker and Docker Compose
- C++20, C++17 compatible compiler
- CMake >= 3.20
- Make or Ninja
- clang-format
- libpqxx (PostgreSQL C++ driver)

Windows users can use WSL2 with Ubuntu.

## 2. Clone Repository

```bash
git clone https://github.com/SonDo0111/IT3180-Group26.git
cd IT3180-Group26
```

## 3. Environment Configuration

Create a local environment configuration file:

```bash
cp .env.example .env
```

Default PostgreSQL configuration:

| Parameter | Value |
|-----------|-------|
| Host | localhost |
| Port | 5432 |
| Database | apartment_db |
| Username | app_user |
| Password | dev_only_secret |

These credentials are for development and testing only.
Do not commit the .env file or real credentials.

## 4. Start PostgreSQL

```bash
docker compose up -d postgres
docker compose ps
```

Wait until the PostgreSQL service is healthy.

## 5. Run Database Migrations

```bash
docker compose --profile tools run --rm migrate up
```

Check the current migration version:

```bash
docker compose --profile tools run --rm migrate version
```

The initial database schema contains:

- accounts
- sessions
- login_history

## 6. Seed Test Data

WARNING: The account seed resets all accounts, sessions
and login history. Run it only on a disposable local
development/test database.

Copy the seed scripts into the PostgreSQL container:

```bash
docker compose cp db/seed postgres:/tmp/bluemoon-seed
```

Execute the seed scripts:

```bash
docker compose exec -T postgres psql -v ON_ERROR_STOP=1 -U app_user -d apartment_db -f /tmp/bluemoon-seed/seed.sql
```

## 7. Verify Database

Connect to PostgreSQL:

```bash
docker compose exec postgres psql -U app_user -d apartment_db
```

List tables:

```sql
\dt
```

Check sample accounts:

```sql
SELECT id, username, role, status FROM accounts;
```

Exit PostgreSQL:

```sql
\q
```

## 8. Sample Accounts

| Username | Password | Role | Status |
|----------|----------|------|--------|
| admin | Admin@123 | BQT | ACTIVE |
| thuquy01 | Thuquy@123 | THU_QUY | ACTIVE |
| user_disabled | Password@123 | THU_QUY | DISABLED |
| user_locked | Password@123 | THU_QUY | LOCKED |
| user_expired | Password@123 | THU_QUY | LOCKED |
| user_attempts | Password@123 | THU_QUY | ACTIVE |

Lockout and failed-attempt test states are relative to
the time when the seed is executed.

## 9. Build and Run Application

Pending implementation of CMake build configuration
and application entry point.

Refer to README.md and docs/architecture.md.

## 10. Stop Database

```bash
docker compose down
```

Database data is preserved in the Docker volume.

## 11. Troubleshooting

- Ensure Docker is running.
- Check whether port 5432 is already in use.
- Verify the environment configuration in .env.
- Check PostgreSQL logs:

```bash
docker compose logs postgres
```
