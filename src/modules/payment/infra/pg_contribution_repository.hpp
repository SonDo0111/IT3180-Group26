#pragma once

#include "modules/payment/contributions.hpp"

namespace it3180 {

class PgContributionRepository final : public ContributionRepository {
public:
    explicit PgContributionRepository(std::string url) : url_(std::move(url)) {}
    std::vector<ContributionCampaign> list(std::string_view from, std::string_view to) const override;
    std::int64_t create(const ContributionCampaignInput& input, std::string_view actor) override;
    Result setOpen(std::int64_t id, bool open) override;
    Result remove(std::int64_t id) override;
    Result record(std::int64_t campaign, const ContributionRequest& input, std::string_view actor,
                  ContributionReceipt& receipt) override;
    std::optional<ContributionReceipt> findReceipt(std::int64_t id) const override;
    std::optional<std::vector<ContributionReceipt>> receipts(std::int64_t campaign) const override;

private:
    std::string url_;
};

} // namespace it3180
