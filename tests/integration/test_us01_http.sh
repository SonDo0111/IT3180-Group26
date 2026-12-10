#!/usr/bin/env bash
# Run only against a disposable local development database seeded with 001_seed_accounts.sql.
set -eu
base_url=${BASE_URL:-http://localhost:8080}
work_dir=$(mktemp -d)
trap 'rm -rf "$work_dir"' EXIT
request() {
    expected=$1
    shift
    actual=$(curl -sS -o "$work_dir/response.json" -w '%{http_code}' "$@")
    if [ "$actual" != "$expected" ]; then
        echo "Expected $expected, got $actual" >&2
        cat "$work_dir/response.json" >&2
        exit 1
    fi
}
request 200 "$base_url/api/health"
request 401 "$base_url/api/auth/me"
request 400 -H 'Content-Type: application/json' -d '{"username":"","password":""}' \
    "$base_url/api/auth/login"
request 401 -H 'Content-Type: application/json' -d '{"username":"admin","password":"wrong"}' \
    "$base_url/api/auth/login"
request 200 -c "$work_dir/cookies" -H 'Content-Type: application/json' \
    -d '{"username":"admin","password":"Admin@123"}' "$base_url/api/auth/login"
grep -q '"BQT"' "$work_dir/response.json"
request 200 -b "$work_dir/cookies" "$base_url/api/auth/me"
request 200 -b "$work_dir/cookies" -X POST "$base_url/api/auth/logout"
request 401 -b "$work_dir/cookies" "$base_url/api/auth/me"
request 200 -c "$work_dir/cookies" -H 'Content-Type: application/json' \
    -d '{"username":"thuquy01","password":"Thuquy@123"}' "$base_url/api/auth/login"
grep -q '"THU_QUY"' "$work_dir/response.json"
request 200 -b "$work_dir/cookies" -X POST "$base_url/api/auth/logout"
echo '[PASS] US-01 local HTTP login/logout smoke test.'
