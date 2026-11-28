# Sprint 01 — 2-Week Minimal MVP Plan

- **Timebox:** 2 Weeks (`YYYY-MM-DD` to `YYYY-MM-DD`)
- **Goal:** Deliver a **working, demo-ready vertical MVP** covering the core end-to-end flow:  
  **Register/Login → Manage Households & Residents → Configure Fees → Generate Monthly Bills & Record Payments → Search & Debt Summary.**

---

## 1. Scope Cut for 2 Weeks (Be Ruthless)

### In Scope (Core MVP — Must Demo)

| Epic                  | Stories                                | Minimal Scope for 2 Weeks                                                                                                         |
| --------------------- | -------------------------------------- | --------------------------------------------------------------------------------------------------------------------------------- |
| **EPIC-01 Auth**      | `US-01`, `US-15` _(+ `US-02` if time)_ | Login (lockout 5 fails/15m, lazy unlock, audit log, 30m timeout, RBAC `BQT`/`THU_QUY`) + Register with 8-char BQT code (`bcrypt`) |
| **EPIC-02 Household** | `US-03`, `US-04`                       | Add/edit households (floor 06–30, area > 0) + add/edit residents (12-digit CCCD, blank if <14, single head of household)          |
| **EPIC-03 Fee**       | `US-07`, `US-08`                       | Seed default service (6.000đ/m²) & management (7.000đ/m²) fees; create/update/deactivate fees without altering past invoices      |
| **EPIC-04 Payment**   | `US-09`, `US-10`                       | Generate monthly invoices (area × unit price, prevent duplicates) + record full/partial payments & view/print receipt             |
| **EPIC-05 Report**    | `US-11`, `US-12`                       | Search household (`unaccent` Vietnamese) + payment history + revenue & unpaid/overdue debt list (CSV export is fine for v1)       |

### Deferred / Stretch Goals (Do NOT Touch Until Core MVP Works)

- `US-02` (Change password), `US-16` (Edit profile)
- `US-05` (Temp stay/absence), `US-17` (Birth/death/move-out), `US-18` (Household split), `US-06` (Official PDF/Excel resident report)
- `US-19`, `US-20` (Voluntary donation campaigns)
- `US-13`, `US-14` (Already v2.0 out-of-scope in `user_story.xlsx`)
- Complex edge cases to add _only after_ happy paths work: receipt voiding (`US-10` AC #9), overpayment credit carry-over (`US-10` AC #5/#8), mid-month proration (`US-09` AC #4)

---

## 2. Two-Week Execution Schedule

### Week 1: Foundation + Auth + Household + Fee

- **Days 1–2 (Freeze & Walking Skeleton):**
    - [ ] Lock ADRs in `docs/architecture.md` (GUI framework, `libpqxx`, `bcrypt`, GoogleTest).
    - [ ] Reconcile `origin/feat/us01-us03-us04-auth-household` with `main` (one canonical schema & CMake setup).
    - [ ] Merge `docs/uc1-analysis`; rename `payement.hpp` → `payment.hpp`; set up `src/app/main.cpp`.
    - [ ] Add migrations `004` (Auth register + `unaccent`), `005` (Households/Residents), `006` (Fees), `007` (Invoices/Payments) so DB schema is frozen early.
    - [ ] Get `cmake --build` + `ctest` + minimal GUI window + Docker Postgres connection running on every member's machine.
- **Days 3–7 (Parallel Module Work):**
    - [ ] **Track A (Auth):** Implement `US-01` + `US-15` (Domain + `AuthService` + `PgAuthRepository` + unit tests + Login/Register GUI).
    - [ ] **Track B (Household):** Implement `US-03` + `US-04` (Domain + Service + PgRepo + unit tests + Household/Resident GUI).
    - [ ] **Track C (Fee):** Implement `US-07` + `US-08` (Domain + Service + PgRepo + unit tests + Fee Catalog GUI).

### Week 2: Payment + Report + Integration + Demo Polish

- **Days 8–10 (Billing & Reporting):**
    - [ ] Implement `US-09` (Generate monthly invoices) & `US-10` (Record full/partial payment + receipt view).
    - [ ] Implement `US-11` (Search households with `unaccent` + history) & `US-12` (Revenue & debt/overdue summary).
    - [ ] Wire all screens into main GUI shell with RBAC navigation (`BQT` vs `THU_QUY`).
- **Days 11–12 (Integration & Testing):**
    - [ ] Run end-to-end integration tests against Docker PostgreSQL using `db/seed/` fixtures.
    - [ ] Complete required IT3180 QA artifacts (`tests/test-cases/` decision tables from `08. Bo Bai Tap.pdf` Ch. 9).
- **Days 13–14 (Freeze, Docs & Demo Rehearsal):**
    - [ ] Feature freeze — bug fixes only.
    - [ ] Format with `clang-format`, update `deploy/INSTALL.md`, verify fresh clone → Docker up → build → test → demo script.

---

## 3. Team Assignment Table _(fill in names)_

| Track                                       | Stories | Owner(s) | Status      |
| ------------------------------------------- | ------- | -------- | ----------- |
| Build, Core DB & Migrations (`004`–`007`)   | Infra   | `TBD`    | Todo        |
| Track A: Auth (`US-01`, `US-15`)            | EPIC-01 | `TBD`    | In Progress |
| Track B: Household (`US-03`, `US-04`)       | EPIC-02 | `TBD`    | Todo        |
| Track C: Fee (`US-07`, `US-08`)             | EPIC-03 | `TBD`    | Todo        |
| Track D: Payment (`US-09`, `US-10`)         | EPIC-04 | `TBD`    | Todo        |
| Track E: Search & Report (`US-11`, `US-12`) | EPIC-05 | `TBD`    | Todo        |

---

## 4. Top 3 Risks in a 2-Week Timeline

| Risk                                            | Mitigation                                                                                                 |
| ----------------------------------------------- | ---------------------------------------------------------------------------------------------------------- |
| Spending 4+ days fighting GUI setup             | Pick **one** GUI framework on Day 1 and verify it builds on all teammates' machines before coding features |
| Merging incompatible DB schemas late            | Freeze migrations `004`–`007` by Day 2 on `develop`; nobody edits merged migrations                        |
| Polishing one feature while others aren't wired | Build thin vertical slices (happy path + core validation first), then add edge cases in Week 2             |
