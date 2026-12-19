#pragma once

#include "GameCommands/GameCommands.h"

namespace OpenLoco::GameCommands
{
    struct VehicleCreateArgs
    {
        static constexpr auto command = GameCommand::vehicleCreate;

        VehicleCreateArgs() = default;
        explicit VehicleCreateArgs(const registers& regs)
            : vehicleId(static_cast<EntityId>(regs.di))
            , vehicleType(regs.dx)
            , replacedComponent(regs.ebp == 0 ? EntityId::null : static_cast<EntityId>(regs.ebp - 1))
        {
        }

        EntityId vehicleId; // Optional id representing where it will attach
        uint16_t vehicleType;
        EntityId replacedComponent = EntityId::null; // Exclude this existing car when validating an upgrade.

        explicit operator registers() const
        {
            registers regs;
            regs.di = enumValue(vehicleId);
            regs.edx = vehicleType;
            regs.ebp = replacedComponent == EntityId::null ? 0 : enumValue(replacedComponent) + 1;
            return regs;
        }
    };

    void createVehicle(registers& regs, const Flags flags);
}
