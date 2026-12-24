#pragma once

#include "modules/household/household.hpp"

namespace it3180 {

class IHouseholdTransitionRepository : public IHouseholdRepository {
public:
    virtual std::int64_t outstandingDebt(std::string_view apartment) const = 0;
    virtual void endOccupancy(std::string_view apartment, std::string_view date) = 0;
    virtual void transferResident(std::uint64_t id, std::string_view apartment,
                                  std::string_view relation) = 0;
    virtual void recordTransfer(std::uint64_t id, std::string_view source, std::string_view target,
                                std::string_view date, std::string_view actor) = 0;
};

struct HouseholdSplitInput {
    HouseholdInput new_household;
    std::vector<std::uint64_t> resident_ids;
    std::uint64_t new_head;
    std::optional<std::uint64_t> remaining_head;
};

class HouseholdTransitionService {
public:
    HouseholdTransitionService(ISessionAuthorizer& auth, IHouseholdTransitionRepository& repository)
        : auth_(auth), repository_(repository) {}

    Result moveOut(std::string_view token, std::string_view apartment, std::string_view date,
                   std::string_view reason, std::optional<std::int64_t> confirmed_debt,
                   std::int64_t& debt, TimePoint now = std::chrono::system_clock::now());
    Result split(std::string_view token, std::string_view apartment, HouseholdSplitInput input,
                 TimePoint now = std::chrono::system_clock::now());

private:
    ISessionAuthorizer& auth_;
    IHouseholdTransitionRepository& repository_;
};

} // namespace it3180
