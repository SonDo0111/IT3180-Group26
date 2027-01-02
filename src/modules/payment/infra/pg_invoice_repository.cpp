#include "modules/payment/infra/pg_invoice_repository.hpp"

#include <algorithm>
#include <pqxx/pqxx>

namespace it3180 {
namespace {

constexpr auto kInvoiceColumns = "id, apartment_code, to_char(period_start,'YYYY-MM'),"
                                 " to_char(due_date,'YYYY-MM-DD'), area_m2_at_issue::text, "
                                 "occupied_days, period_days, total_vnd,"
                                 " paid_vnd, credit_vnd, outstanding_vnd, payment_status";

constexpr auto kReceiptColumns =
    "r.id,r.invoice_id,i.apartment_code,h.head_name,to_char(i.period_start,'YYYY-MM'),"
    "r.amount_vnd,r.applied_vnd,r.excess_vnd,r.recorded_by,"
    "to_char(r.recorded_at AT TIME ZONE 'UTC','YYYY-MM-DD\"T\"HH24:MI:SS\"Z\"'),"
    "coalesce(r.voided_by,''),coalesce(to_char(r.voided_at AT TIME ZONE 'UTC',"
    "'YYYY-MM-DD\"T\"HH24:MI:SS\"Z\"'),''),coalesce(r.void_reason,'')";

Invoice readInvoice(const pqxx::row& row)
{
    return {row[0].as<std::int64_t>(), row[1].as<std::string>(),   row[2].as<std::string>(),
            row[3].as<std::string>(),  row[4].as<std::string>(),   row[5].as<int>(),
            row[6].as<int>(),          row[7].as<std::int64_t>(),  row[8].as<std::int64_t>(),
            row[9].as<std::int64_t>(), row[10].as<std::int64_t>(), row[11].as<std::string>()};
}

Receipt readReceipt(const pqxx::row& row)
{
    return {row[0].as<std::int64_t>(), row[1].as<std::int64_t>(), row[2].as<std::string>(),
            row[3].as<std::string>(),  row[4].as<std::string>(),  row[5].as<std::int64_t>(),
            row[6].as<std::int64_t>(), row[7].as<std::int64_t>(), row[8].as<std::string>(),
            row[9].as<std::string>(),  row[10].as<std::string>(), row[11].as<std::string>(),
            row[12].as<std::string>()};
}

std::vector<InvoiceLine> readLines(pqxx::transaction_base& tx, std::int64_t id)
{
    std::vector<InvoiceLine> lines;
    for (const auto& row : tx.exec("SELECT fee_name,calculation,unit_price_vnd,amount_vnd"
                                   " FROM invoice_lines WHERE invoice_id=$1 ORDER BY fee_id",
                                   pqxx::params{id})) {
        lines.push_back({row[0].as<std::string>(), row[1].as<std::string>(),
                         row[2].as<std::int64_t>(), row[3].as<std::int64_t>()});
    }
    return lines;
}

void applyAvailableCredit(pqxx::work& tx, std::int64_t id, bool allow_same_period = false)
{
    // Phân bổ theo từng biên lai để khi hủy một biên lai chỉ hoàn tác đúng phần dư của biên lai đó.
    tx.exec(R"sql(
        WITH notice AS (
            SELECT i.id,i.apartment_code,i.period_start,i.outstanding_vnd,h.credit_balance_vnd
            FROM invoice_balances i JOIN households h USING(apartment_code)
            WHERE i.id=$1 AND i.outstanding_vnd > 0
        ), sources AS (
            SELECT r.id, i.period_start, r.excess_vnd - COALESCE((
                SELECT sum(c.amount_vnd) FROM invoice_credit_applications c WHERE c.receipt_id=r.id
            ),0) AS available
            FROM receipts r JOIN invoices i ON i.id=r.invoice_id
            JOIN notice n ON n.apartment_code=i.apartment_code
            WHERE r.excess_vnd > 0 AND r.voided_at IS NULL
        ), ordered AS (
            SELECT s.id, s.available, COALESCE(sum(s.available) OVER (ORDER BY s.period_start, s.id
                ROWS BETWEEN UNBOUNDED PRECEDING AND 1 PRECEDING),0) AS used_before
            FROM sources s CROSS JOIN notice n
            WHERE (CASE WHEN $2::boolean THEN s.period_start <= n.period_start
                        ELSE s.period_start < n.period_start END)
              AND s.available > 0
        ), assigned AS (
            SELECT o.id, GREATEST(0,LEAST(o.available,n.outstanding_vnd-o.used_before)) AS amount
            FROM ordered o CROSS JOIN notice n
        ), carried AS (
            SELECT GREATEST(0, LEAST(n.credit_balance_vnd - COALESCE((SELECT sum(available) FROM sources),0),
                n.outstanding_vnd - COALESCE((SELECT sum(amount) FROM assigned),0))) AS amount
            FROM notice n
        ), writes AS (
            INSERT INTO invoice_credit_applications(invoice_id,receipt_id,amount_vnd)
            SELECT $1::bigint,id,amount::bigint FROM assigned WHERE amount>0
            UNION ALL SELECT $1::bigint,NULL,amount::bigint FROM carried WHERE amount>0
            RETURNING amount_vnd
        )
        UPDATE households h SET credit_balance_vnd=h.credit_balance_vnd - used.amount,
            updated_at=clock_timestamp()
        FROM notice n CROSS JOIN (SELECT coalesce(sum(amount_vnd),0)::bigint AS amount FROM writes) used
        WHERE h.apartment_code=n.apartment_code AND used.amount>0
    )sql",
            pqxx::params{id, allow_same_period});
}

} // namespace

