#pragma once
#include "Economy/Currency.h"
#include "Types.hpp"
#include <optional>

namespace OpenLoco::Vehicles
{
    struct ReplacementRequest
    {
        EntityId head;
        EntityId component; // null replaces the whole picked-up vehicle.
        uint16_t model;
    };
    struct ReplacementQuote
    {
        currency32_t purchase;
        currency32_t credit;
        currency32_t net;
    };
    std::optional<ReplacementQuote> quoteReplacement(const ReplacementRequest& request);
    EntityId replaceVehicle(const ReplacementRequest& request);
}
