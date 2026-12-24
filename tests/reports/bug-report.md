# Bug Report

| ID | Severity | Module / US | Description | Root Cause | Fix | Status |
| --- | --- | --- | --- | --- | --- | :-: |
| BUG-001 | High | Household / US-17 | Resident head transition violated single residing-head invariant. | Incorrect update ordering between outgoing and incoming head. | `75a493c` (PR #41) | Fixed |
| BUG-002 | Medium | Household / US-17 | Birth/death date validation drifted from `UTC+7`. | Hardcoded current date constant. | `dc5840a` (PR #42) | Fixed |
| BUG-003 | Medium | Household / US-17 | Active resident query included moved-out and deceased residents. | Missing `RESIDING` status filter. | `6735c9a` (PR #43) | Fixed |
| BUG-004 | High | Household / US-17 | Move-out validation executed before RBAC authorization. | `authorizeAction()` called after input validation. | `cce2f3b` (PR #44) | Fixed |
| BUG-005 | Medium | Web UI / US-03, US-04 | Household UI failed to bind service response fields. | Field name mismatch between `web/household/app.js` and backend JSON. | `0484d8c` (PR #38) | Fixed |
| BUG-006 | High | Build / Auth | `apartment_server` failed to link `libpqxx`. | CMake link target ordering and C++ standard mismatch. | `cdc85e1` (PR #45) | Fixed |
| BUG-007 | High | Auth / US-01 | Login query failed against PostgreSQL schema. | SQL parameter type mismatch with `accounts`/`sessions`. | `e4378f3` (PR #45) | Fixed |
| BUG-008 | Low | DB / Seed | `001_seed_accounts.sql` reset existing accounts without warning. | Missing reset warning in seed script comments. | `7c6f896` (PR #26) | Fixed |
| BUG-009 | Medium | Core / Validation | `parseDoubleStrict` accepted non-finite floats (`NaN`, `Inf`). | Missing `std::isfinite(val)` check. | `05f5784` (PR #34) | Fixed |
| BUG-010 | Medium | Household / US-05 | Temporary residency merge conflicted on `main`. | Reverted in PR #39 (`2a9c245`); re-applied cleanly in PR #40. | `39f87d6` (PR #40) | Fixed |
