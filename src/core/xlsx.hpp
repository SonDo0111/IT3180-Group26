#pragma once

#include <cstdint>
#include <string>
#include <variant>
#include <vector>

namespace it3180 {

using SpreadsheetCell = std::variant<std::string, std::int64_t>;
using SpreadsheetRow = std::vector<SpreadsheetCell>;

std::string makeSpreadsheet(const std::vector<SpreadsheetRow>& rows);

} // namespace it3180
