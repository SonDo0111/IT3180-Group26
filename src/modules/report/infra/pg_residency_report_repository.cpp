#include "modules/report/infra/pg_residency_report_repository.hpp"

#include <pqxx/pqxx>

namespace it3180 {

ResidencyReport PgResidencyReportRepository::read(const ReportPeriod& period) const
{
    pqxx::connection connection(url_);
    pqxx::work tx(connection);
    tx.exec("SET TRANSACTION ISOLATION LEVEL REPEATABLE READ, READ ONLY");
    const pqxx::params bounds{period.from, period.until};
    ResidencyReport report;
    report.households = tx.exec("SELECT count(*) FROM households "
                                "WHERE move_in_date < $2::date AND "
                                "(status='ACTIVE' OR move_out_date >= $1::date)",
                                bounds)[0][0]
                            .as<std::int64_t>();
    // Khi xem kỳ cũ, lấy căn nguồn của lần tách đầu tiên sau kỳ để phục hồi căn tại thời điểm đó.
    const auto residents = tx.exec(R"sql(
        SELECT r.id, h.apartment_code, r.full_name,
            CASE departure.event_type WHEN 'MOVE_OUT' THEN 'MOVED_OUT' WHEN 'DEATH' THEN 'DECEASED'
                ELSE 'RESIDING' END
        FROM residents r
        LEFT JOIN LATERAL (
            SELECT source_apartment FROM resident_household_transfers t
            WHERE t.resident_id=r.id AND t.transfer_date >= $2::date
            ORDER BY t.transfer_date,t.id LIMIT 1
        ) next_transfer ON true
        JOIN households h ON h.apartment_code=coalesce(next_transfer.source_apartment,r.apartment_code)
        LEFT JOIN LATERAL (
            SELECT event_type,event_date FROM resident_lifecycle_events e
            WHERE e.resident_id=r.id AND e.event_type IN ('MOVE_OUT','DEATH') AND e.event_date < $2::date
            ORDER BY e.event_date,e.id LIMIT 1
        ) departure ON true
        WHERE h.move_in_date < $2::date
          AND (h.status='ACTIVE' OR h.move_out_date >= $1::date)
          AND r.birth_date < $2::date
          AND (departure.event_date IS NULL OR departure.event_date >= $1::date)
          AND (r.status='RESIDING' OR EXISTS (
              SELECT FROM resident_lifecycle_events e WHERE e.resident_id=r.id AND e.event_type IN ('MOVE_OUT','DEATH')
          ))
        ORDER BY h.apartment_code,r.full_name,r.id
    )sql",
                                   bounds);
    for (const auto& row : residents) {
        report.residents.push_back({row[0].as<std::uint64_t>(), row[1].as<std::string>(),
                                    row[2].as<std::string>(), row[3].as<std::string>()});
    }
    const auto changes = tx.exec(R"sql(
        SELECT movement.resident_id,movement.apartment_code,r.full_name,movement.kind,
            to_char(movement.start_date,'YYYY-MM-DD'),coalesce(to_char(movement.end_date,'YYYY-MM-DD'),'')
        FROM (
            SELECT tr.resident_id,
                coalesce(next_transfer.source_apartment,r_tr.apartment_code) AS apartment_code,
                tr.record_type AS kind,tr.start_date,tr.end_date
            FROM temporary_residency_records tr
            JOIN residents r_tr ON r_tr.id=tr.resident_id
            LEFT JOIN LATERAL (
                SELECT source_apartment FROM resident_household_transfers t
                WHERE t.resident_id=tr.resident_id AND t.transfer_date >= $2::date
                ORDER BY t.transfer_date,t.id LIMIT 1
            ) next_transfer ON true
            WHERE tr.start_date < $2::date AND tr.end_date >= $1::date
              AND NOT EXISTS (
                  SELECT 1 FROM resident_lifecycle_events dep
                  WHERE dep.resident_id=tr.resident_id
                    AND dep.event_type IN ('MOVE_OUT','DEATH')
                    AND dep.event_date < $1::date
              )
            UNION ALL
            SELECT resident_id,apartment_code,event_type,event_date,NULL::date
            FROM resident_lifecycle_events WHERE event_date >= $1::date AND event_date < $2::date
            UNION ALL
            SELECT resident_id,target_apartment,'SPLIT',transfer_date,NULL::date
            FROM resident_household_transfers WHERE transfer_date >= $1::date AND transfer_date < $2::date
        ) movement
        JOIN residents r ON r.id=movement.resident_id
        JOIN households h ON h.apartment_code=movement.apartment_code
        WHERE h.move_in_date < $2::date
          AND (h.status='ACTIVE' OR h.move_out_date >= $1::date)
        ORDER BY movement.start_date,movement.apartment_code,r.id,movement.kind
    )sql",
                                 bounds);
    for (const auto& row : changes) {
        report.changes.push_back({row[0].as<std::uint64_t>(), row[1].as<std::string>(),
                                  row[2].as<std::string>(), row[3].as<std::string>(),
                                  row[4].as<std::string>(), row[5].as<std::string>()});
    }
    tx.commit();
    return report;
}

} // namespace it3180