Result PgInvoiceRepository::generate(std::string_view period, std::string_view actor,
                                     InvoiceGeneration& stats)
{
    const auto date = std::string{period} + "-01";
    pqxx::connection connection(connection_string_);
    pqxx::work tx(connection);
    tx.exec("SELECT pg_advisory_xact_lock(318009, $1::date - DATE '2000-01-01')",
            pqxx::params{date});
    // Chụp diện tích và đơn giá trong cùng câu SQL, chỉ thêm dòng cho thông báo vừa tạo.
    const auto result = tx.exec(R"sql(
        WITH bounds AS (
            SELECT $1::date AS start_day, ($1::date + INTERVAL '1 month')::date AS end_day
        ), occupants AS MATERIALIZED (
            SELECT h.apartment_code, h.area_m2, b.start_day,
                b.end_day - b.start_day AS period_days,
                LEAST(b.end_day, coalesce(h.move_out_date + 1, b.end_day))
                    - GREATEST(h.move_in_date, b.start_day) AS occupied_days
            FROM households h CROSS JOIN bounds b
            WHERE h.move_in_date < b.end_day AND
                (h.status='ACTIVE' OR h.move_out_date >= b.start_day)
            ORDER BY h.apartment_code FOR UPDATE OF h
        ), existing AS (
            SELECT count(*) AS count FROM invoices i JOIN occupants o
            ON i.apartment_code=o.apartment_code AND i.period_start=o.start_day
        ), pending AS (
            SELECT o.* FROM occupants o WHERE NOT EXISTS (
                SELECT FROM invoices i WHERE i.apartment_code=o.apartment_code
                AND i.period_start=o.start_day
            )
        ), fees AS MATERIALIZED (
            SELECT id, name, calculation, unit_price_vnd FROM fee_items
            WHERE active AND category='MANDATORY' AND cycle='MONTHLY'
        ), amounts AS MATERIALIZED (
            SELECT p.*, f.id AS fee_id, f.name, f.calculation, f.unit_price_vnd,
                round(f.unit_price_vnd::numeric * CASE WHEN f.calculation='AREA'
                     THEN p.area_m2 ELSE 1 END * p.occupied_days / p.period_days) AS amount
            FROM pending p CROSS JOIN fees f
            WHERE NOT EXISTS (SELECT FROM fees WHERE calculation='VEHICLE')
        ), created AS (
            INSERT INTO invoices(apartment_code,period_start,due_date,area_m2_at_issue,
                                 occupied_days,period_days,total_vnd,issued_by)
            SELECT apartment_code,start_day,start_day+9,area_m2,occupied_days,period_days,
                   sum(amount)::bigint,$2
            FROM amounts GROUP BY apartment_code,start_day,area_m2,occupied_days,period_days
            ON CONFLICT (apartment_code,period_start) DO NOTHING
            RETURNING id,apartment_code
        ), lines AS (
            INSERT INTO invoice_lines(invoice_id,fee_id,fee_name,calculation,unit_price_vnd,amount_vnd)
            SELECT c.id,a.fee_id,a.name,a.calculation,a.unit_price_vnd,a.amount::bigint
            FROM created c JOIN amounts a USING(apartment_code)
        )
        SELECT (SELECT count(*) FROM fees),
               EXISTS(SELECT FROM fees WHERE calculation='VEHICLE'),
               (SELECT count FROM existing), (SELECT count(*) FROM created),
               (SELECT count(*) FROM occupants), c.id
        FROM (SELECT 1) summary LEFT JOIN created c ON TRUE ORDER BY c.apartment_code
    )sql",
                                pqxx::params{date, std::string{actor}});
    const auto row = result[0];
    stats.existing = row[2].as<std::int64_t>();
    stats.created = row[3].as<std::int64_t>();
    if (row[4].as<std::int64_t>() == 0) {
        return Result::fail("Không có hộ đang cư trú trong kỳ đã chọn.", ErrorCode::kConflict);
    }
    if (stats.created == 0 && stats.existing == row[4].as<std::int64_t>()) {
        return Result::ok("Các hộ trong kỳ đã có thông báo phí.");
    }
    if (row[0].as<std::int64_t>() == 0) {
        return Result::fail("Chưa có khoản thu bắt buộc hàng tháng đang áp dụng.",
                            ErrorCode::kConflict);
    }
    if (row[1].as<bool>()) {
        return Result::fail("Kỳ thu có phí tính theo xe nhưng hệ thống chưa có dữ liệu xe.",
                            ErrorCode::kConflict);
    }
    for (const auto& created : result) {
        if (!created[5].is_null()) {
            applyAvailableCredit(tx, created[5].as<std::int64_t>());
        }
    }
    tx.commit();
    return Result::ok("Đã lập thông báo cho các hộ chưa có thông báo trong kỳ.");
}

