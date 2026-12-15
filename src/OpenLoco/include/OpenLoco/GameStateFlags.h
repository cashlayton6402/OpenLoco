#pragma once
#include <OpenLoco/Core/EnumFlags.hpp>
#include <cstdint>

namespace OpenLoco
{
    enum class GameStateFlags : uint32_t
    {
        none = 0U,
        tileManagerLoaded = (1U << 0),
        unk2 = (1U << 1),
        preferredOwnerName = (1U << 2),
        preferredCompanyName = (1U << 3),
        holdYear = (1U << 4), // Upper 16 bits store the held year, or elapsed-year offset when released.
        heldYearMask = 0xFFFF0000U
    };
    OPENLOCO_ENABLE_ENUM_OPERATORS(GameStateFlags);
}
