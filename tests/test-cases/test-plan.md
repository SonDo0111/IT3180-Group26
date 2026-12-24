# Software Test Plan

## 1. Scope
- **In scope:** `US-01..US-12`, `US-15..US-21` (19 User Stories on `main`).
- **Out of scope:** `US-13`, `US-14` (v2.0 backlog).

## 2. Test Levels

| Level | Target | Runner | Mode |
| --- | --- | --- | --- |
| Unit | Domain rules, RBAC, validation, proration, lookup latency (`500` households < `2s`) | CMake + CTest (`tests/unit/*.cpp`) | Automated (Local + CI) |
| Database | Migrations `001..013` (`up -> down -> up`), double-run `db/seed/seed.sql` idempotency | PostgreSQL 17 + `migrate/migrate:v4.20.1` + `psql` | Automated (CI) |
| HTTP Integration | End-to-end API flows against `apartment_server` + PostgreSQL | `tests/integration/test_us01_http.sh`, `tests/integration/test_us10_http.sh` | Automated (Local) |
| UI Functional | 7 screens in `web/` | [ui-test-cases.md](ui-test-cases.md) | Manual |

## 3. RBAC Matrix

| Operation | `BQT` | `THU_QUY` | Unauthenticated |
| --- | :-: | :-: | :-: |
| Login / Register | Allow | Allow | Allow |
| Logout / Me / Change Password / Profile | Allow | Allow | 401 |
| Issue Registration Codes (`US-15`) | Allow | 403 | 401 |
| Household, Resident, Temp Residency, Lifecycle, Move-out/Split (`US-03..05, 17, 18`) | Allow | 403 (read-only lookup allowed) | 401 |
| Residency Report & XLSX Export (`US-06`) | Allow | 403 | 401 |
| Fee Catalog (`US-07, US-08`) | Allow | Allow | 401 |
| Generate Invoices, Record Payments, Void Receipts (`US-09, US-10`) | 403 (view allowed) | Allow | 401 |
| Voluntary Contributions (`US-19..21`) | Allow | Allow | 401 |
| Household Lookup & Financial Reports / CSV (`US-11, US-12`) | Allow | Allow | 401 |

## 4. Environment & Criteria
- **Toolchain:** Linux / WSL2, `g++ 14.2.0` (`C++20`), `CMake >= 3.20`, Docker PostgreSQL 17 (`postgres:17-alpine`), `migrate/migrate:v4.20.1`.
- **Entry:** Clean build (`-Wall -Wextra -Wpedantic`), PostgreSQL healthy, migrations `001..013` applied.
- **Exit:** 100% CTest pass, CI migration/seed pass, HTTP integration scripts pass, zero open Critical/High defects.
