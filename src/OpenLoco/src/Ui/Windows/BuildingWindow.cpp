#include "Graphics/ImageIds.h"
#include "Localisation/StringIds.h"
#include "Map/BuildingElement.h"
#include "Map/TileManager.h"
#include "Objects/BuildingObject.h"
#include "Objects/CargoObject.h"
#include "Objects/ObjectManager.h"
#include "Ui.h"
#include "Ui/MobileTheme.h"
#include "Ui/Widgets/ButtonWidget.h"
#include "Ui/Widgets/ImageButtonWidget.h"
#include "Ui/Widgets/PanelWidget.h"
#include "Ui/WindowManager.h"
#include "World/CompanyManager.h"
#include "World/Town.h"
#include "World/TownManager.h"

namespace OpenLoco::Ui::Windows::Building
{
    static World::Pos3 _target;
    static const World::BuildingElement* element()
    {
        for (const auto& entry : World::TileManager::get(_target))
        {
            if (const auto* b = entry.as<World::BuildingElement>(); b && !b->isGhost() && b->baseHeight() == _target.z)
            {
                return b;
            }
        }
        return nullptr;
    }
    static std::optional<TownId> town()
    {
        const auto nearest = TownManager::getClosestTownAndDensity({ _target.x, _target.y });
        return nearest ? std::make_optional(nearest->first) : std::nullopt;
    }
    static constexpr auto widgets = makeWidgets(
        Widgets::Panel(WidgetId("panel"), { 0, 40 }, { 620, 420 }, WindowColour::secondary),
        Widgets::ImageButton(WidgetId("close_button"), { 572, 0 }, { 44, 40 }, WindowColour::primary, ImageIds::close_button, StringIds::tooltip_close_window),
        Widgets::ImageButton(WidgetId("centre"), { 12, 52 }, { 56, 56 }, WindowColour::secondary, ImageIds::centre_viewport, StringIds::move_main_view_to_show_this),
        Widgets::Button(WidgetId("town"), { 80, 400 }, { 220, 44 }, WindowColour::secondary, StringIds::tooltip_town));
    static void prepare(Window& w)
    {
        w.width = std::min<int>(620, Ui::width() - 104);
        w.height = std::min<int>(460, Ui::height() - 160);
        w.widgets[0].right = w.width - 1;
        w.widgets[0].bottom = w.height - 1;
        w.widgets[1].left = w.width - 48;
        w.widgets[1].right = w.width - 5;
        w.widgets[3].top = w.height - 56;
        w.widgets[3].bottom = w.height - 13;
        w.disabledWidgets = town() ? 0 : 1ULL << 3;
    }
    static void draw(Window& w, Gfx::DrawingContext& ctx)
    {
        using namespace MobileTheme;
        const auto* b = element();
        if (!b)
        {
            return;
        }
        const auto* obj = b->getObject();
        panel(ctx, 0, 0, w.width, w.height, obj->name);
        for (size_t i = 1; i < w.widgets.size(); ++i)
        {
            const auto& widget = w.widgets[i];
            button(ctx, widget, false, w.isDisabled(static_cast<WidgetIndex_t>(i)));
            if (i == 1)
            {
                const auto ink = Colours::getShade(Colour::white, 9);
                ctx.drawLine({ widget.midX() - 9, widget.midY() - 9 }, { widget.midX() + 9, widget.midY() + 9 }, ink);
                ctx.drawLine({ widget.midX() - 9, widget.midY() + 9 }, { widget.midX() + 9, widget.midY() - 9 }, ink);
            }
            else if (i != 3)
            {
                sprite(ctx, { widget.midX(), widget.midY() }, widget.image, 36, 36);
            }
            else
            {
                text(ctx, { widget.left + 10, widget.top + 10 }, widget.width() - 20, widget.text);
            }
        }
        const int x = 84, width = w.width - 104;
        int y = 54;
        if (const auto id = town())
        {
            const auto* t = TownManager::get(*id);
            FormatArguments args{};
            args.push(t->name);
            text(ctx, { x, y }, width, StringIds::touch_building_town, args);
            y += 34;
            const auto company = CompanyManager::getControllingId();
            if ((t->companiesWithRating & (1 << enumValue(company))) != 0)
            {
                FormatArguments rating{};
                rating.push<int16_t>(t->companyRatings[enumValue(company)]);
                text(ctx, { x, y }, width, StringIds::touch_building_rating, rating);
            }
            else
            {
                text(ctx, { x, y }, width, StringIds::touch_building_no_rating);
            }
            y += 42;
        }
        if (!b->isConstructed())
        {
            wrappedText(ctx, { x, y }, width, 100, StringIds::touch_building_construction);
            return;
        }
        for (bool accepts : { true, false })
        {
            FormatArguments title{};
            title.push(StringIds::empty);
            text(ctx, { x, y }, width, accepts ? StringIds::mobile_accepts : StringIds::mobile_industry_produces, title, Colour::yellow);
            y += 30;
            bool any = false;
            std::array<uint16_t, 32> amounts{};
            for (int i = 0; i < 2; ++i)
            {
                if (obj->producedCargoType[i] < amounts.size())
                {
                    amounts[obj->producedCargoType[i]] += accepts ? obj->producedCargoQty[i] : obj->producedQuantity[i];
                }
                if (accepts && obj->consumedCargoType[i] < amounts.size())
                {
                    amounts[obj->consumedCargoType[i]] += obj->consumedCargoQty[i];
                }
            }
            for (uint8_t type = 0; type < amounts.size(); ++type)
            {
                const auto qty = amounts[type];
                if (qty == 0)
                {
                    continue;
                }
                const auto* cargo = ObjectManager::get<CargoObject>(type);
                if (!cargo)
                {
                    continue;
                }
                sprite(ctx, { x + 12, y + 12 }, cargo->unitInlineSprite, 24, 24);
                if (accepts && qty < 8)
                {
                    FormatArguments args{};
                    args.push(cargo->name);
                    args.push<uint16_t>(qty);
                    text(ctx, { x + 32, y }, width - 32, StringIds::touch_building_contribution, args);
                }
                else
                {
                    text(ctx, { x + 32, y }, width - 32, cargo->name);
                }
                y += 28;
                any = true;
            }
            if (!any)
            {
                text(ctx, { x + 12, y }, width - 12, StringIds::touch_building_none);
                y += 28;
            }
            y += 10;
        }
    }
    static void mouseUp(Window& w, [[maybe_unused]] WidgetIndex_t index, WidgetId id)
    {
        if (id == WidgetId("close_button"))
        {
            WindowManager::close(&w);
        }
        else if (id == WidgetId("centre"))
        {
            if (auto* main = WindowManager::getMainWindow())
            {
                main->viewportCentreOnTile(_target);
            }
        }
        else if (id == WidgetId("town"))
        {
            if (const auto nearest = town())
            {
                Town::open(enumValue(*nearest));
            }
        }
    }
    static void tick(Window& w)
    {
        if (!element())
        {
            WindowManager::close(&w);
        }
        else
        {
            w.invalidate();
        }
    }
    static const WindowEventList events = { .onMouseUp = mouseUp, .onTick = tick, .prepareDraw = prepare, .draw = draw };
    Window* open(const World::Pos3& pos)
    {
        _target = pos;
        if (!element())
        {
            return nullptr;
        }
        WindowManager::close(WindowType::building);
        if (Ui::isMobileUi())
        {
            WindowManager::closeMobilePagesExcept(WindowType::building);
        }
        auto* w = WindowManager::createWindow(WindowType::building, { 80, 64 }, { 620, 460 }, WindowFlags::transparent | WindowFlags::noBackground, events);
        w->setWidgets(widgets);
        w->initScrollWidgets();
        return w;
    }
}
