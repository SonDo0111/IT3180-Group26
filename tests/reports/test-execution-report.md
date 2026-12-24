# Test Execution Report

- **Date:** 2026-12-24
- **Commit:** `4fb23eb` (`origin/main`)
- **Toolchain:** GNU `g++ 14.2.0` (`C++20`), CMake 3.31.6, Linux

## 1. Unit Tests (`ctest`)

```bash
cmake -B build-qa -S . -DCMAKE_BUILD_TYPE=Debug
cmake --build build-qa -j$(nproc)
ctest --test-dir build-qa --output-on-failure -V
```

| # | Suite | File | Result | Time | Scope |
| :-: | --- | --- | :-: | :-: | --- |
| 1 | `US03_US04_Household_UnitTests` | `tests/unit/test_us03_us04_household.cpp` | PASS | 0.00s | RBAC, 7 US-03 scenarios, 8 US-04 scenarios, API contract |
| 2 | `US05_TemporaryResidency_UnitTests` | `tests/unit/test_us05_temporary_residency.cpp` | PASS | 0.00s | 6 US-05 scenarios, API contract |
| 3 | `US11_HouseholdLookup_UnitTests` | `tests/unit/test_us11_household_lookup.cpp` | PASS | 0.01s | US-11 scenarios 1–3, 5–6; 500-household search in `1 ms` (< `2000 ms`) |
| 4 | `US01_Auth_UnitTests` | `tests/unit/test_us01_auth.cpp` | PASS | 0.00s | Login, lockout, audit, RBAC, 30m idle timeout, logout, password change, registration |
| 5 | `US17_ResidentLifecycle_UnitTests` | `tests/unit/test_us17_resident_lifecycle.cpp` | PASS | 0.00s | UTC+7 date, move-out auth order, head transition, active filter, 6 US-17 scenarios |

Result: **5 / 5 PASS (100%)**, 0 warnings, `0.03s`.

## 2. CI & Integration Suites

| Suite | Scope | Runner | Status |
| --- | --- | --- | :-: |
| `.github/workflows/ci.yml` | C++20 Debug build, CTest, PostgreSQL 17 `migrate up -> down -> up`, `seed.sql` x2 | GitHub Actions (`main`) | PASS |
| `tests/unit/test_bcrypt.cpp` | `libcrypt` bcrypt hash & verify (`IT3180_BUILD_SERVER=ON`) | `./deploy/scripts/deploy.sh test` | Configured |
| `tests/integration/test_us01_http.sh` | Live HTTP auth endpoints + PostgreSQL | `./deploy/scripts/deploy.sh test` | Configured |
| `tests/integration/test_us10_http.sh` | Live HTTP E2E (Fee, Invoice, Payment, Void, CSV, Transitions, Residency XLSX, Contributions) | `./deploy/scripts/deploy.sh test` | Configured |

## 3. Raw CTest Output

```text
1/5 Test #1: US03_US04_Household_UnitTests .......   Passed    0.00 sec
2/5 Test #2: US05_TemporaryResidency_UnitTests ...   Passed    0.00 sec
3/5 Test #3: US11_HouseholdLookup_UnitTests ......   Passed    0.01 sec
4/5 Test #4: US01_Auth_UnitTests .................   Passed    0.00 sec
5/5 Test #5: US17_ResidentLifecycle_UnitTests ....   Passed    0.00 sec

100% tests passed, 0 tests failed out of 5
Total Test time (real) =   0.03 sec
```
