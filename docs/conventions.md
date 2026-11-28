# Team Conventions & Workflow — IT3180 Group 26

---

## 1. Git Branching & Commit Conventions

### Branches

- `main` — stable, reviewed, always builds and passes tests.
- `develop` — integration branch for ongoing sprint work.
- Feature/task branches created from `develop` (or `main` when agreed):
    - `feat/<us-id>-<short-desc>` (e.g., `feat/us01-login-service`)
    - `fix/<issue-id>-<short-desc>`
    - `docs/<topic>` (e.g., `docs/uc1-analysis`)
    - `chore/<topic>` (e.g., `chore/setupdb`)

### Commit Messages (Conventional Commits)

Format: `<type>(<scope>): <short imperative summary>`

- Types: `feat`, `fix`, `docs`, `chore`, `refactor`, `test`, `build`, `ci`
- Examples:
    - `feat(auth): implement lazy unlock and 15m lockout window`
    - `docs(uc02): add activity diagram for household registration`
    - `test(auth): add unit tests for UC01 login scenarios`

### Pull Requests & Definition of Done

Every PR must follow `.github/pull_request_template.md`:

- Link the issue (`Closes #...`)
- Compiles cleanly with no warnings
- All unit tests & Gherkin acceptance scenarios pass
- Integration tested against PostgreSQL (Docker) when touching DB/repositories
- SQL migrations/seeds and docs updated if schema or design changed
- At least 1 teammate review before merging

---

## 2. C++ Coding Standards

- Follow `.clang-format` (LLVM base, 4 spaces, no tabs, 100-column limit, Stroustrup braces, left-aligned pointers/references).
- Run `clang-format` before pushing.
- Use `#pragma once` in all headers.
- Naming:
    - Files: `snake_case.hpp` / `snake_case.cpp` (e.g., `payment.hpp`, `auth_service.cpp`)
    - Classes/Structs/Enums: `PascalCase`
    - Functions/Variables: `snake_case` (or `camelCase` — pick one as a team and keep it consistent)
    - Constants/Enum values: `kPascalCase` or `UPPER_SNAKE_CASE`
    - Member fields: trailing underscore `member_`
- Modern C++ practices:
    - Prefer `std::unique_ptr` / value semantics over raw owning pointers.
    - Mark read-only methods `const`, single-arg constructors `explicit`, and enums `enum class`.
    - Use parameterized SQL queries only (never concatenate user input into SQL strings).

---

## 3. Database & Migration Conventions

- Migration files live in `db/migrations/` with paired files:
    - `NNN_<action>_<table_or_topic>.up.sql`
    - `NNN_<action>_<table_or_topic>.down.sql`
- Wrap every migration in `BEGIN; ... COMMIT;`.
- Never edit an already-merged migration; create a new numbered migration instead.
- Coordinate migration numbers across the team (check `main` / `develop` before picking `NNN`).
- Keep seed data in `db/seed/` safe for development only (never commit real secrets in `.env`).

---

## 4. Analysis & Documentation Conventions

- Place use-case analysis under `docs/analysis/ucXX/`:
    - `docs/analysis/ucXX/spec.md` (copy from `docs/analysis/TEMPLATE.md`)
    - `docs/analysis/ucXX/diagrams/*.puml` (include shared `style.iuml`)
- Keep sprint plans and retrospectives in `docs/sprints/sprint-XX.md`.