std::vector<Invoice> PgInvoiceRepository::list(std::string_view period) const
{
    pqxx::connection connection(connection_string_);
    pqxx::read_transaction tx(connection);
    std::vector<Invoice> invoices;
    const auto date = period.empty() ? std::string{} : std::string{period} + "-01";
    const auto sql = std::string{"SELECT "} + kInvoiceColumns +
                     " FROM invoice_balances WHERE NULLIF($1,'')::date IS NULL OR "
                     "period_start=NULLIF($1,'')::date"
                     " ORDER BY period_start DESC, apartment_code";
    for (const auto& row : tx.exec(sql, pqxx::params{date})) {
        invoices.push_back(readInvoice(row));
    }
    return invoices;
}

std::optional<InvoiceDetail> PgInvoiceRepository::find(std::int64_t id) const
{
    pqxx::connection connection(connection_string_);
    pqxx::read_transaction tx(connection);
    const auto rows =
        tx.exec(std::string{"SELECT "} + kInvoiceColumns + " FROM invoice_balances WHERE id=$1",
                pqxx::params{id});
    if (rows.empty()) {
        return std::nullopt;
    }
    return InvoiceDetail{readInvoice(rows[0]), readLines(tx, id)};
}

Result PgInvoiceRepository::recordPayment(std::int64_t id, const PaymentRequest& payment,
                                          std::string_view actor, PaymentOutcome& outcome)
{
    pqxx::connection connection(connection_string_);
    pqxx::work tx(connection);
    // Cùng khóa hộ như luồng lập thông báo và hủy biên lai để số dư không bị ghi đè.
    const auto household = tx.exec("SELECT h.apartment_code FROM invoices i JOIN households h"
                                   " USING(apartment_code) WHERE i.id=$1 FOR UPDATE OF h",
                                   pqxx::params{id});
    if (household.empty()) {
        return Result::fail("Không tìm thấy thông báo phí.", ErrorCode::kNotFound);
    }
    const auto previous =
        tx.exec("SELECT id,amount_vnd,excess_vnd,voided_at IS NOT NULL FROM receipts"
                " WHERE invoice_id=$1 AND request_id=$2::uuid",
                pqxx::params{id, payment.request_id});
    if (!previous.empty()) {
        if (previous[0][3].as<bool>()) {
            return Result::fail("Mã yêu cầu thuộc biên lai đã hủy. Vui lòng tạo giao dịch mới.",
                                ErrorCode::kConflict);
        }
        if (previous[0][1].as<std::int64_t>() != payment.amount_vnd) {
            return Result::fail("Mã yêu cầu đã được dùng cho số tiền khác.", ErrorCode::kConflict);
        }
        outcome = {previous[0][0].as<std::int64_t>(), previous[0][2].as<std::int64_t>()};
        return Result::ok("Khoản thu đã được ghi nhận trước đó.");
    }
    const auto view =
        tx.exec("SELECT outstanding_vnd FROM invoice_balances WHERE id=$1", pqxx::params{id});
    const auto outstanding = view[0][0].as<std::int64_t>();
    if (outstanding == 0) {
        return Result::fail("Thông báo phí đã được thanh toán đủ.", ErrorCode::kConflict);
    }
    const auto applied = std::min(outstanding, payment.amount_vnd);
    outcome.excess_vnd = payment.amount_vnd - applied;
    if (outcome.excess_vnd > 0 && !payment.confirm_excess) {
        return Result::fail("Số tiền thu lớn hơn công nợ. Xác nhận số tiền thu dư để tiếp tục.",
                            ErrorCode::kConflict);
    }
    const auto row = tx.exec(
        "INSERT INTO receipts(invoice_id,request_id,amount_vnd,applied_vnd,recorded_by)"
        " VALUES($1,$2::uuid,$3,$4,$5) RETURNING id",
        pqxx::params{id, payment.request_id, payment.amount_vnd, applied, std::string{actor}});
    outcome.receipt_id = row[0][0].as<std::int64_t>();
    if (outcome.excess_vnd > 0) {
        const auto apt_code = household[0][0].as<std::string>();
        tx.exec("UPDATE households SET credit_balance_vnd=credit_balance_vnd+$2, "
                "updated_at=clock_timestamp()"
                " WHERE apartment_code=$1",
                pqxx::params{apt_code, outcome.excess_vnd});
        for (const auto& later :
             tx.exec("SELECT id FROM invoice_balances WHERE apartment_code=$1 "
                     "AND period_start > (SELECT period_start FROM invoices WHERE id=$2) "
                     "AND outstanding_vnd > 0 ORDER BY period_start, id",
                     pqxx::params{apt_code, id})) {
            applyAvailableCredit(tx, later[0].as<std::int64_t>(), false);
        }
    }
    tx.commit();
    return Result::ok("Đã ghi nhận thanh toán và cấp biên lai.");
}

