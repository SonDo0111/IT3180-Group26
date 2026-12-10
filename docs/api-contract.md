
# API Contract — IT3180 Group 26

> Status: Draft
> Scope: Release v1.0 — Must-have User Stories

## 1. General Conventions

- Base URL: `/api`
- Data format: JSON
- Naming convention: snake_case
- Date format: YYYY-MM-DD
- Billing period: YYYY-MM
- Currency: integer VND (int64_t / BIGINT)
- Protected APIs require a valid session.

## 2. Authentication

| Method | Endpoint | Description | Access | User Story |
|---|---|---|---|---|
| POST | /auth/login | Login | Public | US-01 |
| POST | /auth/logout | Logout | Authenticated | US-01 |
| POST | /auth/register | Register account | Public | US-15 |
| POST | /auth/registration-codes | Issue a one-time registration code | BQT | US-15 |
| POST | /auth/change-password | Change password | Authenticated | US-02 |

For US-02, send `old_password`, `new_password`, and `confirmation` as JSON strings.
The endpoint uses the active session cookie. It returns `200` after saving the
new bcrypt hash, `400` for invalid input or an incorrect current password, and
`401` when the session is missing or expired.

For US-15, the registration request carries `full_name`, `username`, `phone`,
`password`, `confirmation`, `role` and `code`. The role is `BQT` or `THU_QUY`.
The code issuance request carries `role` and returns `data.code` once. Each code
has eight characters, belongs to one role and can be redeemed once. Apply
migration 007 before using these endpoints.

## 3. Household and Residents

| Method | Endpoint | Description | Access | User Story |
|---|---|---|---|---|
| GET | /households | List and search households | BQT, THU_QUY | US-11 |
| POST | /households | Create household | BQT | US-03 |
| GET | /households/{code} | Get household details | BQT, THU_QUY | US-03, US-11 |
| PUT | /households/{code} | Update household | BQT | US-03 |
| GET | /households/{code}/history | Household change history | BQT | US-03 |
| GET | /households/{code}/residents | List residents | BQT | US-04 |
| POST | /households/{code}/residents | Add resident | BQT | US-04 |
| PUT | /residents/{id} | Update resident | BQT | US-04 |
| GET | /residents/{id}/events | View resident events | BQT | US-05, US-17 |
| POST | /residents/{id}/events | Record residency change, move-out or death | BQT | US-05, US-17 |
| POST | /households/{code}/births | Record newborn resident | BQT | US-17 |

## 4. Fee Management

| Method | Endpoint | Description | Access | User Story |
|---|---|---|---|---|
| GET | /fees | List fee items | BQT, THU_QUY | US-07 |
| POST | /fees | Create fee item | BQT, THU_QUY | US-07 |
| PUT | /fees/{id} | Update fee item | BQT, THU_QUY | US-08 |
| PATCH | /fees/{id}/status | Activate/deactivate fee item | BQT, THU_QUY | US-08 |
| GET | /fees/{id}/history | Fee price history | BQT, THU_QUY | US-08 |

## 5. Invoices and Payments

| Method | Endpoint | Description | Access | User Story |
|---|---|---|---|---|
| POST | /invoices/generate | Generate monthly invoices | THU_QUY | US-09 |
| GET | /invoices | List invoices | BQT, THU_QUY | US-09 |
| GET | /invoices/{id} | Invoice details | BQT, THU_QUY | US-09 |
| POST | /invoices/{id}/payments | Record payment | THU_QUY | US-10 |
| GET | /invoices/{id}/payments | Payment history | BQT, THU_QUY | US-10 |
| GET | /receipts/{id} | Receipt details | BQT, THU_QUY | US-10 |
| POST | /receipts/{id}/void | Void receipt | THU_QUY | US-10 |
| GET | /households/{code}/payments | Household payment history | BQT, THU_QUY | US-11 |

## 6. Reports

| Method | Endpoint | Description | Access | User Story |
|---|---|---|---|---|
| GET | /reports/revenue | Revenue statistics | BQT, THU_QUY | US-12 |
| GET | /reports/debts | Outstanding and overdue fees | BQT, THU_QUY | US-12 |
| GET | /reports/export | Export reports | BQT, THU_QUY | US-12 |

## 7. HTTP Status Codes

| Code | Meaning |
|---|---|
| 200 | Success |
| 201 | Resource created |
| 400 | Invalid input |
| 401 | Authentication required or session expired |
| 403 | Permission denied |
| 404 | Resource not found |
| 409 | Duplicate data or business conflict |
| 423 | Account locked |
| 500 | Internal server error |

## 8. Security and Business Rules

- Validate permissions on the backend.
- Hash passwords using bcrypt.
- Never return passwords or password hashes in responses.
- Expire sessions after 30 minutes of inactivity.
- Lock accounts for 15 minutes according to US-01.
- Use parameterized SQL queries.
- Preserve existing invoice amounts after fee price changes.
- Prevent duplicate invoices for the same household and period.
- Preserve payment and receipt history when voiding receipts.
- Use database transactions for related financial operations.

## 9. Implementation Notes

- Endpoint names and access rules require team approval.
- Request and response schemas will be defined
  before implementing each module.
- Should-have User Stories are deferred until
  the Must-have scope is completed.
