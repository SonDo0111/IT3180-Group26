#include "modules/fee/infra/pg_fee_repository.hpp"

#include <pqxx/pqxx>

namespace it3180 {

std::vector<FeeItem> PgFeeRepository::list() const
{
    pqxx::connection connection(connection_string_);
    pqxx::read_transaction tx(connection);
    std::vector<FeeItem> items;
    for (const auto& row : tx.exec("SELECT id, name, category, cycle, calculation, unit_price_vnd,"
                                  " kind, active FROM fee_items ORDER BY id")) {
        items.push_back({row[0].as<std::int64_t>(),
            {row[1].as<std::string>(), row[2].as<std::string>(), row[3].as<std::string>(),
             row[4].as<std::string>(), row[5].as<std::int64_t>()}, row[6].as<std::string>(),
             row[7].as<bool>()});
    }
    return items;
}

bool PgFeeRepository::create(const FeeDraft& draft, std::string_view name_key, std::string_view kind)
{
    pqxx::connection connection(connection_string_);
    pqxx::work tx(connection);
    const auto rows = tx.exec("INSERT INTO fee_items(name, name_key, kind, category, cycle,"
                              " calculation, unit_price_vnd) VALUES($1,$2,$3,$4,$5,$6,$7)"
                              " ON CONFLICT DO NOTHING RETURNING id",
        pqxx::params{draft.name, std::string{name_key}, std::string{kind}, draft.category,
                     draft.cycle, draft.calculation, draft.unit_price_vnd});
    tx.commit();
    return !rows.empty();
}

Result PgFeeRepository::changePrice(std::int64_t id, std::int64_t price, std::string_view actor)
{
    pqxx::connection connection(connection_string_);
    pqxx::work tx(connection);
    // Khóa khoản thu đến khi cả đơn giá mới và bản ghi lịch sử đã được lưu.
    const auto rows = tx.exec("SELECT kind, unit_price_vnd FROM fee_items WHERE id=$1 FOR UPDATE",
                               pqxx::params{id});
    if (rows.empty()) {
        return Result::fail("Không tìm thấy khoản thu.", ErrorCode::kNotFound);
    }
    const auto validation = validateFeePrice(rows[0][0].as<std::string>(), price);
    if (!validation.success) {
        return validation;
    }
    const auto old_price = rows[0][1].as<std::int64_t>();
    if (old_price == price) {
        return Result::ok("Đơn giá đã ở mức này.");
    }
    tx.exec("UPDATE fee_items SET unit_price_vnd=$2 WHERE id=$1", pqxx::params{id, price});
    tx.exec("INSERT INTO fee_price_history(fee_id, old_unit_price_vnd, new_unit_price_vnd,"
            " effective_at, changed_by) VALUES($1,$2,$3,clock_timestamp(),$4)",
            pqxx::params{id, old_price, price, std::string{actor}});
    tx.commit();
    return Result::ok("Đã lưu đơn giá mới.");
}

bool PgFeeRepository::setActive(std::int64_t id, bool active)
{
    pqxx::connection connection(connection_string_);
    pqxx::work tx(connection);
    const auto rows = tx.exec("UPDATE fee_items SET active=$2 WHERE id=$1 RETURNING id",
                              pqxx::params{id, active});
    tx.commit();
    return !rows.empty();
}

std::optional<std::vector<FeePriceChange>> PgFeeRepository::history(std::int64_t id) const
{
    pqxx::connection connection(connection_string_);
    pqxx::read_transaction tx(connection);
    if (tx.exec("SELECT id FROM fee_items WHERE id=$1", pqxx::params{id}).empty()) {
        return std::nullopt;
    }
    std::vector<FeePriceChange> changes;
    for (const auto& row : tx.exec("SELECT old_unit_price_vnd, new_unit_price_vnd,"
                                  " to_char(effective_at AT TIME ZONE 'UTC',"
                                  " 'YYYY-MM-DD\"T\"HH24:MI:SS.MS\"Z\"'), changed_by"
                                  " FROM fee_price_history WHERE fee_id=$1 ORDER BY id DESC",
                                  pqxx::params{id})) {
        changes.push_back({row[0].as<std::int64_t>(), row[1].as<std::int64_t>(),
                           row[2].as<std::string>(), row[3].as<std::string>()});
    }
    return changes;
}

} // namespace it3180