std::optional<std::vector<Receipt>> PgInvoiceRepository::listReceipts(std::int64_t invoice_id) const
{
    pqxx::connection connection(connection_string_);
    pqxx::read_transaction tx(connection);
    if (tx.exec("SELECT FROM invoices WHERE id=$1", pqxx::params{invoice_id}).empty()) {
        return std::nullopt;
    }
    std::vector<Receipt> records;
    for (const auto& row :
         tx.exec(std::string{"SELECT "} + kReceiptColumns +
                     " FROM receipts r JOIN invoices i ON i.id=r.invoice_id"
                     " JOIN households h USING(apartment_code) WHERE i.id=$1 ORDER BY r.id DESC",
                 pqxx::params{invoice_id})) {
        records.push_back(readReceipt(row));
    }
    return records;
}

std::optional<std::vector<Receipt>>
PgInvoiceRepository::householdReceipts(std::string_view apartment) const
{
    pqxx::connection connection(connection_string_);
    pqxx::read_transaction tx(connection);
    const auto code = std::string{apartment};
    if (tx.exec("SELECT FROM households WHERE apartment_code=$1", pqxx::params{code}).empty()) {
        return std::nullopt;
    }
    std::vector<Receipt> records;
    for (const auto& row : tx.exec(std::string{"SELECT "} + kReceiptColumns +
                                       " FROM receipts r JOIN invoices i ON i.id=r.invoice_id"
                                       " JOIN households h USING(apartment_code) WHERE "
                                       "i.apartment_code=$1 ORDER BY r.id DESC",
                                   pqxx::params{code})) {
        records.push_back(readReceipt(row));
    }
    return records;
}

