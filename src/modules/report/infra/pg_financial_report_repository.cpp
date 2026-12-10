#include "modules/report/infra/pg_financial_report_repository.hpp"

#include <pqxx/pqxx>

namespace it3180 {

FinancialReport PgFinancialReportRepository::read(const ReportPeriod& period) const
{
    pqxx::connection connection(connection_string_);
    pqxx::read_transaction tx(connection);
    tx.exec("SET TRANSACTION ISOLATION LEVEL REPEATABLE READ");
    const auto args = pqxx::params{period.from, period.until};
    FinancialReport report;
    // Phân bổ theo giá trị từng dòng bằng số nguyên. Lấy hiệu lũy kế để tổng không sai vì làm tròn.
    const auto revenues = tx.exec(R"sql(
        WITH source AS (
            SELECT l.fee_id,l.fee_name,l.amount_vnd,i.total_vnd,
                i.total_vnd-i.outstanding_vnd AS collected_vnd,
                sum(l.amount_vnd) OVER (PARTITION BY l.invoice_id ORDER BY l.fee_id) AS subtotal
            FROM invoice_balances i JOIN invoice_lines l ON i.id=l.invoice_id
            WHERE i.period_start >= $1::date AND i.period_start < $2::date
        ), amounts AS (
            SELECT fee_id,fee_name,amount_vnd,
                COALESCE(floor(subtotal*collected_vnd/NULLIF(total_vnd,0)) -
                    floor((subtotal-amount_vnd)*collected_vnd/NULLIF(total_vnd,0)),0) AS collected
            FROM source
        )
        SELECT fee_name,sum(amount_vnd)::bigint,sum(collected)::bigint
        FROM amounts GROUP BY fee_id,fee_name ORDER BY fee_name,fee_id
    )sql", args);
    for (const auto& row : revenues) {
        const auto due = row[1].as<std::int64_t>();
        const auto collected = row[2].as<std::int64_t>();
        report.revenue.push_back({row[0].as<std::string>(), due, collected});
    }
    const auto totals = tx.exec(R"sql(
        SELECT COALESCE(sum(total_vnd),0)::bigint,
               COALESCE(sum(total_vnd-outstanding_vnd),0)::bigint
        FROM invoice_balances WHERE period_start >= $1::date AND period_start < $2::date
    )sql", args);
    report.due_vnd = totals[0][0].as<std::int64_t>();
    report.collected_vnd = totals[0][1].as<std::int64_t>();
    for (const auto& row : tx.exec(R"sql(
        SELECT i.apartment_code,h.head_name,to_char(i.period_start,'YYYY-MM'),
               to_char(i.due_date,'YYYY-MM-DD'),i.outstanding_vnd,
               GREATEST(0,(CURRENT_TIMESTAMP AT TIME ZONE 'Asia/Ho_Chi_Minh')::date-i.due_date),
               i.payment_status
        FROM invoice_balances i JOIN households h USING(apartment_code)
        WHERE i.period_start >= $1::date AND i.period_start < $2::date AND i.outstanding_vnd>0
        ORDER BY i.due_date,i.apartment_code
    )sql", args)) {
        report.debts.push_back({row[0].as<std::string>(),row[1].as<std::string>(),
            row[2].as<std::string>(),row[3].as<std::string>(),row[4].as<std::int64_t>(),
            row[5].as<int>(),row[6].as<std::string>()});
    }
    return report;
}

} // namespace it3180
