#!/usr/bin/env bash
# ==============================================================================
# Deployment Script — IT3180 Group 26 (Linux / WSL2)
# ==============================================================================
# Usage: ./deploy/scripts/deploy.sh <command>
#
# Commands:
#   setup     Check and auto-install required build/runtime dependencies.
#   up        Setup deps, prepare .env, start PostgreSQL 17, apply migrations
#             (001..013), build apartment_server, start server, check /api/health.
#   seed      Load db/seed/seed.sql into PostgreSQL (resets demo accounts).
#   migrate   Apply pending SQL migrations and print schema version.
#   build     Configure and compile C++20 targets (IT3180_BUILD_SERVER=ON).
#   test      Run CTest suites and HTTP integration scripts.
#   status    Print Docker container state, migration version, and /api/health.
#   down      Stop apartment_server and Docker Compose services.
#   reset     Stop services, remove pg_data volume, migrate, and seed.
#
# Environment overrides:
#   AUTO_INSTALL=1|0   Auto-install missing OS packages when online (default: 1)
#   BUILD_TYPE         Release | Debug (default: Release)
#   BUILD_DIR          CMake build directory (default: ./build-server)
#   BLUEMOON_PORT      HTTP port (default: 8080)
# ==============================================================================

set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT_DIR="$(cd "${SCRIPT_DIR}/../.." && pwd)"
BUILD_DIR="${BUILD_DIR:-${ROOT_DIR}/build-server}"
BUILD_TYPE="${BUILD_TYPE:-Release}"
AUTO_INSTALL="${AUTO_INSTALL:-1}"
CLI_BLUEMOON_PORT="${BLUEMOON_PORT:-${APP_PORT:-}}"
APP_PORT="${CLI_BLUEMOON_PORT:-8080}"
PID_FILE="${ROOT_DIR}/.apartment_server.pid"
LOG_FILE="${ROOT_DIR}/.apartment_server.log"

log()  { printf '[deploy] %s\n' "$*"; }
ok()   { printf '[  ok  ] %s\n' "$*"; }
warn() { printf '[ warn ] %s\n' "$*"; }
err()  { printf '[ fail ] %s\n' "$*" >&2; exit 1; }

run_privileged() {
    if [[ "$(id -u)" -eq 0 ]]; then
        "$@"
    elif command -v sudo >/dev/null 2>&1; then
        sudo "$@"
    else
        err "Root privileges or sudo required to run: $*"
    fi
}

has_internet() {
    if command -v curl >/dev/null 2>&1; then
        curl -sf --max-time 4 https://github.com >/dev/null 2>&1 && return 0
    fi
    if command -v getent >/dev/null 2>&1; then
        getent hosts github.com >/dev/null 2>&1 && return 0
    fi
    return 1
}

has_header() {
    local header="$1"
    for dir in /usr/include /usr/local/include /usr/include/postgresql /usr/include/x86_64-linux-gnu /usr/include/aarch64-linux-gnu; do
        [[ -f "${dir}/${header}" ]] && return 0
    done
    return 1
}

check_missing_deps() {
    local missing=()
    command -v git >/dev/null 2>&1 || missing+=("git")
    command -v cmake >/dev/null 2>&1 || missing+=("cmake")
    command -v g++ >/dev/null 2>&1 || missing+=("g++")
    command -v make >/dev/null 2>&1 || missing+=("make")
    command -v pkg-config >/dev/null 2>&1 || missing+=("pkg-config")
    command -v curl >/dev/null 2>&1 || missing+=("curl")
    command -v python3 >/dev/null 2>&1 || missing+=("python3")
    has_header "crypt.h" || missing+=("libcrypt-dev")
    has_header "libpq-fe.h" || missing+=("libpq-dev")
    has_header "asio.hpp" || missing+=("libasio-dev")
    printf '%s\n' "${missing[@]+"${missing[@]}"}"
}

install_native_deps() {
    if command -v apt-get >/dev/null 2>&1; then
        log "Installing build dependencies via apt-get..."
        run_privileged apt-get update
        run_privileged apt-get install -y \
            build-essential cmake git pkg-config \
            libpq-dev libcrypt-dev libasio-dev curl python3 postgresql-client
    elif command -v dnf >/dev/null 2>&1; then
        log "Installing build dependencies via dnf..."
        run_privileged dnf install -y \
            gcc-c++ make cmake git pkgconf-pkg-config \
            libpq-devel libxcrypt-devel asio-devel curl python3 postgresql
    elif command -v pacman >/dev/null 2>&1; then
        log "Installing build dependencies via pacman..."
        run_privileged pacman -Sy --noconfirm \
            base-devel cmake git pkgconf \
            postgresql-libs libxcrypt asio curl python
    else
        err "Unsupported package manager. Install: g++, make, cmake >= 3.20, git, libpq-dev, libcrypt-dev, libasio-dev, curl, python3."
    fi
}

