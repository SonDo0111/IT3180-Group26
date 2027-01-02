#include "modules/payment/infra/pg_contribution_repository.hpp"

#include <pqxx/pqxx>

namespace it3180 {
namespace {

constexpr auto kOpen = "(c.state='REOPENED' OR (c.state='AUTO' AND "
                       "(clock_timestamp() AT TIME ZONE 'Asia/Ho_Chi_Minh')::date BETWEEN "
                       "c.start_date AND c.end_date))";
constexpr auto kReceipt =
    "SELECT r.id,r.campaign_id,c.name,r.apartment_code,r.head_name,r.amount_vnd,"
    "to_char(r.recorded_at AT TIME ZONE 'Asia/Ho_Chi_Minh','YYYY-MM-DD'),r.recorded_by "
    "FROM contribution_receipts r JOIN contribution_campaigns c ON c.id=r.campaign_id";

ContributionReceipt readReceipt(const pqxx::row& row)
{
    return {row[0].as<std::int64_t>(), row[1].as<std::int64_t>(), row[2].as<std::string>(),
            row[3].as<std::string>(),  row[4].as<std::string>(),  row[5].as<std::int64_t>(),
            row[6].as<std::string>(),  row[7].as<std::string>()};
}

Result missingCampaign()
{
    return Result::fail("Không tìm thấy đợt đóng góp.", ErrorCode::kNotFound);
}

} // namespace

std::vector<ContributionCampaign> PgContributionRepository::list(std::string_view from,
                                                                 std::string_view to) const
{
    pqxx::connection connection(url_);
    pqxx::read_transaction tx(connection);
    const auto rows = tx.exec(
        std::string{"SELECT c.id,c.name,to_char(c.start_date,'YYYY-MM-DD'),"
                    "to_char(c.end_date,'YYYY-MM-DD'),c.suggested_vnd,c.partner,"} +
            kOpen +
            ","
            "count(DISTINCT r.apartment_code),coalesce(sum(r.amount_vnd),0) "
            "FROM contribution_campaigns c LEFT JOIN contribution_receipts r ON r.campaign_id=c.id "
            "WHERE (nullif($1,'') IS NULL OR c.end_date >= nullif($1,'')::date) "
            "AND (nullif($2,'') IS NULL OR c.start_date <= nullif($2,'')::date) "
            "GROUP BY c.id ORDER BY c.start_date DESC,c.id DESC",
        pqxx::params{std::string{from}, std::string{to}});
    std::vector<ContributionCampaign> result;
    for (const auto& row : rows) {
        result.push_back(
            {row[0].as<std::int64_t>(),
             {row[1].as<std::string>(), row[2].as<std::string>(), row[3].as<std::string>(),
              row[4].get<std::int64_t>(), row[5].as<std::string>()},
             row[6].as<bool>(),
             row[7].as<std::int64_t>(),
             row[8].as<std::int64_t>()});
    }
    tx.commit();
    return result;
}

std::int64_t PgContributionRepository::create(const ContributionCampaignInput& input,
                                              std::string_view actor)
{
    pqxx::connection connection(url_);
    pqxx::work tx(connection);
    tx.exec("LOCK TABLE contribution_campaigns IN SHARE ROW EXCLUSIVE MODE");
    const auto folded_name = normalizeVietnameseFold(input.name);
    for (const auto& existing :
         tx.exec("SELECT name FROM contribution_campaigns "
                 "WHERE daterange(start_date,end_date,'[]') && daterange($1::date,$2::date,'[]')",
                 pqxx::params{input.start_date, input.end_date})) {
        if (normalizeVietnameseFold(existing[0].as<std::string>()) == folded_name) {
            return 0;
        }
    }
    const auto rows =
        tx.exec("INSERT INTO contribution_campaigns"
                "(name,start_date,end_date,suggested_vnd,partner,created_by) "
                "VALUES($1,$2::date,$3::date,$4::bigint,$5,$6) ON CONFLICT DO NOTHING RETURNING id",
                pqxx::params{input.name, input.start_date, input.end_date, input.suggested_vnd,
                             input.partner, std::string{actor}});
    if (rows.empty())
        return 0;
    const auto id = rows[0][0].as<std::int64_t>();
    tx.commit();
    return id;
}

Result PgContributionRepository::setOpen(std::int64_t id, bool open)
{
    pqxx::connection connection(url_);
    pqxx::work tx(connection);
    const auto updated =
        tx.exec("UPDATE contribution_campaigns SET state=CASE WHEN NOT $2::boolean THEN 'CLOSED' "
                "WHEN (clock_timestamp() AT TIME ZONE 'Asia/Ho_Chi_Minh')::date "
                "BETWEEN start_date AND end_date THEN 'AUTO' "
                "ELSE 'REOPENED' END WHERE id=$1 RETURNING id",
                pqxx::params{id, open});
    if (updated.empty())
        return missingCampaign();
    tx.commit();
    return Result::ok(open ? "Đã mở lại đợt đóng góp." : "Đã đóng đợt.");
}

Result PgContributionRepository::remove(std::int64_t id)
{
    pqxx::connection connection(url_);
    pqxx::work tx(connection);
    if (tx.exec("SELECT id FROM contribution_campaigns WHERE id=$1 FOR UPDATE", pqxx::params{id})
            .empty()) {
        return missingCampaign();
    }
    if (!tx.exec("SELECT FROM contribution_receipts WHERE campaign_id=$1 LIMIT 1", pqxx::params{id})
             .empty()) {
        return Result::fail("Đợt đã có đóng góp. Chỉ có thể đóng đợt.", ErrorCode::kConflict);
    }
    tx.exec("DELETE FROM contribution_campaigns WHERE id=$1", pqxx::params{id});
    tx.commit();
    return Result::ok("Đã xóa đợt đóng góp.");
}

Result PgContributionRepository::record(std::int64_t campaign, const ContributionRequest& input,
                                        std::string_view actor, ContributionReceipt& receipt)
{
    pqxx::connection connection(url_);
    pqxx::work tx(connection);
    const auto entry = tx.exec(std::string{"SELECT "} + kOpen +
                                   " FROM contribution_campaigns c WHERE c.id=$1 FOR UPDATE",
                               pqxx::params{campaign});
    if (entry.empty())
        return missingCampaign();
    auto priorReceipt = [&] {
        return tx.exec(std::string{kReceipt} + " WHERE r.request_id=$1::uuid",
                       pqxx::params{input.request_id});
    };
    auto saved = priorReceipt();
    if (saved.empty()) {
        if (!entry[0][0].as<bool>())
            return Result::fail("Đợt đã đóng.", ErrorCode::kConflict);
        const auto household =
            tx.exec("SELECT head_name FROM households WHERE apartment_code=$1 AND status='ACTIVE'",
                    pqxx::params{input.apartment});
        if (household.empty())
            return Result::fail("Không tìm thấy hộ đang cư trú.", ErrorCode::kNotFound);
        // Mã yêu cầu ngăn ghi trùng nếu trình duyệt gửi lại sau khi mất kết nối.
        tx.exec("INSERT INTO "
                "contribution_receipts(campaign_id,apartment_code,head_name,amount_vnd,recorded_by,"
                "request_id) "
                "VALUES($1,$2,$3,$4,$5,$6::uuid) ON CONFLICT (request_id) DO NOTHING",
                pqxx::params{campaign, input.apartment, household[0][0].as<std::string>(),
                             input.amount_vnd, std::string{actor}, input.request_id});
        saved = priorReceipt();
    }
    auto found = readReceipt(saved[0]);
    if (found.campaign_id != campaign || found.apartment != input.apartment ||
        found.amount_vnd != input.amount_vnd) {
        return Result::fail("Mã yêu cầu đã được dùng cho khoản khác.", ErrorCode::kConflict);
    }
    tx.commit();
    receipt = std::move(found);
    return Result::ok("Đã ghi nhận đóng góp.");
}

std::optional<ContributionReceipt> PgContributionRepository::findReceipt(std::int64_t id) const
{
    pqxx::connection connection(url_);
    pqxx::read_transaction tx(connection);
    const auto rows = tx.exec(std::string{kReceipt} + " WHERE r.id=$1", pqxx::params{id});
    if (rows.empty())
        return std::nullopt;
    return readReceipt(rows[0]);
}

std::optional<std::vector<ContributionReceipt>>
PgContributionRepository::receipts(std::int64_t campaign) const
{
    pqxx::connection connection(url_);
    pqxx::work tx(connection);
    tx.exec("SET TRANSACTION ISOLATION LEVEL REPEATABLE READ, READ ONLY");
    if (tx.exec("SELECT id FROM contribution_campaigns WHERE id=$1", pqxx::params{campaign})
            .empty()) {
        return std::nullopt;
    }
    const auto rows = tx.exec(std::string{kReceipt} + " WHERE c.id=$1 ORDER BY r.recorded_at,r.id",
                              pqxx::params{campaign});
    std::vector<ContributionReceipt> receipts;
    for (const auto& row : rows)
        receipts.push_back(readReceipt(row));
    tx.commit();
    return receipts;
}

} // namespace it3180
