#pragma once

#include "core/auth_interface.hpp"

#include <vector>

namespace it3180 {

struct ContributionCampaignInput {
    std::string name;
    std::string start_date;
    std::string end_date;
    std::optional<std::int64_t> suggested_vnd;
    std::string partner;
};

struct ContributionCampaign {
    std::int64_t id{};
    ContributionCampaignInput details;
    bool open{};
    std::int64_t households{};
    std::int64_t total_vnd{};
};

struct ContributionReceipt {
    std::int64_t id{};
    std::int64_t campaign_id{};
    std::string campaign_name;
    std::string apartment;
    std::string head_name;
    std::int64_t amount_vnd{};
    std::string date;
    std::string recorded_by;
};

struct ContributionRequest {
    std::string apartment;
    std::int64_t amount_vnd{};
    std::string request_id;
};

class ContributionRepository {
public:
    virtual ~ContributionRepository() = default;
    virtual std::vector<ContributionCampaign> list(std::string_view from,
                                                   std::string_view to) const = 0;
    virtual std::int64_t create(const ContributionCampaignInput& input, std::string_view actor) = 0;
    virtual Result setOpen(std::int64_t id, bool open) = 0;
    virtual Result remove(std::int64_t id) = 0;
    virtual Result record(std::int64_t campaign, const ContributionRequest& input,
                          std::string_view actor, ContributionReceipt& receipt) = 0;
    virtual std::optional<ContributionReceipt> findReceipt(std::int64_t id) const = 0;
    virtual std::optional<std::vector<ContributionReceipt>>
    receipts(std::int64_t campaign) const = 0;
};

class ContributionService {
public:
    ContributionService(ISessionAuthorizer& auth, ContributionRepository& repository)
        : auth_(auth), repository_(repository)
    {
    }
    Result list(std::string_view token, std::string_view from, std::string_view to,
                std::vector<ContributionCampaign>& campaigns) const;
    Result create(std::string_view token, ContributionCampaignInput input, std::int64_t& id);
    Result setOpen(std::string_view token, std::int64_t id, bool open);
    Result remove(std::string_view token, std::int64_t id);
    Result record(std::string_view token, std::int64_t campaign, ContributionRequest input,
                  ContributionReceipt& receipt);
    Result findReceipt(std::string_view token, std::int64_t id, ContributionReceipt& receipt) const;
    Result receipts(std::string_view token, std::int64_t campaign,
                    std::vector<ContributionReceipt>& rows) const;
    Result authorizeCampaignAccess(std::string_view token, bool require_bqt = false) const;
    Result authorizeCollectionAccess(std::string_view token) const;

private:
    Result access(std::string_view token, Permission permission) const;
    ISessionAuthorizer& auth_;
    ContributionRepository& repository_;
};

} // namespace it3180