ensure_docker() {
    if ! command -v docker >/dev/null 2>&1; then
        if [[ "${AUTO_INSTALL}" == "1" ]] && has_internet; then
            if command -v apt-get >/dev/null 2>&1; then
                log "Installing Docker Engine and Compose plugin via apt-get..."
                run_privileged apt-get update
                run_privileged apt-get install -y docker.io docker-compose-v2 || \
                    run_privileged apt-get install -y docker.io docker-compose
            else
                err "Docker not found. Install Docker Engine and Docker Compose v2, then re-run."
            fi
        else
            err "Docker not found. Install Docker Engine + Docker Compose v2."
        fi
    fi

    if ! docker info >/dev/null 2>&1; then
        if [[ "${AUTO_INSTALL}" == "1" ]] && command -v systemctl >/dev/null 2>&1; then
            if [[ "$(id -u)" -eq 0 ]] || [[ -t 0 ]] || sudo -n true 2>/dev/null; then
                warn "Docker daemon is not running; starting docker service..."
                run_privileged systemctl start docker || true
            fi
        fi
        docker info >/dev/null 2>&1 || err "Docker daemon is not reachable. Start Docker (e.g. 'sudo systemctl start docker' or Docker Desktop on Windows/WSL2) and verify user permissions."
    fi

    docker compose version >/dev/null 2>&1 || err "Docker Compose v2 ('docker compose') is required."
}

ensure_native_deps() {
    local missing
    missing="$(check_missing_deps | tr '\n' ' ' | sed 's/[[:space:]]*$//')"
    if [[ -n "${missing}" ]]; then
        warn "Missing dependencies: ${missing}"
        if [[ "${AUTO_INSTALL}" == "1" ]]; then
            if has_internet; then
                install_native_deps
            else
                err "Offline and missing dependencies (${missing}). Connect to the internet or install them manually."
            fi
        else
            err "AUTO_INSTALL=0 and missing dependencies (${missing}). Install them manually."
        fi
    fi
}

ensure_deps() {
    ensure_native_deps
    ensure_docker
    ok "All build and runtime dependencies are present."
}

strip_env_crlf() {
    local env_file="$1"
    if LC_ALL=C grep -q $'\r' "${env_file}" 2>/dev/null; then
        local tmp_file
        tmp_file="$(mktemp)"
        tr -d '\r' <"${env_file}" >"${tmp_file}"
        mv "${tmp_file}" "${env_file}"
        warn "Stripped CRLF line endings from ${env_file}."
    fi
}

apply_env_defaults() {
    export POSTGRES_HOST="${POSTGRES_HOST:-localhost}"
    export POSTGRES_PORT="${POSTGRES_PORT:-5432}"
    export POSTGRES_DB="${POSTGRES_DB:-apartment_db}"
    export POSTGRES_USER="${POSTGRES_USER:-app_user}"
    export POSTGRES_PASSWORD="${POSTGRES_PASSWORD:-dev_only_secret}"
    export DATABASE_URL="${DATABASE_URL:-postgres://${POSTGRES_USER}:${POSTGRES_PASSWORD}@${POSTGRES_HOST}:${POSTGRES_PORT}/${POSTGRES_DB}?sslmode=disable}"
    if [[ -n "${CLI_BLUEMOON_PORT}" ]]; then
        export BLUEMOON_PORT="${CLI_BLUEMOON_PORT}"
    else
        export BLUEMOON_PORT="${BLUEMOON_PORT:-${APP_PORT}}"
    fi
    APP_PORT="${BLUEMOON_PORT}"
}

load_env() {
    cd "${ROOT_DIR}"
    if [[ ! -f "${ROOT_DIR}/.env" ]]; then
        [[ -f "${ROOT_DIR}/.env.example" ]] || err "Missing .env.example"
        cp "${ROOT_DIR}/.env.example" "${ROOT_DIR}/.env"
        warn "Created .env from .env.example (local defaults)."
    fi
    strip_env_crlf "${ROOT_DIR}/.env"
    set -a
    # shellcheck disable=SC1091
    source "${ROOT_DIR}/.env"
    set +a
    apply_env_defaults
}

load_env_if_exists() {
    cd "${ROOT_DIR}"
    if [[ -f "${ROOT_DIR}/.env" ]]; then
        strip_env_crlf "${ROOT_DIR}/.env"
        set -a
        # shellcheck disable=SC1091
        source "${ROOT_DIR}/.env"
        set +a
    fi
    apply_env_defaults
}

