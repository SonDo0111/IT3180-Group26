#pragma once

#include "core/types.hpp"

#include <cstdint>
#include <optional>
#include <pqxx/pqxx>
#include <string>
#include <string_view>

namespace it3180 {

class PgDatabase {
public:
    explicit PgDatabase(std::string_view connection_string);

    pqxx::connection openConnection() const;
    bool ping() const;

private:
    std::string connection_string_{};
};

// Why: TIMESTAMPTZ in PostgreSQL is stored internally as exact integer microseconds (UTC).
std::optional<std::int64_t> timePointToEpochMicro(const std::optional<TimePoint>& tp);
std::optional<TimePoint> epochMicroToTimePoint(const std::optional<std::int64_t>& epoch_micros);

} // namespace it3180
