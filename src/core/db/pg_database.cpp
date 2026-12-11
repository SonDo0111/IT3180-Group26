#include "core/db/pg_database.hpp"

#include "core/types.hpp"

#include <chrono>
#include <cstdint>
#include <exception>
#include <optional>
#include <stdexcept>
#include <string_view>

namespace it3180 {

PgDatabase::PgDatabase(std::string_view connection_string)
    : connection_string_(trimCopy(connection_string))
{
    if (connection_string_.empty()) {
        throw std::invalid_argument("Database connection string must not be empty.");
    }
}

pqxx::connection PgDatabase::openConnection() const { return pqxx::connection{connection_string_}; }

bool PgDatabase::ping() const
{
    try {
        pqxx::connection conn = openConnection();
        pqxx::read_transaction tx{conn};
        (void)tx.exec("SELECT 1");
        return true;
    }
    catch (const std::exception&) {
        return false;
    }
}

std::optional<std::int64_t> timePointToEpochMicro(const std::optional<TimePoint>& tp)
{
    if (!tp.has_value()) {
        return std::nullopt;
    }

    return std::chrono::duration_cast<std::chrono::microseconds>(tp->time_since_epoch()).count();
}

std::optional<TimePoint> epochMicroToTimePoint(const std::optional<std::int64_t>& epoch_micros)
{
    if (!epoch_micros.has_value()) {
        return std::nullopt;
    }

    return TimePoint{std::chrono::microseconds{*epoch_micros}};
}

} // namespace it3180
