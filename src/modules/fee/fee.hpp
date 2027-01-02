#pragma once

#include "core/auth_interface.hpp"

#include <vector>

namespace it3180 {

struct FeeDraft {
    std::string name;
    std::string category;
    std::string cycle;
    std::string calculation;
    std::int64_t unit_price_vnd{};
};

struct FeeItem {
    std::int64_t id{};
    FeeDraft details;
    std::string kind;
    bool active{};
};

struct FeePriceChange {
    std::int64_t old_price{};
    std::int64_t new_price{};
    std::string effective_at;
    std::string changed_by;
};

class IFeeRepository {
public:
    virtual ~IFeeRepository() = default;
    virtual std::vector<FeeItem> list() const = 0;
    virtual bool create(const FeeDraft& draft, std::string_view name_key,
                        std::string_view kind) = 0;
    virtual Result changePrice(std::int64_t id, std::int64_t price, std::string_view actor) = 0;
    virtual bool setActive(std::int64_t id, bool active) = 0;
    virtual std::optional<std::vector<FeePriceChange>> history(std::int64_t id) const = 0;
};

Result validateFeePrice(std::string_view kind, std::int64_t price);

class FeeService {
public:
    FeeService(ISessionAuthorizer& auth, IFeeRepository& repository)
        : auth_(auth), repository_(repository)
    {
    }

    Result list(std::string_view token, std::vector<FeeItem>& items);
    Result create(std::string_view token, FeeDraft draft);
    Result changePrice(std::string_view token, std::int64_t id, std::int64_t price);
    Result setActive(std::string_view token, std::int64_t id, bool active);
    Result history(std::string_view token, std::int64_t id, std::vector<FeePriceChange>& changes);
    Result authorize(std::string_view token);

private:
    ISessionAuthorizer& auth_;
    IFeeRepository& repository_;
};

} // namespace it3180