start_db() {
    log "Starting PostgreSQL 17 container..."
    docker compose up -d postgres

    log "Waiting for PostgreSQL readiness..."
    local retries=30
    until docker compose exec -T postgres pg_isready -U "${POSTGRES_USER}" -d "${POSTGRES_DB}" >/dev/null 2>&1; do
        retries=$((retries - 1))
        [[ ${retries} -gt 0 ]] || err "PostgreSQL did not become ready in time."
        sleep 1
    done
    ok "PostgreSQL ready on ${POSTGRES_HOST}:${POSTGRES_PORT}/${POSTGRES_DB}."
}

run_migrations() {
    log "Applying SQL migrations (001..013)..."
    docker compose --profile tools run --rm migrate up
    local ver
    ver="$(docker compose --profile tools run --rm migrate version 2>&1 || true)"
    ok "Schema version: ${ver}."
}

run_seed() {
    warn "Loading db/seed/seed.sql (resets demo accounts/sessions)."
    docker compose exec -T postgres rm -rf /tmp/bluemoon-seed
    docker compose cp "${ROOT_DIR}/db/seed" postgres:/tmp/bluemoon-seed
    docker compose exec -T postgres bash -c \
        'cd /tmp/bluemoon-seed && psql -U "$1" -d "$2" -v ON_ERROR_STOP=1 -f seed.sql' \
        _ "${POSTGRES_USER}" "${POSTGRES_DB}"
    ok "Seed data loaded."
}

seed_if_empty() {
    local count
    count="$(docker compose exec -T postgres psql -U "${POSTGRES_USER}" -d "${POSTGRES_DB}" -tAc "SELECT COUNT(*) FROM users;" 2>/dev/null | tr -d '[:space:]' || true)"
    if [[ "${count}" == "0" ]]; then
        log "Database has no user accounts yet; loading initial seed data..."
        run_seed
    fi
}

build_app() {
    local cmake_extra=()
    local deps_present=0
    if [[ -d "${BUILD_DIR}/_deps/crow-src" && -d "${BUILD_DIR}/_deps/libpqxx-src" ]]; then
        deps_present=1
    fi
    if [[ "${deps_present}" -eq 0 ]] && ! has_internet; then
        err "Offline and FetchContent dependencies (libpqxx, Crow) are not cached in ${BUILD_DIR}/_deps. Connect to the internet for the first server build."
    fi
    if [[ "${deps_present}" -eq 1 ]] && ! has_internet; then
        cmake_extra+=("-DFETCHCONTENT_FULLY_DISCONNECTED=ON")
    fi

    log "Configuring CMake (${BUILD_TYPE}, IT3180_BUILD_SERVER=ON) in ${BUILD_DIR}..."
    cmake -B "${BUILD_DIR}" -S "${ROOT_DIR}" \
        -DCMAKE_BUILD_TYPE="${BUILD_TYPE}" \
        -DIT3180_BUILD_SERVER=ON \
        ${cmake_extra[@]+"${cmake_extra[@]}"}
    log "Compiling apartment_server and test targets..."
    cmake --build "${BUILD_DIR}" -j"$(nproc 2>/dev/null || echo 4)"
    ok "Built ${BUILD_DIR}/apartment_server."
}

stop_server() {
    if [[ -f "${PID_FILE}" ]]; then
        local pid
        pid="$(cat "${PID_FILE}")"
        if [[ -n "${pid}" ]] && kill -0 "${pid}" 2>/dev/null; then
            log "Stopping apartment_server (PID ${pid})..."
            kill "${pid}" || true
            local wait_i=10
            while kill -0 "${pid}" 2>/dev/null && [[ ${wait_i} -gt 0 ]]; do
                sleep 0.2
                wait_i=$((wait_i - 1))
            done
            kill -9 "${pid}" 2>/dev/null || true
        fi
        rm -f "${PID_FILE}"
    fi
}

start_server() {
    local bin="${BUILD_DIR}/apartment_server"
    [[ -x "${bin}" ]] || err "Binary not found: ${bin}. Run '$0 build' first."
    stop_server

    if curl -sf "http://127.0.0.1:${APP_PORT}/api/health" >/dev/null 2>&1; then
        err "Port ${APP_PORT} is already serving /api/health (orphan server?). Stop it or use another BLUEMOON_PORT."
    fi

    log "Starting apartment_server on http://127.0.0.1:${APP_PORT}..."
    cd "${ROOT_DIR}"
    if command -v setsid >/dev/null 2>&1; then
        nohup setsid "${bin}" >"${LOG_FILE}" 2>&1 </dev/null &
    else
        nohup "${bin}" >"${LOG_FILE}" 2>&1 </dev/null &
    fi
    local server_pid=$!
    echo "${server_pid}" >"${PID_FILE}"

    local retries=20
    until curl -sf "http://127.0.0.1:${APP_PORT}/api/health" >/dev/null 2>&1; do
        if ! kill -0 "${server_pid}" 2>/dev/null; then
            rm -f "${PID_FILE}"
            tail -n 30 "${LOG_FILE}" >&2 || true
            err "apartment_server exited before becoming healthy (port ${APP_PORT} may be in use or PostgreSQL is unreachable)."
        fi
        retries=$((retries - 1))
        if [[ ${retries} -le 0 ]]; then
            stop_server
            tail -n 30 "${LOG_FILE}" >&2 || true
            err "Healthcheck failed on http://127.0.0.1:${APP_PORT}/api/health."
        fi
        sleep 1
    done
    if ! kill -0 "${server_pid}" 2>/dev/null; then
        rm -f "${PID_FILE}"
        tail -n 30 "${LOG_FILE}" >&2 || true
        err "Port ${APP_PORT} responded, but started apartment_server (PID ${server_pid}) exited (another process may be using port ${APP_PORT})."
    fi
    ok "Server running (PID ${server_pid}) at http://localhost:${APP_PORT}/login.html"
}

