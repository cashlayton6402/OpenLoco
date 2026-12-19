#include "Vehicles/VehicleReplacement.h"
#include "Economy/Expenditures.h"
#include "Entities/EntityManager.h"
#include "GameCommands/Vehicles/CreateVehicle.h"
#include "GameCommands/Vehicles/VehicleChangeRunningMode.h"
#include "GameCommands/Vehicles/VehicleOrderInsert.h"
#include "GameCommands/Vehicles/VehicleRearrange.h"
#include "GameCommands/Vehicles/VehicleSell.h"
#include "Localisation/StringIds.h"
#include "Objects/ObjectManager.h"
#include "Objects/VehicleObject.h"
#include "Vehicles/OrderManager.h"
#include "Vehicles/Orders.h"
#include "Vehicles/Vehicle.h"
#include "Vehicles/Vehicle1.h"
#include "Vehicles/VehicleBogie.h"
#include "Vehicles/VehicleHead.h"
#include "World/CompanyManager.h"
#include <algorithm>
#include <vector>

namespace OpenLoco::Vehicles
{
    std::optional<ReplacementQuote> quoteReplacement(const ReplacementRequest& request)
    {
        GameCommands::setErrorText(StringIds::incompatible_vehicle);
        auto* head = EntityManager::get<VehicleHead>(request.head);
        if (request.model >= ObjectManager::getMaxObjects(ObjectType::vehicle))
        {
            return std::nullopt;
        }
        const auto* object = ObjectManager::get<VehicleObject>(request.model);
        if (!head || !object || head->owner != CompanyManager::getControllingId() || object->type != head->vehicleType)
        {
            return std::nullopt;
        }
        if (request.component == EntityId::null && head->isPlaced())
        {
            GameCommands::setErrorText(StringIds::touch_replace_pickup);
            return std::nullopt;
        }
        if (request.component != EntityId::null)
        {
            const auto* part = EntityManager::get<VehicleBogie>(request.component);
            if (!part || part->head != request.head || (head->mode != TransportMode::rail && head->mode != TransportMode::road))
            {
                return std::nullopt;
            }
            const auto cars = Vehicle(*head).cars;
            if (std::none_of(cars.begin(), cars.end(), [&](const auto& car) { return car.front->id == request.component; }))
            {
                return std::nullopt;
            }
        }
        else if (OrderManager::orderTableLength() + head->sizeOfOrderTable > Limits::kMaxOrders)
        {
            GameCommands::setErrorText(StringIds::no_space_for_more_vehicle_orders);
            return std::nullopt;
        }
        GameCommands::VehicleCreateArgs buy{};
        buy.vehicleId = request.component == EntityId::null ? EntityId::null : request.head;
        buy.vehicleType = request.model;
        buy.replacedComponent = request.component;
        const auto price = GameCommands::doCommand(buy, GameCommands::Flags::noPayment | GameCommands::Flags::noErrorWindow);
        if (price == GameCommands::kFailure)
        {
            return std::nullopt;
        }
        GameCommands::VehicleSellArgs sell{};
        sell.car = request.component == EntityId::null ? request.head : request.component;
        const auto resale = GameCommands::doCommand(sell, GameCommands::Flags::noPayment | GameCommands::Flags::noErrorWindow);
        if (resale == GameCommands::kFailure)
        {
            return std::nullopt;
        }
        const ReplacementQuote quote{ static_cast<currency32_t>(price), -static_cast<currency32_t>(resale), static_cast<currency32_t>(price + resale) };
        if (!CompanyManager::ensureCompanyFunding(head->owner, quote.net))
        {
            return std::nullopt;
        }
        return quote;
    }

    EntityId replaceVehicle(const ReplacementRequest& request)
    {
        const auto quote = quoteReplacement(request);
        if (!quote)
        {
            return EntityId::null;
        }
        auto* head = EntityManager::get<VehicleHead>(request.head);
        const auto owner = head->owner;
        std::vector<uint64_t> orders;
        if (request.component == EntityId::null)
        {
            for (const auto& order : OrderRingView(head->orderTableOffset))
            {
                orders.push_back(order.getRaw());
            }
        }
        std::vector<EntityId> previousCars;
        for (const auto& car : Vehicle(*head).cars)
        {
            previousCars.push_back(car.front->id);
        }
        GameCommands::VehicleCreateArgs buy{};
        buy.vehicleId = request.component == EntityId::null ? EntityId::null : request.head;
        buy.vehicleType = request.model;
        buy.replacedComponent = request.component;
        if (GameCommands::doCommand(buy, GameCommands::Flags::apply | GameCommands::Flags::noPayment) == GameCommands::kFailure)
        {
            return EntityId::null;
        }
        const auto replacementHead = request.component == EntityId::null ? GameCommands::getLegacyReturnState().lastCreatedVehicleId : request.head;
        auto* replacement = EntityManager::get<VehicleHead>(replacementHead);
        EntityId newPart = EntityId::null;
        for (const auto& car : Vehicle(*replacement).cars)
        {
            if (std::find(previousCars.begin(), previousCars.end(), car.front->id) == previousCars.end())
            {
                newPart = car.front->id;
            }
        }
        const auto rollback = [&] {
            GameCommands::VehicleSellArgs undo{};
            undo.car = request.component == EntityId::null ? replacementHead : newPart;
            if (undo.car != EntityId::null)
            {
                GameCommands::doCommand(undo, GameCommands::Flags::apply | GameCommands::Flags::noPayment | GameCommands::Flags::noErrorWindow);
            }
            return EntityId::null;
        };
        if (request.component != EntityId::null)
        {
            if (newPart == EntityId::null)
            {
                return rollback();
            }
            GameCommands::VehicleRearrangeArgs move{};
            move.source = newPart;
            move.dest = request.component;
            if (GameCommands::doCommand(move, GameCommands::Flags::apply) == GameCommands::kFailure)
            {
                return rollback();
            }
        }
        else
        {
            for (const auto raw : orders)
            {
                GameCommands::VehicleOrderInsertArgs add{};
                add.head = replacementHead;
                add.orderOffset = replacement->sizeOfOrderTable - 1;
                add.rawOrder = raw;
                if (GameCommands::doCommand(add, GameCommands::Flags::apply) == GameCommands::kFailure)
                {
                    return rollback();
                }
            }
            replacement->currentOrder = head->currentOrder;
            if ((Vehicle(*head).veh1->var_48 & Flags48::expressMode) != Flags48::none)
            {
                GameCommands::VehicleChangeRunningModeArgs mode{};
                mode.head = replacementHead;
                mode.mode = GameCommands::VehicleChangeRunningModeArgs::Mode::toggleLocalExpress;
                if (GameCommands::doCommand(mode, GameCommands::Flags::apply) == GameCommands::kFailure)
                {
                    return rollback();
                }
            }
        }
        // Retire the old unit only after its replacement and route are ready.
        GameCommands::VehicleSellArgs sell{};
        sell.car = request.component == EntityId::null ? request.head : request.component;
        if (GameCommands::doCommand(sell, GameCommands::Flags::apply | GameCommands::Flags::noPayment) == GameCommands::kFailure)
        {
            return rollback();
        }
        // Settle only after the new unit and route are ready, so rollback never
        // charges the player a purchase/resale loss for a failed replacement.
        CompanyManager::applyPaymentToCompany(owner, quote->purchase, ExpenditureType::VehiclePurchases);
        CompanyManager::applyPaymentToCompany(owner, -quote->credit, ExpenditureType::VehicleDisposals);
        return replacementHead;
    }
}
