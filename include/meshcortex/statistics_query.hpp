#pragma once

#include <cstdint>
#include <optional>
#include <string>

#include "meshcortex/network_store.hpp"

namespace meshcortex
{

class StatisticsQuery
{
public:
    explicit StatisticsQuery(const NetworkStore &store);

    std::optional<std::string> buildDirectResponse(
        const std::string &prompt,
        std::int64_t now) const;
    std::optional<std::string> buildFacts(const std::string &prompt,
                                          std::int64_t now) const;

private:
    const NetworkStore &store_;
};

}
