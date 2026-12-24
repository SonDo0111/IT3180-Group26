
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
| GET | /auth/profile | Xem thông tin tài khoản đang đăng nhập | BQT, THU_QUY | US-16 |
| PUT | /auth/profile | Sửa `full_name`, `phone`, `email` của tài khoản đang đăng nhập | BQT, THU_QUY | US-16 |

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
| POST | /households/{code}/move-out | Ghi nhận hộ chuyển đi | BQT | US-18 |
| POST | /households/{code}/split | Tách nhân khẩu sang căn hộ mới | BQT | US-18 |

- `GET /households` nhận `q` để tìm theo số căn hoặc tên chủ hộ không dấu, và `status` nhận `ACTIVE` hoặc `MOVED_OUT`.
- `GET /households/{code}/residents` mặc định chỉ trả nhân khẩu đang cư trú. Thêm `include_inactive=1` để xem cả nhân khẩu đã chuyển đi hoặc qua đời.
- `POST /residents/{id}/events` nhận `type`: `TEMPORARY_STAY`, `TEMPORARY_ABSENCE`, `MOVE_OUT` hoặc `DEATH`. Khi chủ hộ chuyển đi hoặc qua đời và hộ còn người cư trú, gửi `new_head_resident_id`.
- Hộ chuyển đi nhận `move_out_date`, `reason`. Nếu có công nợ, API trả 409 kèm `data.outstanding_vnd` để BQT xác nhận lại bằng `confirmed_debt_vnd`. Khi lập thông báo lần đầu, ngày chuyển đi được tính vào số ngày cư trú.
- Tách hộ nhận thông tin căn mới, `resident_ids`, `new_head_resident_id` và `remaining_head_resident_id` khi chủ hộ cũ chuyển sang căn mới. Công nợ và lịch sử đóng phí ở lại căn ban đầu.

## 4. Fee Management

| Method | Endpoint | Description | Access | User Story |
|---|---|---|---|---|
| GET | /fees | List fee items | BQT, THU_QUY | US-07 |
| POST | /fees | Create fee item | BQT, THU_QUY | US-07 |
| PUT | /fees/{id} | Update fee item | BQT, THU_QUY | US-08 |
| PATCH | /fees/{id}/status | Activate/deactivate fee item | BQT, THU_QUY | US-08 |
| GET | /fees/{id}/history | Fee price history | BQT, THU_QUY | US-08 |

Create accepts `name`, `category` (`MANDATORY` or `VOLUNTARY`), `cycle`
(`MONTHLY` or `CAMPAIGN`), `calculation` (`AREA`, `VEHICLE` or `FIXED`) and
positive integer `unit_price_vnd`. Update accepts `unit_price_vnd`; status accepts
boolean `active`. The catalog includes inactive items. Each price history entry
contains `old_unit_price_vnd`, `new_unit_price_vnd`, `effective_at` (UTC) and
`changed_by`. Apply migration 008 to install the two default fees.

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

US-09 generation accepts `{ "period": "YYYY-MM" }` and returns the counts of
created and existing notices for eligible households. The list accepts an optional
`period` query parameter. Details include the area and unit prices captured when
the notice was created, the prorated days and the total in whole VND. Each line
is rounded to whole VND before totaling. Monthly mandatory vehicle fees require
vehicle data, which is outside the v1.0 vehicle-fee scope.

US-10 payments take `amount_vnd` (positive integer), `request_id` (UUID reused
when retrying the same payment) and optional `confirm_excess`. An unconfirmed
overpayment returns `409` with `data.excess_vnd`; confirmation records the surplus
as household credit. Newly generated later invoices apply available credit from
earlier periods. Receipt cancellation accepts `reason`, keeps the receipt in
history and reverses both the payment and any credit allocated from it. Apply
migration 010 before running the US-10 server.

## 6. Reports

| Method | Endpoint | Description | Access | User Story |
|---|---|---|---|---|
| GET | /reports/revenue | Revenue statistics | BQT, THU_QUY | US-12 |
| GET | /reports/debts | Outstanding and overdue fees | BQT, THU_QUY | US-12 |
| GET | /reports/export | Export reports | BQT, THU_QUY | US-12 |
| GET | /reports/summary | Revenue, debts and CSV from one database snapshot | BQT, THU_QUY | US-12 |
| GET | /reports/residency | Thống kê hộ, nhân khẩu và biến động theo kỳ | BQT | US-06 |
| GET | /reports/residency/export | Xuất báo cáo nhân khẩu dưới dạng XLSX | BQT | US-06 |

### Đóng góp tự nguyện

| Method | Endpoint | Description | Access | User Story |
|---|---|---|---|---|
| GET | /contributions/campaigns | Danh sách và thống kê từng đợt, lọc theo `from`, `to` | BQT, THU_QUY | US-19, US-21 |
| POST | /contributions/campaigns | Tạo đợt với `name`, `start_date`, `end_date`, `partner` và `suggested_vnd` tùy chọn | BQT, THU_QUY | US-19 |
| PUT | /contributions/campaigns/{id}/state | Đóng đợt hoặc mở lại với `open` | BQT, THU_QUY (mở lại chỉ BQT) | US-19 |
| DELETE | /contributions/campaigns/{id} | Xóa đợt chưa có đóng góp | BQT, THU_QUY | US-19 |
| POST | /contributions/campaigns/{id}/receipts | Ghi sổ theo `apartment_code`, `amount_vnd` và UUID `request_id` | THU_QUY | US-20 |
| GET | /contributions/receipts/{id} | Xem biên lai để in | BQT, THU_QUY | US-20 |
| GET | /contributions/campaigns/{id}/statistics | Số hộ đã đóng, tổng thu, trung bình, chi tiết và XLSX Base64 từ cùng bản đọc | BQT, THU_QUY | US-21 |

Report endpoints require `period=YYYY-MM`, `period=YYYY-Q1` through `YYYY-Q4`,
or `period=YYYY`. Reports group by invoice period. Amounts collected count money
applied to the invoices, including allocated credit, with unapplied excess and
voided receipts excluded. Partial payments are allocated across mandatory lines
in proportion to their amount, preserving the exact total in whole VND. Overdue
days use the local date in Vietnam. The summary includes the matching CSV as
`data.csv`, so the browser can export the displayed snapshot.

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
