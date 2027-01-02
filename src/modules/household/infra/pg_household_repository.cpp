#include "modules/household/infra/pg_household_repository.hpp"

#include <stdexcept>

namespace it3180 {
namespace {

constexpr auto kHousehold = "apartment_code,floor,area_m2,head_name,phone_number,"
                            "to_char(move_in_date,'YYYY-MM-DD'),status,credit_balance_vnd,"
                            "coalesce(to_char(move_out_date,'YYYY-MM-DD'),'')";
constexpr auto kResident = "r.id,r.apartment_code,r.full_name,to_char(r.birth_date,'YYYY-MM-DD'),"
                           "r.gender,r.relation_to_head,coalesce(r.cccd,''),r.status";
constexpr auto kTemporary =
    "SELECT t.id,t.resident_id,t.apartment_code,t.record_type,"
    "to_char(t.start_date,'YYYY-MM-DD'),to_char(t.end_date,'YYYY-MM-DD'),t.reason,"
    "coalesce(t.permanent_address,''),coalesce(t.destination_address,''),t.recorded_by"
    " FROM temporary_residency_records t";

const char* residentStatus(ResidentStatus status)
{
    switch (status) {
        case ResidentStatus::kResiding:
            return "RESIDING";
        case ResidentStatus::kMovedOut:
            return "MOVED_OUT";
        case ResidentStatus::kDeceased:
            return "DECEASED";
    }
    throw std::logic_error("Unknown resident status");
}

ResidentStatus readStatus(std::string_view status)
{
    if (status == "MOVED_OUT")
        return ResidentStatus::kMovedOut;
    if (status == "DECEASED")
        return ResidentStatus::kDeceased;
    return ResidentStatus::kResiding;
}

const char* eventType(ResidentLifecycleEventType type)
{
    switch (type) {
        case ResidentLifecycleEventType::kBirth:
            return "BIRTH";
        case ResidentLifecycleEventType::kMoveOut:
            return "MOVE_OUT";
        case ResidentLifecycleEventType::kDeath:
            return "DEATH";
    }
    throw std::logic_error("Unknown resident event");
}

ResidentLifecycleEventType readEventType(std::string_view type)
{
    if (type == "MOVE_OUT")
        return ResidentLifecycleEventType::kMoveOut;
    if (type == "DEATH")
        return ResidentLifecycleEventType::kDeath;
    return ResidentLifecycleEventType::kBirth;
}

Household readHousehold(const pqxx::row& row)
{
    return {row[0].as<std::string>(),
            row[1].as<int>(),
            row[2].as<double>(),
            row[3].as<std::string>(),
            row[4].as<std::string>(),
            row[5].as<std::string>(),
            row[6].as<std::string>() == "ACTIVE" ? HouseholdStatus::kActive
                                                 : HouseholdStatus::kMovedOut,
            {},
            row[7].as<std::int64_t>(),
            row[8].as<std::string>()};
}

Resident readResident(const pqxx::row& row)
{
    return {row[0].as<std::uint64_t>(), row[1].as<std::string>(),
            row[2].as<std::string>(),   row[3].as<std::string>(),
            row[4].as<std::string>(),   row[5].as<std::string>(),
            row[6].as<std::string>(),   readStatus(row[7].as<std::string>())};
}

TemporaryResidencyRecord readTemporary(const pqxx::row& row)
{
    return {row[0].as<std::uint64_t>(),
            row[1].as<std::uint64_t>(),
            row[2].as<std::string>(),
            row[3].as<std::string>() == "TEMPORARY_STAY"
                ? TemporaryResidencyType::kTemporaryStay
                : TemporaryResidencyType::kTemporaryAbsence,
            row[4].as<std::string>(),
            row[5].as<std::string>(),
            row[6].as<std::string>(),
            row[7].as<std::string>(),
            row[8].as<std::string>(),
            TemporaryResidencyStatus::kActive,
            row[9].as<std::string>()};
}

template <typename T, typename Convert>
std::vector<T> readRows(const pqxx::result& rows, Convert convert)
{
    std::vector<T> output;
    output.reserve(rows.size());
    for (const auto& row : rows) {
        output.push_back(convert(row));
    }
    return output;
}

} // namespace

PgHouseholdRepository::PgHouseholdRepository(const std::string& database_url, bool writing)
    : connection_(database_url), transaction_(connection_), writing_(writing)
{
    if (!writing_) {
        transaction_.exec("SET TRANSACTION ISOLATION LEVEL REPEATABLE READ, READ ONLY");
    }
    transaction_.exec("SET LOCAL TIME ZONE 'Asia/Ho_Chi_Minh'");
}

void PgHouseholdRepository::commit() { transaction_.commit(); }

std::int64_t PgHouseholdRepository::outstandingDebt(std::string_view apartment) const
{
    return transaction_
        .exec("SELECT coalesce(sum(outstanding_vnd),0) FROM invoice_balances "
              "WHERE apartment_code=$1",
              pqxx::params{std::string{apartment}})[0][0]
        .as<std::int64_t>();
}

void PgHouseholdRepository::endOccupancy(std::string_view apartment, std::string_view date)
{
    transaction_.exec("UPDATE households SET status='MOVED_OUT',move_out_date=$2::date,"
                      "updated_at=clock_timestamp() WHERE apartment_code=$1",
                      pqxx::params{std::string{apartment}, std::string{date}});
}

void PgHouseholdRepository::transferResident(std::uint64_t id, std::string_view apartment,
                                             std::string_view relation)
{
    transaction_.exec("UPDATE residents SET apartment_code=$2,relation_to_head=$3,"
                      "updated_at=clock_timestamp() WHERE id=$1",
                      pqxx::params{id, std::string{apartment}, std::string{relation}});
}

void PgHouseholdRepository::recordTransfer(std::uint64_t id, std::string_view source,
                                           std::string_view target, std::string_view date,
                                           std::string_view actor)
{
    transaction_.exec("INSERT INTO resident_household_transfers"
                      "(resident_id,source_apartment,target_apartment,transfer_date,recorded_by)"
                      " VALUES($1,$2,$3,$4::date,$5)",
                      pqxx::params{id, std::string{source}, std::string{target}, std::string{date},
                                   std::string{actor}});
}

bool PgHouseholdRepository::existsHousehold(std::string_view apartment) const
{
    const auto sql = std::string{"SELECT 1 FROM households WHERE apartment_code=$1"} +
                     (writing_ ? " FOR UPDATE" : "");
    return !transaction_.exec(sql, pqxx::params{std::string{apartment}}).empty();
}

void PgHouseholdRepository::saveHousehold(const Household& h)
{
    transaction_.exec(
        "INSERT INTO households(apartment_code,floor,area_m2,head_name,phone_number,move_in_date)"
        " VALUES($1,$2,$3,$4,$5,$6::date)",
        pqxx::params{h.apartment_code, h.floor, h.area_m2, h.head_name, h.phone_number,
                     h.move_in_date});
}

bool PgHouseholdRepository::updateHousehold(const Household& h)
{
    return !transaction_
                .exec("UPDATE households SET floor=$2,area_m2=$3,head_name=$4,phone_number=$5,"
                      "move_in_date=$6::date,status=$7,updated_at=clock_timestamp() WHERE "
                      "apartment_code=$1 RETURNING apartment_code",
                      pqxx::params{h.apartment_code, h.floor, h.area_m2, h.head_name,
                                   h.phone_number, h.move_in_date,
                                   h.status == HouseholdStatus::kActive ? "ACTIVE" : "MOVED_OUT"})
                .empty();
}

std::optional<Household>
PgHouseholdRepository::findHouseholdByCode(std::string_view apartment) const
{
    const auto rows = transaction_.exec(std::string{"SELECT "} + kHousehold +
                                            " FROM households WHERE apartment_code=$1" +
                                            (writing_ ? " FOR UPDATE" : ""),
                                        pqxx::params{std::string{apartment}});
    if (rows.empty())
        return std::nullopt;
    auto household = readHousehold(rows[0]);
    household.residents = findResidentsByApartment(apartment);
    return household;
}

std::vector<Household> PgHouseholdRepository::findAllHouseholds() const
{
    return readRows<Household>(transaction_.exec(std::string{"SELECT "} + kHousehold +
                                                 " FROM households ORDER BY apartment_code"),
                               readHousehold);
}

std::vector<Household>
PgHouseholdRepository::searchHouseholds(std::string_view keyword,
                                        std::optional<HouseholdStatus> status) const
{
    const auto trimmed = trimCopy(keyword);
    const auto folded = normalizeVietnameseFold(trimmed);
    if (!trimmed.empty() && folded.empty()) {
        return {};
    }
    const auto status_text =
        !status ? "" : (*status == HouseholdStatus::kActive ? "ACTIVE" : "MOVED_OUT");
    // Dùng unaccent theo ADR-08. strpos giữ nguyên ý nghĩa của ký tự % và _ trong từ khóa.
    return readRows<Household>(
        transaction_.exec(std::string{"SELECT "} + kHousehold +
                              " FROM households CROSS JOIN (SELECT lower(unaccent($1::text)) AS "
                              "keyword) AS search"
                              " WHERE ($2::text = '' OR status = $2)"
                              " AND (keyword = '' OR strpos(lower(apartment_code), keyword) > 0"
                              " OR strpos(regexp_replace(btrim(lower(unaccent(head_name))), "
                              "'\\s+', ' ', 'g'), keyword) > 0)"
                              " ORDER BY apartment_code",
                          pqxx::params{folded, status_text}),
        readHousehold);
}

void PgHouseholdRepository::appendChangeLog(const HouseholdChangeLog& log)
{
    const auto epoch = std::chrono::duration<double>(log.changed_at.time_since_epoch()).count();
    transaction_.exec(
        "INSERT INTO household_change_logs(apartment_code,changed_by_account_id,old_area_m2,"
        "new_area_m2,summary,changed_at) VALUES($1,(SELECT id FROM accounts WHERE "
        "LOWER(username)=LOWER($2)),"
        "$3,$4,$5,to_timestamp($6::float8))",
        pqxx::params{log.apartment_code, log.changed_by, log.old_area_m2, log.new_area_m2,
                     log.summary, epoch});
}

std::vector<HouseholdChangeLog>
PgHouseholdRepository::findChangeLogsByApartment(std::string_view apartment) const
{
    const auto rows = transaction_.exec(
        "SELECT h.apartment_code,extract(epoch FROM h.changed_at)::float8,"
        "coalesce(a.username,''),h.summary,h.old_area_m2,h.new_area_m2 FROM household_change_logs h"
        " LEFT JOIN accounts a ON a.id=h.changed_by_account_id WHERE h.apartment_code=$1 ORDER BY "
        "h.id DESC",
        pqxx::params{std::string{apartment}});
    return readRows<HouseholdChangeLog>(rows, [](const auto& row) {
        const auto time = std::chrono::duration_cast<TimePoint::duration>(
            std::chrono::duration<double>{row[1].template as<double>()});
        return HouseholdChangeLog{
            row[0].template as<std::string>(), TimePoint{time},
            row[2].template as<std::string>(), row[3].template as<std::string>(),
            row[4].template as<double>(),      row[5].template as<double>()};
    });
}

std::string PgHouseholdRepository::saveFeeNotice(FeeNoticeSnapshot)
{
    // Thông báo thực tế phải được lập bởi Payment để giữ đủ dòng khoản thu và số dư kỳ trước.
    throw std::logic_error("Fee notices are issued through InvoiceService");
}

std::vector<FeeNoticeSnapshot>
PgHouseholdRepository::findFeeNoticesByApartment(std::string_view apartment) const
{
    const auto rows = transaction_.exec(
        "SELECT i.id::text,i.apartment_code,to_char(i.period_start,'YYYY-MM'),"
        "i.area_m2_at_issue,coalesce(sum(l.unit_price_vnd) FILTER (WHERE "
        "l.calculation='AREA'),0),i.total_vnd"
        " FROM invoices i JOIN invoice_lines l ON l.invoice_id=i.id WHERE i.apartment_code=$1"
        " GROUP BY i.id ORDER BY i.period_start DESC",
        pqxx::params{std::string{apartment}});
    return readRows<FeeNoticeSnapshot>(rows, [](const pqxx::row& row) {
        return FeeNoticeSnapshot{row[0].as<std::string>(), row[1].as<std::string>(),
                                 row[2].as<std::string>(), row[3].as<double>(),
                                 row[4].as<double>(),      row[5].as<double>()};
    });
}

bool PgHouseholdRepository::existsCccd(std::string_view cccd,
                                       std::optional<std::uint64_t> except) const
{
    return !transaction_
                .exec("SELECT 1 FROM residents WHERE cccd=$1 AND id<>$2",
                      pqxx::params{std::string{cccd}, except.value_or(0)})
                .empty();
}

std::uint64_t PgHouseholdRepository::addResident(std::string_view apartment, Resident r)
{
    return transaction_
        .exec("INSERT INTO residents(apartment_code,full_name,birth_date,gender,"
              "relation_to_head,cccd,status) VALUES($1,$2,$3::date,$4,$5,NULLIF($6,''),$7) "
              "RETURNING id",
              pqxx::params{std::string{apartment}, r.full_name, r.birth_date, r.gender,
                           r.relation_to_head, r.cccd, residentStatus(r.status)})[0][0]
        .as<std::uint64_t>();
}

bool PgHouseholdRepository::updateResident(const Resident& r)
{
    return !transaction_
                .exec("UPDATE residents SET full_name=$2,birth_date=$3::date,gender=$4,"
                      "relation_to_head=$5,cccd=NULLIF($6,''),status=$7,updated_at=clock_timestamp("
                      ") WHERE id=$1 RETURNING id",
                      pqxx::params{r.resident_id, r.full_name, r.birth_date, r.gender,
                                   r.relation_to_head, r.cccd, residentStatus(r.status)})
                .empty();
}

bool PgHouseholdRepository::removeResident(std::uint64_t id)
{
    return !transaction_.exec("DELETE FROM residents WHERE id=$1 RETURNING id", pqxx::params{id})
                .empty();
}

std::optional<Resident> PgHouseholdRepository::findResidentById(std::uint64_t id) const
{
    // Khóa hộ trước mọi biến động, cùng thứ tự với lập phí và cập nhật số dư.
    if (writing_) {
        transaction_.exec(
            "SELECT h.apartment_code FROM households h JOIN residents r USING(apartment_code)"
            " WHERE r.id=$1 FOR UPDATE OF h",
            pqxx::params{id});
    }
    const auto rows = transaction_.exec(
        std::string{"SELECT "} + kResident + " FROM residents r WHERE r.id=$1", pqxx::params{id});
    return rows.empty() ? std::nullopt : std::optional{readResident(rows[0])};
}

std::vector<Resident>
PgHouseholdRepository::findResidentsByApartment(std::string_view apartment) const
{
    return readRows<Resident>(
        transaction_.exec(std::string{"SELECT "} + kResident +
                              " FROM residents r WHERE r.apartment_code=$1 ORDER BY r.id",
                          pqxx::params{std::string{apartment}}),
        readResident);
}

std::uint64_t PgHouseholdRepository::addTemporaryResidency(TemporaryResidencyRecord r)
{
    return transaction_
        .exec("INSERT INTO temporary_residency_records(resident_id,record_type,start_date,"
              "end_date,reason,permanent_address,destination_address,recorded_by) "
              "VALUES($1,$2,$3::date,$4::date,"
              "$5,NULLIF($6,''),NULLIF($7,''),$8) RETURNING id",
              pqxx::params{r.resident_id,
                           r.type == TemporaryResidencyType::kTemporaryStay ? "TEMPORARY_STAY"
                                                                            : "TEMPORARY_ABSENCE",
                           r.start_date, r.end_date, r.reason, r.permanent_address,
                           r.destination_address, r.recorded_by})[0][0]
        .as<std::uint64_t>();
}

std::vector<TemporaryResidencyRecord>
PgHouseholdRepository::findTemporaryResidenciesByResident(std::uint64_t id) const
{
    return readRows<TemporaryResidencyRecord>(
        transaction_.exec(std::string{kTemporary} +
                              " WHERE t.resident_id=$1 ORDER BY t.start_date DESC,t.id DESC",
                          pqxx::params{id}),
        readTemporary);
}

std::vector<TemporaryResidencyRecord> PgHouseholdRepository::findAllTemporaryResidencies() const
{
    return readRows<TemporaryResidencyRecord>(
        transaction_.exec(std::string{kTemporary} + " ORDER BY t.start_date DESC,t.id DESC"),
        readTemporary);
}

std::uint64_t PgHouseholdRepository::addResidentLifecycleEvent(ResidentLifecycleEventRecord ev)
{
    return transaction_
        .exec("INSERT INTO resident_lifecycle_events(resident_id,apartment_code,event_type,"
              "event_date,destination_address,note,recorded_by) "
              "VALUES($1,$2,$3,$4::date,NULLIF($5,''),"
              "NULLIF($6,''),$7) RETURNING id",
              pqxx::params{ev.resident_id, ev.apartment_code, eventType(ev.event_type),
                           ev.event_date, ev.destination_address, ev.note, ev.recorded_by})[0][0]
        .as<std::uint64_t>();
}

std::vector<ResidentLifecycleEventRecord>
PgHouseholdRepository::findResidentLifecycleEventsByResident(std::uint64_t id) const
{
    return readRows<ResidentLifecycleEventRecord>(
        transaction_.exec(
            "SELECT id,resident_id,apartment_code,"
            "event_type,to_char(event_date,'YYYY-MM-DD'),coalesce(destination_address,''),coalesce("
            "note,''),recorded_by"
            " FROM resident_lifecycle_events WHERE resident_id=$1 ORDER BY event_date DESC,id DESC",
            pqxx::params{id}),
        [](const pqxx::row& row) {
            return ResidentLifecycleEventRecord{
                row[0].as<std::uint64_t>(), row[1].as<std::uint64_t>(),
                row[2].as<std::string>(),   readEventType(row[3].as<std::string>()),
                row[4].as<std::string>(),   row[5].as<std::string>(),
                row[6].as<std::string>(),   row[7].as<std::string>()};
        });
}

} // namespace it3180
