# Requirements Traceability Matrix

| Epic | US | Issue | Scope | REST API Endpoints | Database Tables | Web UI | Automated Tests | Status |
| --- | --- | :-: | --- | --- | --- | --- | --- | :-: |
| EPIC-01 | US-01 | #1 | v1.0 Must-have | `POST /api/auth/login`, `POST /api/auth/logout`, `GET /api/auth/me`, `GET /api/health` | `accounts`, `sessions`, `login_history` | `web/login.html` | `test_us01_auth.cpp`, `test_bcrypt.cpp`, `test_us01_http.sh` | Done |
| EPIC-01 | US-02 | #2 | v1.0 Must-have | `POST /api/auth/change-password` | `accounts`, `sessions` | `web/login.html` | `test_us01_auth.cpp`, `test_us01_http.sh` | Done |
| EPIC-01 | US-15 | #15 | v1.0 Must-have | `POST /api/auth/registration-codes`, `POST /api/auth/register` | `registration_codes`, `accounts` | `web/login.html` | `test_us01_auth.cpp`, `test_us01_http.sh` | Done |
| EPIC-01 | US-16 | #16 | v1.0 Should-have | `GET /api/auth/profile`, `PUT /api/auth/profile` | `accounts` (`011`) | `web/login.html` | `test_us01_auth.cpp`, `test_us10_http.sh` | Done |
| EPIC-02 | US-03 | #3 | v1.0 Must-have | `GET/POST /api/households`, `GET/PUT /api/households/{code}`, `GET /api/households/{code}/history` | `households`, `household_change_logs` | `web/household/index.html` | `test_us03_us04_household.cpp` | Done |
| EPIC-02 | US-04 | #4 | v1.0 Must-have | `GET/POST /api/households/{code}/residents`, `PUT /api/residents/{id}` | `residents` | `web/household/index.html` | `test_us03_us04_household.cpp` | Done |
| EPIC-02 | US-05 | #5 | v1.0 Must-have | `POST/GET /api/residents/{id}/events` | `temporary_residency_records` | `web/household/index.html` | `test_us05_temporary_residency.cpp` | Done |
| EPIC-02 | US-17 | #17 | v1.0 Must-have | `POST /api/households/{code}/births`, `POST/GET /api/residents/{id}/events` | `resident_lifecycle_events`, `residents`, `households` | `web/household/index.html` | `test_us17_resident_lifecycle.cpp` | Done |
| EPIC-02 | US-18 | #18 | v1.0 Should-have | `POST /api/households/{code}/move-out`, `POST /api/households/{code}/split` | `households`, `resident_household_transfers`, `temporary_residency_records` (`012`) | `web/household/index.html` | `test_us10_http.sh` | Done |
| EPIC-02 | US-06 | #6 | v1.0 Should-have | `GET /api/reports/residency`, `GET /api/reports/residency/export` | `households`, `residents`, `temporary_residency_records`, `resident_lifecycle_events`, `resident_household_transfers` | `web/residency-report.html` | `test_us10_http.sh` | Done |
| EPIC-03 | US-07 | #7 | v1.0 Must-have | `GET/POST /api/fees` | `fee_items` (`008`) | `web/fees.html` | `test_us10_http.sh` | Done |
| EPIC-03 | US-08 | #8 | v1.0 Must-have | `PUT /api/fees/{id}`, `PATCH /api/fees/{id}/status`, `GET /api/fees/{id}/history` | `fee_items`, `fee_price_history` | `web/fees.html` | `test_us10_http.sh` | Done |
| EPIC-04 | US-09 | #9 | v1.0 Must-have | `POST /api/invoices/generate`, `GET /api/invoices`, `GET /api/invoices/{id}` | `invoices`, `invoice_lines` (`009`) | `web/invoices.html` | `test_us10_http.sh` | Done |
| EPIC-04 | US-10 | #10 | v1.0 Must-have | `POST/GET /api/invoices/{id}/payments`, `GET /api/receipts/{id}`, `POST /api/receipts/{id}/void` | `receipts`, `invoice_credit_applications`, `invoice_balances`, `households` (`010`) | `web/invoices.html` | `test_us10_http.sh` | Done |
| EPIC-03/04 | US-19 | #19 | v1.0 Should-have | `GET/POST /api/contributions/campaigns`, `PUT .../state`, `DELETE .../campaigns/{id}` | `contribution_campaigns` (`013`) | `web/contributions.html` | `test_us10_http.sh` | Done |
| EPIC-04 | US-20 | #20 | v1.0 Should-have | `POST /api/contributions/campaigns/{id}/receipts`, `GET /api/contributions/receipts/{id}` | `contribution_receipts` | `web/contributions.html` | `test_us10_http.sh` | Done |
| EPIC-05 | US-21 | #21 | v1.0 Should-have | `GET /api/contributions/campaigns/{id}/statistics` | `contribution_campaigns`, `contribution_receipts` | `web/contributions.html` | `test_us10_http.sh` | Done |
| EPIC-05 | US-11 | #11 | v1.0 Must-have | `GET /api/households?q=...`, `GET /api/households/{code}/payments` | `households`, `residents`, `invoices`, `receipts` | `web/household/index.html`, `web/invoices.html` | `test_us11_household_lookup.cpp` | Done |
| EPIC-05 | US-12 | #12 | v1.0 Must-have | `GET /api/reports/revenue`, `GET /api/reports/debts`, `GET /api/reports/summary`, `GET /api/reports/export` | `invoices`, `invoice_balances`, `receipts`, `households` | `web/reports.html` | `test_us10_http.sh` | Done |
| EPIC-06 | US-13 | #13 | v2.0 Backlog | — | — | — | — | Out of scope |
| EPIC-07 | US-14 | #14 | v2.0 Backlog | — | — | — | — | Out of scope |