run_tests() {
    [[ -x "${BUILD_DIR}/apartment_server" ]] || build_app
    log "Running CTest unit suites..."
    ctest --test-dir "${BUILD_DIR}" --output-on-failure
    ok "CTest unit suites passed."

    if curl -sf "http://127.0.0.1:${APP_PORT}/api/health" >/dev/null 2>&1; then
        log "Running US-01 HTTP integration tests against http://127.0.0.1:${APP_PORT}..."
        if ! BASE_URL="http://127.0.0.1:${APP_PORT}" bash "${ROOT_DIR}/tests/integration/test_us01_http.sh"; then
            err "US-01 HTTP integration tests failed. If accounts are not seeded yet, run '$0 seed' first."
        fi
    else
        warn "Server not running on port ${APP_PORT}; skipped US-01 HTTP integration tests. Run '$0 up' and '$0 seed' first."
    fi

    if command -v docker >/dev/null 2>&1 && docker info >/dev/null 2>&1 && \
       docker compose exec -T postgres pg_isready -U "${POSTGRES_USER}" -d "${POSTGRES_DB}" >/dev/null 2>&1; then
        log "Running US-10/US-12/US-06/US-18/US-19..21 HTTP integration tests..."
        bash "${ROOT_DIR}/tests/integration/test_us10_http.sh" "${BUILD_DIR}/apartment_server" \
            --with-reports --with-households --with-profile --with-transitions \
            --with-residency-report --with-contributions
        ok "HTTP integration tests passed."
    else
        warn "PostgreSQL container is not running; skipped isolated HTTP integration tests (test_us10_http.sh)."
    fi
}

show_status() {
    docker compose ps
    echo "--- Migration Version ---"
    docker compose --profile tools run --rm migrate version 2>&1 || true
    echo "--- Server Health ---"
    if curl -sf "http://127.0.0.1:${APP_PORT}/api/health"; then
        echo ""
        ok "API healthy on port ${APP_PORT}."
    else
        warn "Server not responding on http://127.0.0.1:${APP_PORT}/api/health."
    fi
}

cmd="${1:-help}"
case "${cmd}" in
    setup)
        ensure_deps
        ;;
    up)
        ensure_deps
        load_env
        start_db
        run_migrations
        seed_if_empty
        build_app
        start_server
        ;;
    migrate)
        ensure_docker
        load_env
        start_db
        run_migrations
        ;;
    seed)
        ensure_docker
        load_env
        start_db
        run_seed
        ;;
    build)
        ensure_native_deps
        load_env
        build_app
        ;;
    test)
        ensure_native_deps
        load_env
        run_tests
        ;;
    status)
        load_env_if_exists
        if command -v docker >/dev/null 2>&1 && docker info >/dev/null 2>&1; then
            show_status
        else
            warn "Docker daemon is not reachable; skipping container and migration checks."
            echo "--- Server Health ---"
            if curl -sf "http://127.0.0.1:${APP_PORT}/api/health"; then
                echo ""
                ok "API healthy on port ${APP_PORT}."
            else
                warn "Server not responding on http://127.0.0.1:${APP_PORT}/api/health."
            fi
        fi
        ;;
    down)
        load_env_if_exists
        stop_server
        if command -v docker >/dev/null 2>&1 && docker info >/dev/null 2>&1; then
            docker compose down
        fi
        ok "All services stopped."
        ;;
    reset)
        ensure_docker
        load_env
        stop_server
        docker compose down -v
        start_db
        run_migrations
        run_seed
        ok "Database reset, migrated, and seeded. Run '$0 up' to start apartment_server."
        ;;
    help|-h|--help)
        sed -n '2,23p' "$0"
        ;;
    *)
        err "Unknown command '${cmd}'. Run '$0 help' for usage."
        ;;
esac
