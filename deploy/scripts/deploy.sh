#!/usr/bin/env bash
# ==============================================================================
# Deployment Script — IT3180 Group 26
# ==============================================================================
# Usage: ./deploy/scripts/deploy.sh <command>
#
# Commands:
#   up        Prepare .env, start PostgreSQL, apply migrations (001..013),
#             build apartment_server, start server, verify /api/health.
#   seed      Load db/seed/seed.sql into PostgreSQL.
#   migrate   Apply migrations up and print current version.
#   build     Configure and compile C++20 targets (IT3180_BUILD_SERVER=ON).
#   test      Run CTest suites and HTTP integration scripts when server is up.
#   status    Print container status, migration version, and /api/health.
#   down      Stop apartment_server and Docker Compose services.
#   reset     Stop services, remove pg_data volume, migrate, and seed.
# ==============================================================================

set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT_DIR="$(cd "${SCRIPT_DIR}/../.." && pwd)"
BUILD_DIR="${BUILD_DIR:-${ROOT_DIR}/build-server}"
BUILD_TYPE="${BUILD_TYPE:-Release}"
APP_PORT="${APP_PORT:-8080}"
PID_FILE="${ROOT_DIR}/.apartment_server.pid"
LOG_FILE="${ROOT_DIR}/.apartment_server.log"

log()  { printf '\033[1;34m[deploy]\033[0m %s\n' "$*"; }
ok()   { printf '\033[1;32m[  ok  ]\033[0m %s\n' "$*"; }
warn() { printf '\033[1;33m[ warn ]\033[0m %s\n' "$*"; }
err()  { printf '\033[1;31m[ fail ]\033[0m %s\n' "$*" >&2; exit 1; }

require_cmd() {
    command -v "$1" >/dev/null 2>&1 || err "Missing required command: $1"
}

load_env() {
    cd "${ROOT_DIR}"
    if [[ ! -f "${ROOT_DIR}/.env" ]]; then
        [[ -f "${ROOT_DIR}/.env.example" ]] || err "Missing .env.example"
        cp "${ROOT_DIR}/.env.example" "${ROOT_DIR}/.env"
        warn "Created .env from .env.example (local development defaults)."
    fi
    set -a
    # shellcheck disable=SC1091
    source "${ROOT_DIR}/.env"
    set +a
    export POSTGRES_HOST="${POSTGRES_HOST:-localhost}"
    export POSTGRES_PORT="${POSTGRES_PORT:-5432}"
    export POSTGRES_DB="${POSTGRES_DB:-apartment_db}"
    export POSTGRES_USER="${POSTGRES_USER:-app_user}"
    export POSTGRES_PASSWORD="${POSTGRES_PASSWORD:-dev_only_secret}"
    export DATABASE_URL="${DATABASE_URL:-postgres://${POSTGRES_USER}:${POSTGRES_PASSWORD}@${POSTGRES_HOST}:${POSTGRES_PORT}/${POSTGRES_DB}?sslmode=disable}"
    export BLUEMOON_PORT="${BLUEMOON_PORT:-${APP_PORT}}"
    APP_PORT="${BLUEMOON_PORT}"
}

start_db() {
    require_cmd docker
    log "Starting PostgreSQL 17 via Docker Compose..."
    docker compose up -d postgres

    log "Waiting for PostgreSQL healthcheck..."
    local retries=30
    until docker compose exec -T postgres pg_isready -U "${POSTGRES_USER}" -d "${POSTGRES_DB}" >/dev/null 2>&1; do
        retries=$((retries - 1))
        [[ ${retries} -gt 0 ]] || err "PostgreSQL did not become ready in time."
        sleep 1
    done
    ok "PostgreSQL is healthy on ${POSTGRES_HOST}:${POSTGRES_PORT}/${POSTGRES_DB}."
}

run_migrations() {
    require_cmd docker
    log "Applying SQL migrations (db/migrations/001..013)..."
    docker compose --profile tools run --rm migrate up
    local ver
    ver="$(docker compose --profile tools run --rm migrate version 2>&1 || true)"
    ok "Migrations up to date (version: ${ver})."
}

run_seed() {
    require_cmd docker
    warn "Seeding local database with db/seed/seed.sql (resets demo accounts)."
    docker compose cp "${ROOT_DIR}/db/seed" postgres:/tmp/bluemoon-seed
    docker compose exec -T postgres bash -c \
        "cd /tmp/bluemoon-seed && psql -U '${POSTGRES_USER}' -d '${POSTGRES_DB}' -v ON_ERROR_STOP=1 -f seed.sql"
    ok "Seed data loaded."
}

