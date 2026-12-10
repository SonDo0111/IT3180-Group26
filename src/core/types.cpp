#include "core/types.hpp"

#include <cctype>
#include <cmath>
#include <ctime>
#include <iomanip>
#include <sstream>

namespace it3180 {

std::string trimCopy(std::string_view input)
{
    std::size_t first = 0;
    while (first < input.size() && std::isspace(static_cast<unsigned char>(input[first]))) {
        ++first;
    }
    std::size_t last = input.size();
    while (last > first && std::isspace(static_cast<unsigned char>(input[last - 1]))) {
        --last;
    }
    return std::string(input.substr(first, last - first));
}

namespace {

char foldVietnameseCodepoint(std::uint32_t cp)
{
    // ASCII uppercase -> lowercase
    if (cp >= 'A' && cp <= 'Z') {
        return static_cast<char>(cp + ('a' - 'A'));
    }
    if (cp < 128) {
        return static_cast<char>(cp);
    }

    switch (cp) {
        // a / A variants
        case 0x00C0:
        case 0x00C1:
        case 0x00C2:
        case 0x00C3:
        case 0x00E0:
        case 0x00E1:
        case 0x00E2:
        case 0x00E3:
        case 0x0102:
        case 0x0103:
        case 0x1EA0:
        case 0x1EA1:
        case 0x1EA2:
        case 0x1EA3:
        case 0x1EA4:
        case 0x1EA5:
        case 0x1EA6:
        case 0x1EA7:
        case 0x1EA8:
        case 0x1EA9:
        case 0x1EAA:
        case 0x1EAB:
        case 0x1EAC:
        case 0x1EAD:
        case 0x1EAE:
        case 0x1EAF:
        case 0x1EB0:
        case 0x1EB1:
        case 0x1EB2:
        case 0x1EB3:
        case 0x1EB4:
        case 0x1EB5:
        case 0x1EB6:
        case 0x1EB7:
            return 'a';
        // d / D with stroke (đ / Đ)
        case 0x0110:
        case 0x0111:
            return 'd';
        // e / E variants
        case 0x00C8:
        case 0x00C9:
        case 0x00CA:
        case 0x00E8:
        case 0x00E9:
        case 0x00EA:
        case 0x1EB8:
        case 0x1EB9:
        case 0x1EBA:
        case 0x1EBB:
        case 0x1EBC:
        case 0x1EBD:
        case 0x1EBE:
        case 0x1EBF:
        case 0x1EC0:
        case 0x1EC1:
        case 0x1EC2:
        case 0x1EC3:
        case 0x1EC4:
        case 0x1EC5:
        case 0x1EC6:
        case 0x1EC7:
            return 'e';
        // i / I variants
        case 0x00CC:
        case 0x00CD:
        case 0x00EC:
        case 0x00ED:
        case 0x0128:
        case 0x0129:
        case 0x1EC8:
        case 0x1EC9:
        case 0x1ECA:
        case 0x1ECB:
            return 'i';
        // o / O variants
        case 0x00D2:
        case 0x00D3:
        case 0x00D4:
        case 0x00D5:
        case 0x00F2:
        case 0x00F3:
        case 0x00F4:
        case 0x00F5:
        case 0x01A0:
        case 0x01A1:
        case 0x1ECC:
        case 0x1ECD:
        case 0x1ECE:
        case 0x1ECF:
        case 0x1ED0:
        case 0x1ED1:
        case 0x1ED2:
        case 0x1ED3:
        case 0x1ED4:
        case 0x1ED5:
        case 0x1ED6:
        case 0x1ED7:
        case 0x1ED8:
        case 0x1ED9:
        case 0x1EDA:
        case 0x1EDB:
        case 0x1EDC:
        case 0x1EDD:
        case 0x1EDE:
        case 0x1EDF:
        case 0x1EE0:
        case 0x1EE1:
        case 0x1EE2:
        case 0x1EE3:
            return 'o';
        // u / U variants
        case 0x00D9:
        case 0x00DA:
        case 0x00F9:
        case 0x00FA:
        case 0x0168:
        case 0x0169:
        case 0x01AF:
        case 0x01B0:
        case 0x1EE4:
        case 0x1EE5:
        case 0x1EE6:
        case 0x1EE7:
        case 0x1EE8:
        case 0x1EE9:
        case 0x1EEA:
        case 0x1EEB:
        case 0x1EEC:
        case 0x1EED:
        case 0x1EEE:
        case 0x1EEF:
        case 0x1EF0:
        case 0x1EF1:
            return 'u';
        // y / Y variants
        case 0x00DD:
        case 0x00FD:
        case 0x1EF2:
        case 0x1EF3:
        case 0x1EF4:
        case 0x1EF5:
        case 0x1EF6:
        case 0x1EF7:
        case 0x1EF8:
        case 0x1EF9:
            return 'y';
        default:
            return '\0';
    }
}

} // namespace

std::string normalizeVietnameseFold(std::string_view input)
{
    std::string out;
    out.reserve(input.size());

    std::size_t i = 0;
    bool prev_space = true;
    while (i < input.size()) {
        unsigned char c = static_cast<unsigned char>(input[i]);
        std::uint32_t cp = 0;
        if ((c & 0x80U) == 0) {
            cp = c;
            ++i;
        }
        else if ((c & 0xE0U) == 0xC0U && i + 1 < input.size()) {
            cp = ((c & 0x1FU) << 6) | (static_cast<unsigned char>(input[i + 1]) & 0x3FU);
            i += 2;
        }
        else if ((c & 0xF0U) == 0xE0U && i + 2 < input.size()) {
            cp = ((c & 0x0FU) << 12) | ((static_cast<unsigned char>(input[i + 1]) & 0x3FU) << 6) |
                 (static_cast<unsigned char>(input[i + 2]) & 0x3FU);
            i += 3;
        }
        else if ((c & 0xF8U) == 0xF0U && i + 3 < input.size()) {
            cp = ((c & 0x07U) << 18) | ((static_cast<unsigned char>(input[i + 1]) & 0x3FU) << 12) |
                 ((static_cast<unsigned char>(input[i + 2]) & 0x3FU) << 6) |
                 (static_cast<unsigned char>(input[i + 3]) & 0x3FU);
            i += 4;
        }
        else {
            ++i;
            continue;
        }

        // Skip Unicode combining diacritical marks (U+0300..U+036F)
        if (cp >= 0x0300 && cp <= 0x036F) {
            continue;
        }

        char folded = foldVietnameseCodepoint(cp);
        if (folded == '\0') {
            continue;
        }
        if (std::isspace(static_cast<unsigned char>(folded))) {
            if (!prev_space) {
                out.push_back(' ');
                prev_space = true;
            }
        }
        else {
            out.push_back(folded);
            prev_space = false;
        }
    }

    if (!out.empty() && out.back() == ' ') {
        out.pop_back();
    }
    return out;
}

bool isAllDigits(std::string_view input)
{
    if (input.empty()) {
        return false;
    }
    for (char ch : input) {
        if (!std::isdigit(static_cast<unsigned char>(ch))) {
            return false;
        }
    }
    return true;
}

std::optional<double> parseDoubleStrict(std::string_view input)
{
    std::string trimmed = trimCopy(input);
    if (trimmed.empty()) {
        return std::nullopt;
    }
    std::size_t idx = 0;
    try {
        double val = std::stod(trimmed, &idx);
        if (idx != trimmed.size() || !std::isfinite(val)) {
            return std::nullopt;
        }
        return val;
    }
    catch (...) {
        return std::nullopt;
    }
}

// These functions are file-scoped helpers
namespace {

bool isLeapYear(int year) { return (year % 4 == 0 && year % 100 != 0) || (year % 400 == 0); }

int daysInMonth(int year, int month)
{
    switch (month) {
        case 1:
        case 3:
        case 5:
        case 7:
        case 8:
        case 10:
        case 12:
            return 31;
        case 4:
        case 6:
        case 9:
        case 11:
            return 30;
        case 2:
            return isLeapYear(year) ? 29 : 28;
        default:
            return 0;
    }
}

} // namespace

std::optional<YmdDate> parseIsoDate(std::string_view iso_date)
{
    std::string s = trimCopy(iso_date);
    if (s.size() != 10 || s[4] != '-' || s[7] != '-') {
        return std::nullopt;
    }
    std::string_view y_str(s.data(), 4);
    std::string_view m_str(s.data() + 5, 2);
    std::string_view d_str(s.data() + 8, 2);
    if (!isAllDigits(y_str) || !isAllDigits(m_str) || !isAllDigits(d_str)) {
        return std::nullopt;
    }
    int year = std::stoi(std::string(y_str));
    int month = std::stoi(std::string(m_str));
    int day = std::stoi(std::string(d_str));
    if (year < 1900 || year > 2200 || month < 1 || month > 12) {
        return std::nullopt;
    }
    int max_day = daysInMonth(year, month);
    if (day < 1 || day > max_day) {
        return std::nullopt;
    }
    return YmdDate{year, month, day};
}

int calculateAgeYears(const YmdDate& birth_date, const YmdDate& current_date)
{
    int age = current_date.year - birth_date.year;
    if (current_date.month < birth_date.month ||
        (current_date.month == birth_date.month && current_date.day < birth_date.day)) {
        --age;
    }
    return age;
}
YmdDate getCurrentDate(TimePoint now)
{
    using namespace std::chrono;

    // Vietnam local date (UTC+7).
    const auto local_day = floor<days>(now + hours{7});
    const year_month_day date{local_day};

    return YmdDate{
        static_cast<int>(date.year()),
        static_cast<int>(static_cast<unsigned>(date.month())),
        static_cast<int>(static_cast<unsigned>(date.day()))
    };
}


std::string formatTimePoint(TimePoint tp)
{
    std::time_t raw_time = std::chrono::system_clock::to_time_t(tp);
    std::tm tm_val{};
    gmtime_r(&raw_time, &tm_val);
    std::ostringstream oss;
    oss << std::put_time(&tm_val, "%Y-%m-%d %H:%M:%S UTC");
    return oss.str();
}

bool hasPermission(Role role, Permission permission)
{
    if (role == Role::BQT) {
        return true;
    }
    switch (permission) {
        case Permission::ViewHousehold:
        case Permission::ManageFee:
        case Permission::ManagePayment:
        case Permission::ViewReport:
            return true;
        case Permission::ManageHousehold:
        case Permission::ManageResident:
            return false;
    }
    return false;
}

std::string roleToString(Role role)
{
    switch (role) {
        case Role::BQT:
            return "BQT";
        case Role::ThuQuy:
            return "ThuQuy";
    }
    return "Unknown";
}

int errorCodeToHttpStatus(ErrorCode code, int success_status)
{
    switch (code) {
        case ErrorCode::kNone:
            return success_status;
        case ErrorCode::kInvalidInput:
            return 400;
        case ErrorCode::kUnauthorized:
            return 401;
        case ErrorCode::kForbidden:
            return 403;
        case ErrorCode::kNotFound:
            return 404;
        case ErrorCode::kConflict:
            return 409;
        case ErrorCode::kInternalError:
            return 500;
    }
    return 500;
}

} // namespace it3180
