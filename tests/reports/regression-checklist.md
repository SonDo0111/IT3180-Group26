# Regression Checklist

## 1. Build, Database & CI
- [x] Configure and build Debug targets with 0 warnings (`cmake -B build -S . -DCMAKE_BUILD_TYPE=Debug && cmake --build build`).
- [x] Pass all 5 CTest core unit suites (`ctest --test-dir build --output-on-failure`).
- [ ] Run `./deploy/scripts/deploy.sh up` and verify `GET /api/health` returns HTTP 200.
- [ ] Verify `migrate down -all` followed by `migrate up` completes cleanly.
- [ ] Verify running `db/seed/seed.sql` twice succeeds without errors.

## 2. Functional Smoke Checks
- [ ] **US-01, US-02, US-15, US-16 (`web/login.html`):** Sign in as `BQT`; update profile; issue registration code; register `THU_QUY`; change password; verify lockout on 6th invalid attempt.
- [ ] **US-03, US-04, US-05, US-17, US-18 (`web/household/index.html`):** Create household; add resident; record temporary stay/absence; record birth and head move-out; move out or split household.
- [ ] **US-07, US-08 (`web/fees.html`):** Confirm default fees exist; add fee; update unit price; check `fee_price_history`.
- [ ] **US-09, US-10 (`web/invoices.html`):** Generate `YYYY-MM` invoices; verify proration; record partial payment and overpayment; void receipt with reason and verify balance rollback.
- [ ] **US-19, US-20, US-21 (`web/contributions.html`):** Create campaign; record contribution receipt; export statistics `.xlsx`.
- [ ] **US-11, US-12 (`web/reports.html`):** Run accent-insensitive search; inspect payment history; export CSV and verify totals match UI.
- [ ] **US-06 (`web/residency-report.html`):** Export residency `.xlsx` as `BQT`; verify `THU_QUY` receives 403.