build_app() {
    require_cmd cmake
    require_cmd g++
    log "Configuring CMake (${BUILD_TYPE}, IT3180_BUILD_SERVER=ON) in ${BUILD_DIR}..."
    cmake -B "${BUILD_DIR}" -S "${ROOT_DIR}" \
        -DCMAKE_BUILD_TYPE="${BUILD_TYPE}" \
        -DIT3180_BUILD_SERVER=ON
    log "Compiling apartment_server and unit tests..."
    cmake --build "${BUILD_DIR}" -j"$(nproc 2>/dev/null || echo 4)"
    ok "Build succeeded: ${BUILD_DIR}/apartment_server"
}

stop_server() {
    if [[ -f "${PID_FILE}" ]]; then
        local pid
        pid="$(cat "${PID_FILE}")"
        if kill -0 "${pid}" 2>/dev/null; then
            log "Stopping apartment_server (PID ${pid})..."
            kill "${pid}" || true
            sleep 1
            kill -9 "${pid}" 2>/dev/null || true
        fi
        rm -f "${PID_FILE}"
    fi
}

start_server() {
    local bin="${BUILD_DIR}/apartment_server"
    [[ -x "${bin}" ]] || err "Server binary not found at ${bin}. Run '$0 build' first."
    stop_server

    log "Launching apartment_server on http://localhost:${APP_PORT}..."
    cd "${ROOT_DIR}"
    nohup "${bin}" >"${LOG_FILE}" 2>&1 &
    echo $! >"${PID_FILE}"

    if command -v curl >/dev/null 2>&1; then
        local retries=20
        until curl -sf "http://127.0.0.1:${APP_PORT}/api/health" >/dev/null 2>&1; do
            retries=$((retries - 1))
            if [[ ${retries} -le 0 ]]; then
                warn "Last 30 lines of ${LOG_FILE}:"
                tail -n 30 "${LOG_FILE}" >&2 || true
                err "Healthcheck failed on http://127.0.0.1:${APP_PORT}/api/health"
            fi
            sleep 1
        done
    fi
    ok "Server running (PID $(cat "${PID_FILE}")) — open http://localhost:${APP_PORT}/login.html"
}

run_tests() {
    require_cmd ctest
    [[ -d "${BUILD_DIR}" ]] || build_app
    log "Running CTest unit test suites..."
    ctest --test-dir "${BUILD_DIR}" --output-on-failure
    ok "All CTest suites passed."

    if command -v curl >/dev/null 2>&1 && curl -sf "http://127.0.0.1:${APP_PORT}/api/health" >/dev/null 2>&1; then
        log "Running HTTP integration tests against http://127.0.0.1:${APP_PORT}..."
        bash "${ROOT_DIR}/tests/integration/test_us01_http.sh"
        bash "${ROOT_DIR}/tests/integration/test_us10_http.sh"
        ok "HTTP integration tests passed."
    else
        warn "Server not running on port ${APP_PORT}; skipped HTTP integration scripts."
    fi
}

show_status() {
    docker compose ps
    echo "--- Migration Version ---"
    docker compose --profile tools run --rm migrate version 2>&1 || true
    echo "--- Server Health ---"
    if command -v curl >/dev/null 2>&1 && curl -sf "http://127.0.0.1:${APP_PORT}/api/health"; then
        echo ""
        ok "API healthy on port ${APP_PORT}"
    else
        warn "Server not responding on http://127.0.0.1:${APP_PORT}/api/health"
    fi
}

cmd="${1:-help}"
case "${cmd}" in
    up)
        load_env
        start_db
        run_migrations
        build_app
        start_server
        ;;
    migrate)
        load_env
        start_db
        run_migrations
        ;;
    seed)
        load_env
        start_db
        run_seed
        ;;
    build)
        load_env
        build_app
        ;;
    test)
        load_env
        run_tests
        ;;
    status)
        load_env
        show_status
        ;;
    down)
        load_env
        stop_server
        docker compose down
        ok "All services stopped."
        ;;
    reset)
        load_env
        stop_server
        docker compose down -v
        start_db
        run_migrations
        run_seed
        ok "Database reset, migrated, and seeded."
        ;;
    help|-h|--help)
        sed -n '2,20p' "$0"
        ;;
    *)
        err "Unknown command '${cmd}'. Run '$0 help' for usage."
        ;;
esac
