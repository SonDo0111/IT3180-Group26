# System Architecture — Apartment Management System (IT3180 - Group 26)

> **Status:** Planning Baseline (aligned with `user_story.xlsx` v1.0 & `08. Bo Bai Tap.pdf` Ch. 7)  
> **Stack:** C++20, Crow (HTTP REST API), Web Frontend (Browser), PostgreSQL 17, CMake

---

## 1. Why This Architecture? (The Proven Pattern)

An apartment management system is a **data-intensive business application** with strict rules (lockout windows, proration, immutable invoices, audit trails, RBAC). The standard, well-proven solution for this problem is a **Modular Monolith with Layered Architecture** (a structured form of MVC from _08. Bo Bai Tap.pdf_, Ch. 7).

### Layered View

```mermaid
graph TD
    WEB["Web Frontend (Browser) - HTML/CSS/JS Forms, Tables, Print Receipt"]
    API["Presentation Layer (src/app/) - Crow HTTP REST Controllers & JSON DTOs"]
    SVC["Application / Service Layer (service/) - Use-Case Orchestration, RBAC, Transactions"]
    DOM["Domain Layer (domain/) - Entities, Business Rules, Repo Interfaces"]
    INF["Infrastructure Layer (src/core/ + infra/) - PostgreSQL Repos, bcrypt, Clock, Config"]
    DB[("PostgreSQL 17 (Docker) - golang-migrate")]

    WEB -->|HTTP JSON| API
    API -->|calls| SVC
    SVC -->|uses| DOM
    INF -.->|implements interfaces| DOM
    SVC -->|runs via| INF
    INF -->|parameterized SQL| DB
```

### Module Dependency View

```mermaid
graph TD
    APP[App - GUI Entrypoint]
    REP[Report - US-06, 11, 12]
    PAY[Payment - US-09, 10, 20]
    FEE[Fee - US-07, 08, 19]
    HOU[Household - US-03, 04, 05, 17, 18]
    AUTH[Auth - US-01, 02, 15, 16]
    CORE[Core - DB, bcrypt, Clock, Config]

    APP --> REP
    APP --> PAY
    APP --> FEE
    APP --> HOU
    APP --> AUTH

    REP --> PAY
    REP --> FEE
    REP --> HOU
    PAY --> FEE
    PAY --> HOU

    REP --> AUTH
    PAY --> AUTH
    FEE --> AUTH
    HOU --> AUTH

    AUTH --> CORE
    HOU --> CORE
    FEE --> CORE
    PAY --> CORE
    REP --> CORE
```

### Core Rules (How to Keep It Clean)

1. **Dependencies point inward:** Web UI → Crow API → Service → Domain. Infrastructure implements interfaces defined in Domain/Core.
2. **Pure Domain = Easy Testing:** Because `domain/` never `#include`s Crow or PostgreSQL headers, you can test every Gherkin scenario in milliseconds using fake/mock repositories.
3. **No circular module dependencies:** Modules follow a strict one-way hierarchy (see Section 4).

---

## 2. Core Design Patterns Used

These 5 small, standard patterns solve the hardest requirements in `user_story.xlsx`:

| Pattern                        | What It Solves Here                                             | Concrete Example                                                                                           |
| ------------------------------ | --------------------------------------------------------------- | ---------------------------------------------------------------------------------------------------------- |
| **Repository Pattern**         | Keeps SQL out of business logic and makes unit testing possible | `IAccountRepository` (interface in `domain/`) vs `PgAccountRepository` (SQL in `infra/`)                   |
| **Service Layer (Use Case)**   | Centralizes RBAC, session checks, and multi-entity workflows    | `AuthService::login`, `PaymentService::recordPayment`                                                      |
| **Transaction / Unit of Work** | Guarantees all-or-nothing writes when multiple tables change    | Voiding a receipt (`US-10` AC #9) updates receipt, invoice status, and household credit balance atomically |
| **Immutable Snapshot**         | Prevents later edits from corrupting past financial records     | Invoices store snapshot of `area_m2` and `unit_price_vnd` at billing time (`US-03` AC #7, `US-08` AC #3)   |
| **Clock & Crypto Interfaces**  | Makes time-based & security rules deterministically testable    | `IClock` lets unit tests jump +15m (lockout) or +30m (idle timeout) without `sleep()`                      |

---

## 3. Technology Stack & Architecture Decisions (ADRs)

| ID         | Decision            | Chosen / Options                        | Rationale                                                                                                                             |
| ---------- | ------------------- | --------------------------------------- | ------------------------------------------------------------------------------------------------------------------------------------- |
| **ADR-01** | C++ Standard        | **Decided: C++20**                      | Supported by `g++ 14.2` and matches existing `CMakeLists.txt`                                                                         |
| **ADR-02** | UI & Transport      | **Decided: Web UI + C++ Crow (HTTP)**   | Cross-platform for mixed Linux/Windows team; easy UTF-8 & receipt printing; TLS deferred to reverse proxy (e.g., Nginx) in production |
| **ADR-03** | PostgreSQL Driver   | **Decided: `libpqxx`** _(recommended)_  | Modern C++ wrapper with parameterized queries & transactions                                                                          |
| **ADR-04** | Password Hashing    | **Decided: `bcrypt`**                   | Explicitly required by `US-01` AC #6 and `US-15` AC #7                                                                                |
| **ADR-05** | Unit Test Framework | `TBD` (CTest / GoogleTest / Catch2)     | Clean CMake/CTest integration                                                                                                         |
| **ADR-06** | DB Migrations       | **Decided: `migrate/migrate:v4.20.1`**  | Already configured in `docker-compose.yaml`                                                                                           |
| **ADR-07** | Money Type          | **Decided: `int64_t` / `BIGINT` (VND)** | Avoids floating-point rounding errors in billing & receipts                                                                           |
| **ADR-08** | Vietnamese Search   | **Decided: PostgreSQL `unaccent`**      | Satisfies `US-11` AC #5 ("nguyen van" -> "Nguyễn Văn An") within 2s                                                                   |

---

## 4. Scope & Module Breakdown (Mapped to `user_story.xlsx`)

### Release v1.0 Scope

- **Must-have (Phase 1):** `US-01`, `US-02`, `US-03`, `US-04`, `US-05`, `US-07`, `US-08`, `US-09`, `US-10`, `US-11`, `US-12`, `US-15`, `US-17`
- **Should-have (Phase 2):** `US-06`, `US-16`, `US-18`, `US-19`, `US-20`
- **Out of Scope for v1.0 (Roadmap v2.0):** `US-13` (Parking fees), `US-14` (Electricity/Water/Internet pass-through)

### Module Responsibilities & Dependency Direction

| Module              | Path                     | Covered User Stories                                                                                                                               | Depends On                                    |
| ------------------- | ------------------------ | -------------------------------------------------------------------------------------------------------------------------------------------------- | --------------------------------------------- |
| **Core**            | `src/core/`              | Shared DB connection/transaction, `.env` config, logging, `IClock`, `IPasswordHasher` (`bcrypt`), common `Result`/errors                           | External libs                                 |
| **Auth**            | `src/modules/auth/`      | `US-01` (Login, RBAC, 30m idle timeout, 15m lockout, audit), `US-02` (Change password), `US-15` (Register with 8-char BQT code), `US-16` (Profile) | `core`                                        |
| **Household**       | `src/modules/household/` | `US-03` (Households), `US-04` (Residents), `US-05` (Temp stay/absence), `US-17` (Birth/move-out/death), `US-18` (Household move-out/split)         | `core`, `auth` (session/actor)                |
| **Fee**             | `src/modules/fee/`       | `US-07` (Fee catalog + defaults), `US-08` (Update/deactivate + price history), `US-19` (Voluntary campaigns)                                       | `core`, `auth`                                |
| **Payment**         | `src/modules/payment/`   | `US-09` (Monthly invoices + proration), `US-10` (Partial/overpayment, credit balance, receipts, voiding), `US-20` (Voluntary contributions)        | `core`, `auth`, `household`, `fee`            |
| **Report**          | `src/modules/report/`    | `US-06` (Resident report export), `US-11` (Search households & payment history), `US-12` (Revenue, debt, overdue, collection rate)                 | `core`, `auth`, `household`, `fee`, `payment` |
| **App (API + Web)** | `src/app/` & `web/`      | `main.cpp`, Crow HTTP routes/controllers, JSON serialization, session middleware, Web UI screens (`BQT` / `THU_QUY`)                               | All modules                                   |

---

## 5. Cross-Cutting Invariants & Security Rules

- **RBAC (`US-01` AC #4):** Enforced in the **Service layer** on every call using the active `Session` (e.g., `THU_QUY` cannot mutate household/resident records).
- **Session Idle Timeout (`US-01` AC #8):** Every authenticated service call checks `now - session.last_activity_at <= 30 min`; if exceeded, mark session `EXPIRED` and require re-login; otherwise refresh `last_activity_at`.
- **Defense in Depth:** Critical invariants are enforced in both C++ Domain logic and PostgreSQL `CHECK` / `UNIQUE` / `FOREIGN KEY` constraints.
- **SQL Injection Prevention:** Parameterized queries only (never concatenate user input into SQL strings).

---

## 6. Database Schema Roadmap

- **Implemented (`main`):**
    - `001_create_account` — `accounts` (roles, lockout counters, optimistic lock `version`)
    - `002_create_session` — `sessions` (UUID PK, state machine invariant, active partial index)
    - `003_create_login_history` — `login_history` (login audit log)
- **Planned Migrations:**
    - `004_extend_auth_for_registration` — add `full_name`, `phone`, `email` to `accounts`; create `registration_codes` (8-char one-time BQT codes for `US-15`); enable `unaccent` extension
    - `005_create_household_and_residents` — `households`, `household_history`, `residents`, `resident_events` (temp stay/absence, birth/move-out/death)
    - `006_create_fees_and_campaigns` — `fee_items`, `fee_price_history`, `voluntary_campaigns`
    - `007_create_invoices_and_payments` — `invoices`, `invoice_lines` (immutable snapshots), `payments`/`receipts` (with voiding support), household credit balance ledger
