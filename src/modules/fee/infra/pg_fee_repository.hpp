#pragma once

#include "modules/fee/fee.hpp"

namespace it3180 {

class PgFeeRepository final : public IFeeRepository {
public:
    explicit PgFeeRepository(std::string connection_string)
        : connection_string_(std::move(connection_string)) {}

    std::vector<FeeItem> list() const override;
    bool create(const FeeDraft& draft, std::string_view name_key, std::string_view kind) override;
    Result changePrice(std::int64_t id, std::int64_t price, std::string_view actor) override;
    bool setActive(std::int64_t id, bool active) override;
    std::optional<std::vector<FeePriceChange>> history(std::int64_t id) const override;

private:
    std::string connection_string_;
};

} // namespace it3180
