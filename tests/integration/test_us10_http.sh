#!/usr/bin/env bash
# Kiểm thử bằng CSDL tạm bên trong PostgreSQL của Docker Compose local.
set -euo pipefail
server=${1:?Usage: bash tests/integration/test_us10_http.sh /path/to/apartment_server [options]}
shift
with_reports=no
with_households=no
with_profile=no
with_transitions=no
with_residency_report=no
with_contributions=no
for option in "$@"; do
    case "$option" in
        --with-reports) with_reports=yes ;;
        --with-households) with_households=yes ;;
        --with-profile) with_profile=yes ;;
        --with-transitions) with_transitions=yes; with_households=yes ;;
        --with-residency-report) with_residency_report=yes; with_transitions=yes; with_households=yes ;;
        --with-contributions) with_contributions=yes ;;
        *) exit 2 ;;
    esac
done
port=${BLUEMOON_TEST_PORT:-18082}
db=bluemoon_us10_test_$$
work=$(mktemp -d)
server_pid=
db_created=no
cleanup() {
    if [[ -n "$server_pid" ]]; then
        kill "$server_pid" 2>/dev/null || true
        wait "$server_pid" 2>/dev/null || true
    fi
    if [[ "$db_created" == yes ]]; then
        docker compose exec -T postgres dropdb -U app_user "$db" >/dev/null
    fi
    rm -f -- "$work"/{server.log,body,admin,treasurer}
    rmdir -- "$work"
}
trap cleanup EXIT
docker compose exec -T postgres createdb -U app_user "$db"
db_created=yes
sql() { docker compose exec -T postgres psql -qAt -v ON_ERROR_STOP=1 -U app_user -d "$db" "$@"; }
for migration in db/migrations/*.up.sql; do sql < "$migration"; done
sql < db/seed/001_seed_accounts.sql >/dev/null
sql <<'SQL'
INSERT INTO households(apartment_code,floor,area_m2,head_name,phone_number,move_in_date)
VALUES ('0601',6,75,'Hộ kiểm thử','0900000001','2026-10-01');
SQL
BLUEMOON_PORT="$port" DATABASE_URL="postgres://app_user:dev_only_secret@127.0.0.1:5432/$db?sslmode=disable" \
    "$server" > "$work/server.log" 2>&1 &
server_pid=$!
root="http://127.0.0.1:$port/api"
for attempt in {1..40}; do
    if ! kill -0 "$server_pid" 2>/dev/null; then cat "$work/server.log"; exit 1; fi
    if curl -fsS "$root/health" >/dev/null 2>&1; then break; fi
    sleep 0.2
done

request() {
    local expected=$1 actual
    shift
    actual=$(curl -sS -w '%{http_code}' -o "$work/body" "$@")
    if [[ "$actual" != "$expected" ]]; then
        printf 'Expected HTTP %s, got %s\n' "$expected" "$actual" >&2
        cat "$work/body" >&2
        exit 1
    fi
}
json() {
    if ! python3 -c "$1" "$work/body"; then
        printf 'Kiểm tra JSON thất bại: %s\n' "$1" >&2
        cat "$work/body" >&2
        return 1
    fi
}
header='Content-Type: application/json'
request 200 -c "$work/admin" -H "$header" -d '{"username":"admin","password":"Admin@123"}' "$root/auth/login"
request 200 -c "$work/treasurer" -H "$header" -d '{"username":"thuquy01","password":"Thuquy@123"}' "$root/auth/login"
if [[ "$with_profile" == yes ]]; then
    request 401 "$root/auth/profile"
    request 200 -b "$work/admin" "$root/auth/profile"
    json 'import json,sys; p=json.load(open(sys.argv[1]))["data"]; assert (p["username"],p["role"],p["email"]) == ("admin","BQT","")'
    request 400 -b "$work/treasurer" -X PUT -H "$header" -d '{"full_name":" ","phone":"","email":""}' "$root/auth/profile"
    request 400 -b "$work/treasurer" -X PUT -H "$header" -d '{"full_name":"Thủ quỹ","phone":"123","email":""}' "$root/auth/profile"
    request 400 -b "$work/treasurer" -X PUT -H "$header" -d '{"full_name":"Thủ quỹ","phone":"","email":"a@domain"}' "$root/auth/profile"
    request 400 -b "$work/treasurer" -X PUT -H "$header" -d '{"full_name":"Thủ quỹ","phone":"","email":"","role":"BQT"}' "$root/auth/profile"
    request 200 -b "$work/treasurer" -X PUT -H "$header" -d '{"full_name":"Thủ quỹ","phone":"0987654321","email":"quy+test@example.vn"}' "$root/auth/profile"
    request 200 -b "$work/treasurer" "$root/auth/profile"
    json 'import json,sys; p=json.load(open(sys.argv[1]))["data"]; assert (p["username"],p["role"],p["full_name"],p["phone"],p["email"]) == ("thuquy01","THU_QUY","Thủ quỹ","0987654321","quy+test@example.vn")'
    request 200 -b "$work/admin" "$root/auth/profile"
    json 'import json,sys; assert json.load(open(sys.argv[1]))["data"]["email"] == ""'
    echo '[PASS] US-16 profile, validation, identity and isolation'
fi

generate() {
    request 200 -b "$work/treasurer" -H "$header" -d "{\"period\":\"$1\"}" "$root/invoices/generate"
    request 200 -b "$work/admin" "$root/invoices?period=$1"
}
record() {
    local expected=$1 invoice=$2 amount=$3 key=$4 confirm=${5:-false} account=${6:-treasurer}
    request "$expected" -b "$work/$account" -H "$header" \
        -d "{\"amount_vnd\":$amount,\"request_id\":\"10000000-0000-4000-8000-$(printf '%012d' "$key")\",\"confirm_excess\":$confirm}" \
        "$root/invoices/$invoice/payments"
}
detail() { request 200 -b "$work/admin" "$root/invoices/$1"; }
receipt_id() { json 'import json,sys; print(json.load(open(sys.argv[1]))["data"]["receipt_id"])'; }
assert_balance() {
    local paid=$1 credit=$2 remaining=$3 status=$4
    json "import json,sys; x=json.load(open(sys.argv[1]))['data']; assert (x['paid_vnd'],x['credit_vnd'],x['outstanding_vnd'],x['status']) == ($paid,$credit,$remaining,'$status'),x"
}
generate 2026-10
oct=$(json 'import json,sys; print(json.load(open(sys.argv[1]))["data"][0]["id"])')
record 403 "$oct" 100 1 false admin
record 400 "$oct" 0 1
record 400 "$oct" -1 1
record 400 "$oct" 2.5 1
record 400 "$oct" '"123"' 1
record 201 "$oct" 500000 2
partial=$(receipt_id)
detail "$oct"
assert_balance 500000 0 475000 PARTIAL
record 201 "$oct" 475000 3
second=$(receipt_id)
test "$partial" != "$second"
detail "$oct"
assert_balance 975000 0 0 PAID
request 200 -b "$work/admin" "$root/invoices/$oct/payments"
json 'import json,sys; assert len(json.load(open(sys.argv[1]))["data"]) == 2'
request 403 -b "$work/admin" -H "$header" -d '{"reason":"Nhập sai"}' "$root/receipts/$second/void"
request 400 -b "$work/treasurer" -H "$header" -d '{"reason":" "}' "$root/receipts/$second/void"
request 200 -b "$work/treasurer" -H "$header" -d '{"reason":"Nhập sai"}' "$root/receipts/$second/void"
detail "$oct"
assert_balance 500000 0 475000 PARTIAL
record 409 "$oct" 675000 4
json 'import json,sys; assert json.load(open(sys.argv[1]))["data"]["excess_vnd"] == 200000'
record 201 "$oct" 675000 4 true
overpay=$(receipt_id)
record 201 "$oct" 675000 4 true
test "$(receipt_id)" = "$overpay"
request 200 -b "$work/admin" "$root/receipts/$overpay"
json 'import json,sys; x=json.load(open(sys.argv[1]))["data"]; assert x["amount_vnd"] == 675000 and x["recorded_by"]=="thuquy01" and x["excess_vnd"]==200000 and len(x["lines"])==2'
test "$(sql -c "SELECT credit_balance_vnd FROM households WHERE apartment_code='0601'")" = 200000
generate 2026-11
nov=$(json 'import json,sys; print(json.load(open(sys.argv[1]))["data"][0]["id"])')
detail "$nov"
assert_balance 0 200000 775000 PARTIAL
test "$(sql -c "SELECT credit_balance_vnd FROM households WHERE apartment_code='0601'")" = 0
request 200 -b "$work/treasurer" -H "$header" -d '{"reason":"Biên lai thu dư bị sai"}' "$root/receipts/$overpay/void"
detail "$nov"
assert_balance 0 0 975000 UNPAID
detail "$oct"
assert_balance 500000 0 475000 PARTIAL
request 200 -b "$work/admin" "$root/households/0601/payments"
json 'import json,sys; d=json.load(open(sys.argv[1]))["data"]; assert len(d)==3 and sum(x["status"]=="VOIDED" for x in d)==2'
echo '[PASS] US-10 partial payment, receipts, overpayment, credit allocation, cancellation and household history'

if [[ "$with_reports" == yes ]]; then
    request 401 "$root/reports/summary?period=2026-10"
    request 400 -b "$work/admin" "$root/reports/summary?period=2026-Q5"
    request 200 -b "$work/treasurer" "$root/reports/revenue?period=2026-10"
    json 'import json,sys; d=json.load(open(sys.argv[1]))["data"]; assert (d["due_vnd"],d["collected_vnd"])==(975000,500000); assert sum(x["collected_vnd"] for x in d["revenue"])==500000; assert abs(d["collection_rate"]-100*500000/975000)<1e-6'
    for period in 2026-Q4 2026; do
        request 200 -b "$work/admin" "$root/reports/summary?period=$period"
        json 'import csv,io,json,sys; d=json.load(open(sys.argv[1]))["data"]; assert (d["due_vnd"],d["collected_vnd"])==(1950000,500000); assert [x["outstanding_vnd"] for x in d["debts"]]==[475000,975000]; rows=list(csv.reader(io.StringIO(d["csv"].lstrip("\ufeff")))); assert any(r[:3]==["0601","Hộ kiểm thử","2026-10"] and int(r[4])==475000 for r in rows)'
    done
    overdue=$(sql -c "SELECT GREATEST(0,(CURRENT_TIMESTAMP AT TIME ZONE 'Asia/Ho_Chi_Minh')::date-DATE '2026-10-10')")
    request 200 -b "$work/admin" "$root/reports/debts?period=2026-10"
    json "import json,sys; d=json.load(open(sys.argv[1]))['data']['debts']; assert d[0]['overdue_days']==$overdue and d[0]['status']=='PARTIAL'"
    request 200 -b "$work/admin" "$root/reports/export?period=2026-10"
    json 'import csv,sys; rows=list(csv.reader(open(sys.argv[1],encoding="utf-8-sig"))); assert rows[0]==["Kỳ thu","2026-10"] and rows[2]==["Tổng đã thu","500000"]'
    request 200 -b "$work/admin" "$root/reports/summary?period=2027-Q1"
    json 'import json,sys; d=json.load(open(sys.argv[1]))["data"]; assert d["due_vnd"]==0 and d["revenue"]==[] and d["debts"]==[]'
    echo '[PASS] US-12 monthly, quarterly and annual reports, overdue debt and CSV export'
fi

if [[ "$with_households" == yes ]]; then
    household='{"apartment_code":"0602","floor":6,"area_m2":82,"head_name":"Nguyễn Văn Nam","phone_number":"0933444555","move_in_date":"2026-10-01"}'
    request 401 -H "$header" -d "$household" "$root/households"
    request 403 -b "$work/treasurer" -H "$header" -d "$household" "$root/households"
    request 201 -b "$work/admin" -H "$header" -d "$household" "$root/households"
    request 409 -b "$work/admin" -H "$header" -d "$household" "$root/households"
    request 200 -b "$work/treasurer" --get --data-urlencode 'q=nguyen van' --data-urlencode 'status=ACTIVE' "$root/households"
    json 'import json,sys; assert {r["apartment_code"] for r in json.load(open(sys.argv[1]))["data"]} == {"0602"}'
    request 200 -b "$work/admin" -X PUT -H "$header" -d "${household/82/83}" "$root/households/0602"

    request 201 -b "$work/admin" -H "$header" -d '{"full_name":"Nguyễn Văn Nam","birth_date":"1980-03-10","gender":"Nam","relation_to_head":"Chu ho","cccd":"001080099991"}' "$root/households/0602/residents"
    request 201 -b "$work/admin" -H "$header" -d '{"full_name":"Vũ Thị Mai","birth_date":"1983-07-22","gender":"Nu","relation_to_head":"Vo","cccd":"001183099992"}' "$root/households/0602/residents"
    request 201 -b "$work/admin" -H "$header" -d '{"full_name":"Nguyễn Vy","birth_date":"2026-11-01","gender":"Nu","relation_to_head":"Con"}' "$root/households/0602/births"
    request 200 -b "$work/admin" "$root/households/0602/residents"
    read -r head successor newborn < <(json 'import json,sys; rows={r["relation_to_head"]:r["resident_id"] for r in json.load(open(sys.argv[1]))["data"]}; print(rows["Chu ho"],rows["Vo"],rows["Con"])')

    request 201 -b "$work/admin" -H "$header" -d '{"type":"TEMPORARY_ABSENCE","start_date":"2026-10-02","end_date":"2026-10-20","reason":"Công tác","destination_address":"Hải Phòng"}' "$root/residents/$head/events"
    request 409 -b "$work/admin" -H "$header" -d '{"type":"MOVE_OUT","start_date":"2026-12-01","destination_address":"Hà Nội"}' "$root/residents/$head/events"
    request 200 -b "$work/admin" "$root/residents/$head/events"
    json 'import json,sys; assert [(r["type"], r["status"]) for r in json.load(open(sys.argv[1]))["data"]] == [("TEMPORARY_ABSENCE","ENDED")]'
    request 201 -b "$work/admin" -H "$header" -d "{\"type\":\"MOVE_OUT\",\"start_date\":\"2026-12-01\",\"destination_address\":\"Hà Nội\",\"new_head_resident_id\":$successor}" "$root/residents/$head/events"
    request 201 -b "$work/admin" -H "$header" -d '{"type":"DEATH","start_date":"2026-12-02"}' "$root/residents/$newborn/events"
    request 200 -b "$work/admin" "$root/households/0602"
    json 'import json,sys; assert json.load(open(sys.argv[1]))["data"]["head_name"] == "Vũ Thị Mai"'
    request 200 -b "$work/admin" "$root/households/0602/residents"
    json 'import json,sys; assert [r["relation_to_head"] for r in json.load(open(sys.argv[1]))["data"]] == ["Chu ho"]'
    request 200 -b "$work/admin" "$root/households/0602/residents?include_inactive=1"
    json 'import json,sys; assert {r["status"] for r in json.load(open(sys.argv[1]))["data"]} == {"RESIDING","MOVED_OUT","DECEASED"}'
    request 200 -b "$work/admin" "$root/residents/$newborn/events"
    json 'import json,sys; assert [r["type"] for r in json.load(open(sys.argv[1]))["data"]] == ["DEATH","BIRTH"]'
    request 200 -b "$work/admin" "$root/households/0602/history"
    json 'import json,sys; assert [(r["old_area_m2"],r["new_area_m2"]) for r in json.load(open(sys.argv[1]))["data"]] == [(82,83)]'
    echo '[PASS] US-03/04/05/11/17 household, residents, permissions, search and lifecycle'
fi

if [[ "$with_transitions" == yes ]]; then
    request 201 -b "$work/admin" -H "$header" -d '{"full_name":"Phạm Đức","birth_date":"1990-01-02","gender":"Nam","relation_to_head":"Khac","cccd":"001090099992"}' "$root/households/0602/residents"
    request 200 -b "$work/admin" "$root/households/0602/residents"
    remaining=$(json 'import json,sys; print(next(r["resident_id"] for r in json.load(open(sys.argv[1]))["data"] if r["relation_to_head"]=="Khac"))')
    split="{\"apartment_code\":\"0603\",\"floor\":6,\"area_m2\":75,\"phone_number\":\"0933444556\",\"move_in_date\":\"2026-12-03\",\"resident_ids\":[$successor],\"new_head_resident_id\":$successor,\"remaining_head_resident_id\":$remaining}"
    request 409 -b "$work/admin" -H "$header" -d "${split/0603/0601}" "$root/households/0602/split"
    request 201 -b "$work/admin" -H "$header" -d "$split" "$root/households/0602/split"
    request 200 -b "$work/admin" "$root/households/0603/residents"
    json "import json,sys; assert [(r['resident_id'],r['relation_to_head']) for r in json.load(open(sys.argv[1]))['data']] == [($successor,'Chu ho')]"
    request 200 -b "$work/admin" "$root/households/0602"
    json 'import json,sys; assert json.load(open(sys.argv[1]))["data"]["head_name"] == "Phạm Đức"'

    move='{"move_out_date":"2026-12-20","reason":"Chuyển chỗ ở"}'
    # Dùng ngày đã qua để test độc lập với ngày chạy trên máy.
    move=${move/2026-12-20/2026-12-08}
    request 403 -b "$work/treasurer" -H "$header" -d "$move" "$root/households/0603/move-out"
    request 200 -b "$work/admin" -H "$header" -d "$move" "$root/households/0603/move-out"
    request 200 -b "$work/admin" "$root/households/0603/residents?include_inactive=1"
    json 'import json,sys; assert [r["status"] for r in json.load(open(sys.argv[1]))["data"]] == ["MOVED_OUT"]'
    request 409 -b "$work/admin" -X PUT -H "$header" -d "$household" "$root/households/0603"
    generate 2026-12
    generate 2027-02
    test "$(sql -c "SELECT occupied_days || '/' || period_days FROM invoices WHERE apartment_code='0603' AND period_start='2026-12-01'")" = '6/31'
    test "$(sql -c "SELECT count(*) FROM invoices WHERE apartment_code='0603' AND period_start='2027-02-01'")" = 0

    move_owed='{"move_out_date":"2026-12-08","reason":"Chuyển chỗ ở"}'
    request 409 -b "$work/admin" -H "$header" -d "$move_owed" "$root/households/0601/move-out"
    owed=$(json 'import json,sys; debt=json.load(open(sys.argv[1]))["data"]["outstanding_vnd"]; assert debt>0; print(debt)')
    request 409 -b "$work/admin" -H "$header" -d "${move_owed%?},\"confirmed_debt_vnd\":0}" "$root/households/0601/move-out"
    request 200 -b "$work/admin" -H "$header" -d "${move_owed%?},\"confirmed_debt_vnd\":$owed}" "$root/households/0601/move-out"
    request 200 -b "$work/admin" "$root/households/0601/payments"
    json 'import json,sys; assert json.load(open(sys.argv[1]))["data"]'
    echo '[PASS] US-18 household split, arrears confirmation, history and inclusive final billing day'
fi

if [[ "$with_residency_report" == yes ]]; then
    request 403 -b "$work/treasurer" "$root/reports/residency?period=2026"
    request 400 -b "$work/admin" "$root/reports/residency?period=2026-Q5"
    request 200 -b "$work/admin" "$root/reports/residency?period=2026-10"
    json 'import json,sys; x=json.load(open(sys.argv[1]))["data"]; assert x["households"] == 2 and x["temporary_absence_count"] == 1 and any(r["apartment_code"]=="0602" and r["full_name"]=="Vũ Thị Mai" for r in x["residents"])'
    for period in 2026-Q4 2026; do
        request 200 -b "$work/admin" "$root/reports/residency?period=$period"
        json 'import json,sys; x=json.load(open(sys.argv[1]))["data"]; assert x["households"] == 3 and any(r["type"]=="Tách hộ" for r in x["changes"])'
    done
    request 200 -b "$work/admin" "$root/reports/residency?period=2025"
    json 'import json,sys; assert json.load(open(sys.argv[1]))["data"]["empty"]'
    request 404 -b "$work/admin" "$root/reports/residency/export?period=2025"
    request 200 -b "$work/admin" "$root/reports/residency/export?period=2026-10"
    json 'import sys,zipfile,xml.etree.ElementTree as E; workbook=zipfile.ZipFile(sys.argv[1]); assert workbook.testzip() is None; sheet=E.fromstring(workbook.read("xl/worksheets/sheet1.xml")); cells=[x.text for x in sheet.iter()]; assert "Số nhân khẩu" in cells and "0602" in cells and "Tạm vắng" in cells'
    echo '[PASS] US-06 residency reports with authorization, month/quarter/year, historical split and valid XLSX'
fi

if [[ "$with_contributions" == yes ]]; then
    sql <<'SQL'
    INSERT INTO households(apartment_code,floor,area_m2,head_name,phone_number,move_in_date)
    VALUES ('0604',6,75,'Hộ đóng góp','0933444557','2026-10-01'),
           ('0605',6,75,'Hộ không tham gia','0933444558','2026-10-01');
SQL
    campaign_api="$root/contributions/campaigns"
    campaign='{"name":"Quỹ hỗ trợ","start_date":"2026-01-01","end_date":"2090-12-31","partner":"Tổ dân phố"}'
    request 401 "$campaign_api"
    request 400 -b "$work/admin" -H "$header" -d '{}' "$campaign_api"
    request 400 -b "$work/admin" -H "$header" -d "${campaign/2090-12-31/2025-12-31}" "$campaign_api"
    request 201 -b "$work/treasurer" -H "$header" -d "$campaign" "$campaign_api"
    campaign_id=$(json 'import json,sys; print(json.load(open(sys.argv[1]))["data"]["id"])')
    request 409 -b "$work/admin" -H "$header" -d "${campaign/2026-01-01/2026-02-01}" "$campaign_api"
    request 200 -b "$work/admin" "$campaign_api/$campaign_id/statistics"
    json 'import json,sys; d=json.load(open(sys.argv[1]))["data"]; assert d["receipts"]==[] and d["total_vnd"]==0 and "xlsx_base64" not in d'
    request 201 -b "$work/admin" -H "$header" -d '{"name":"Quỹ đã hết hạn","start_date":"2020-01-01","end_date":"2020-01-31","partner":"Tổ dân phố","suggested_vnd":1000}' "$campaign_api"
    expired_id=$(json 'import json,sys; print(json.load(open(sys.argv[1]))["data"]["id"])')
    request 200 -b "$work/admin" "$campaign_api?from=2020-01-20&to=2020-02-01"
    json 'import json,sys; r=json.load(open(sys.argv[1]))["data"]; assert len(r)==1 and not r[0]["open"] and r[0]["suggested_vnd"]==1000'
    request 400 -b "$work/admin" "$campaign_api?from=2027-01-01&to=2026-01-01"

    receipt='{"apartment_code":"0604","amount_vnd":12000,"request_id":"70000000-0000-4000-8000-000000000001"}'
    request 409 -b "$work/treasurer" -H "$header" -d "$receipt" "$campaign_api/$expired_id/receipts"
    request 403 -b "$work/treasurer" -X PUT -H "$header" -d '{"open":true}' "$campaign_api/$expired_id/state"
    request 200 -b "$work/admin" -X PUT -H "$header" -d '{"open":true}' "$campaign_api/$expired_id/state"
    reopened_receipt=${receipt/000000000001/000000000003}
    request 201 -b "$work/treasurer" -H "$header" -d "$reopened_receipt" "$campaign_api/$expired_id/receipts"

    request 403 -b "$work/admin" -H "$header" -d "$receipt" "$campaign_api/$campaign_id/receipts"
    request 400 -b "$work/treasurer" -H "$header" -d "${receipt/12000/0}" "$campaign_api/$campaign_id/receipts"
    request 400 -b "$work/treasurer" -H "$header" -d "${receipt/12000/12.5}" "$campaign_api/$campaign_id/receipts"
    request 400 -b "$work/treasurer" -H "$header" -d "${receipt/12000/\"12000\"}" "$campaign_api/$campaign_id/receipts"
    request 201 -b "$work/treasurer" -H "$header" -d "$receipt" "$campaign_api/$campaign_id/receipts"
    first=$(json 'import json,sys; print(json.load(open(sys.argv[1]))["data"]["id"])')
    request 201 -b "$work/treasurer" -H "$header" -d "$receipt" "$campaign_api/$campaign_id/receipts"
    test "$first" = "$(json 'import json,sys; print(json.load(open(sys.argv[1]))["data"]["id"])')"
    second=${receipt/12000/8000}
    request 201 -b "$work/treasurer" -H "$header" -d "${second/000000000001/000000000002}" "$campaign_api/$campaign_id/receipts"
    request 200 -b "$work/admin" "$root/contributions/receipts/$first"
    json 'import json,sys; d=json.load(open(sys.argv[1]))["data"]; assert (d["apartment_code"],d["campaign_name"],d["amount_vnd"],len(d["date"])) == ("0604","Quỹ hỗ trợ",12000,10)'
    request 200 -b "$work/admin" "$campaign_api/$campaign_id/statistics"
    json 'import json,sys,base64,zipfile,io,xml.etree.ElementTree as E; d=json.load(open(sys.argv[1]))["data"]; assert (d["households"],d["total_vnd"],d["average_vnd"])==(1,20000,20000); z=zipfile.ZipFile(io.BytesIO(base64.b64decode(d["xlsx_base64"]))); assert z.testzip() is None; sheet=E.fromstring(z.read("xl/worksheets/sheet1.xml")); rows=[[n.text for n in row.iter() if n.tag.endswith(("{http://schemas.openxmlformats.org/spreadsheetml/2006/main}t","{http://schemas.openxmlformats.org/spreadsheetml/2006/main}v"))] for row in sheet.iter() if row.tag.endswith("}row")]; assert rows[1:] == [[str(i+1),r["head_name"],r["apartment_code"],str(r["amount_vnd"]),r["date"]] for i,r in enumerate(d["receipts"])]'
    request 409 -b "$work/admin" -X DELETE "$campaign_api/$campaign_id"
    request 200 -b "$work/treasurer" -X PUT -H "$header" -d '{"open":false}' "$campaign_api/$campaign_id/state"
    request 409 -b "$work/treasurer" -H "$header" -d "${receipt/000000000001/000000000004}" "$campaign_api/$campaign_id/receipts"
    test "$(sql -c "SELECT count(*) FROM invoice_balances WHERE apartment_code IN ('0604','0605')")" = 0
    echo '[PASS] US-19/20/21 campaign dates, permissions, contributions, receipts, accounting isolation and matching XLSX'
fi