std::optional<ReceiptDetail> PgInvoiceRepository::findReceipt(std::int64_t id) const
{
    pqxx::connection connection(connection_string_);
    pqxx::read_transaction tx(connection);
    const auto rows = tx.exec(std::string{"SELECT "} + kReceiptColumns +
                                  " FROM receipts r JOIN invoices i ON i.id=r.invoice_id"
                                  " JOIN households h USING(apartment_code) WHERE r.id=$1",
                              pqxx::params{id});
    if (rows.empty()) {
        return std::nullopt;
    }
    const auto receipt = readReceipt(rows[0]);
    return ReceiptDetail{receipt, readLines(tx, receipt.invoice_id)};
}

Result PgInvoiceRepository::voidReceipt(std::int64_t id, std::string_view reason,
                                        std::string_view actor)
{
    pqxx::connection connection(connection_string_);
    pqxx::work tx(connection);
    const auto household =
        tx.exec("SELECT h.apartment_code, r.invoice_id FROM receipts r JOIN invoices i"
                " ON r.invoice_id=i.id JOIN households h USING(apartment_code) "
                "WHERE r.id=$1 FOR UPDATE OF h",
                pqxx::params{id});
    if (household.empty()) {
        return Result::fail("Không tìm thấy biên lai.", ErrorCode::kNotFound);
    }
    const auto invoice_id = household[0][1].as<std::int64_t>();
    const auto rows =
        tx.exec("UPDATE receipts SET voided_at=clock_timestamp(),voided_by=$2,void_reason=$3"
                " WHERE id=$1 AND voided_at IS NULL RETURNING excess_vnd",
                pqxx::params{id, std::string{actor}, std::string{reason}});
    if (rows.empty()) {
        return Result::fail("Biên lai đã được hủy.", ErrorCode::kConflict);
    }
    // Phần dư đã cấn trừ được bỏ khỏi số đã nộp của kỳ sau qua view, phần chưa dùng trừ khỏi số dư
    // hộ.
    tx.exec("UPDATE households SET credit_balance_vnd=credit_balance_vnd - ($3::bigint -"
            " COALESCE((SELECT sum(amount_vnd) FROM invoice_credit_applications WHERE "
            "receipt_id=$2),0)),"
            " updated_at=clock_timestamp() WHERE apartment_code=$1",
            pqxx::params{household[0][0].as<std::string>(), id, rows[0][0].as<std::int64_t>()});
    for (const auto& affected :
         tx.exec("SELECT DISTINCT affected.id, affected.period_start FROM ("
                 "  SELECT i.id, i.period_start FROM invoices i WHERE i.id=$2 "
                 "  UNION "
                 "  SELECT i.id, i.period_start FROM invoice_credit_applications c "
                 "  JOIN invoices i ON i.id=c.invoice_id WHERE c.receipt_id=$1"
                 ") affected ORDER BY affected.period_start, affected.id",
                 pqxx::params{id, invoice_id})) {
        applyAvailableCredit(tx, affected[0].as<std::int64_t>(), true);
    }
    tx.commit();
    return Result::ok("Đã hủy biên lai và hoàn tác khoản thanh toán.");
}

} // namespace it3180
