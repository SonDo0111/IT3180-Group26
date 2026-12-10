#include "modules/payment/infra/pg_invoice_repository.hpp"

#include <pqxx/pqxx>

namespace it3180 {
namespace {

constexpr auto kInvoiceColumns = "id, apartment_code, to_char(period_start,'YYYY-MM'),"
    " to_char(due_date,'YYYY-MM-DD'), area_m2_at_issue::text, occupied_days, period_days, total_vnd";

Invoice readInvoice(const pqxx::row& row)
{
    return {row[0].as<std::int64_t>(), row[1].as<std::string>(), row[2].as<std::string>(),
            row[3].as<std::string>(), row[4].as<std::string>(), row[5].as<int>(), row[6].as<int>(),
            row[7].as<std::int64_t>()};
}

} // namespace

Result PgInvoiceRepository::generate(std::string_view period, std::string_view actor,
                                     InvoiceGeneration& stats)
{
    const auto date = std::string{period} + "-01";
    pqxx::connection connection(connection_string_);
    pqxx::work tx(connection);
    tx.exec("SELECT pg_advisory_xact_lock(318009, $1::date - DATE '2000-01-01')", pqxx::params{date});
    // Chụp diện tích và đơn giá trong cùng câu SQL, chỉ thêm dòng cho thông báo vừa tạo.
    const auto result = tx.exec(R"sql(
        WITH bounds AS (
            SELECT $1::date AS start_day, ($1::date + INTERVAL '1 month')::date AS end_day
        ), occupants AS MATERIALIZED (
            SELECT h.apartment_code, h.area_m2, b.start_day,
                b.end_day - b.start_day AS period_days,
                b.end_day - GREATEST(h.move_in_date, b.start_day) AS occupied_days
            FROM households h CROSS JOIN bounds b
            WHERE h.status='ACTIVE' AND h.move_in_date < b.end_day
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
               (SELECT count(*) FROM occupants)
    )sql", pqxx::params{date, std::string{actor}});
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
        return Result::fail("Chưa có khoản thu bắt buộc hàng tháng đang áp dụng.", ErrorCode::kConflict);
    }
    if (row[1].as<bool>()) {
        return Result::fail("Kỳ thu có phí tính theo xe nhưng hệ thống chưa có dữ liệu xe.",
                            ErrorCode::kConflict);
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
        " FROM invoices WHERE NULLIF($1,'')::date IS NULL OR period_start=NULLIF($1,'')::date"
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
    const auto rows = tx.exec(std::string{"SELECT "} + kInvoiceColumns +
        " FROM invoices WHERE id=$1", pqxx::params{id});
    if (rows.empty()) {
        return std::nullopt;
    }
    InvoiceDetail detail{readInvoice(rows[0]), {}};
    for (const auto& row : tx.exec("SELECT fee_name,calculation,unit_price_vnd,amount_vnd"
                                  " FROM invoice_lines WHERE invoice_id=$1 ORDER BY fee_id",
                                  pqxx::params{id})) {
        detail.lines.push_back({row[0].as<std::string>(), row[1].as<std::string>(),
                                row[2].as<std::int64_t>(), row[3].as<std::int64_t>()});
    }
    return detail;
}

} // namespace it3180
