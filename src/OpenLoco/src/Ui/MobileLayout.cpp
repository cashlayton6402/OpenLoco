#include "Ui/MobileLayout.h"
#include "Date.h"
#include "Economy/Economy.h"
#include "Entities/EntityManager.h"
#include "GameCommands/Company/ChangeCompanyColour.h"
#include "GameCommands/GameCommands.h"
#include "GameState.h"
#include "Graphics/RenderTarget.h"
#include "Localisation/Formatting.h"
#include "MessageManager.h"
#include "Objects/BridgeObject.h"
#include "Objects/CargoObject.h"
#include "Objects/CompetitorObject.h"
#include "Objects/IndustryObject.h"
#include "Objects/InterfaceSkinObject.h"
#include "Objects/ObjectManager.h"
#include "Objects/RoadObject.h"
#include "Objects/RoadStationObject.h"
#include "Objects/TrackObject.h"
#include "Objects/TrainSignalObject.h"
#include "Objects/TrainStationObject.h"
#include "Objects/TreeObject.h"
#include "Scenario/Scenario.h"
#include "Scenario/ScenarioObjective.h"
#include "Ui.h"
#include "Ui/Dropdown.h"
#include "Ui/MobileTheme.h"
#include "Ui/ScrollView.h"
#include "Ui/ToolManager.h"
#include "Ui/Widgets/ButtonWidget.h"
#include "Ui/Widgets/ImageButtonWidget.h"
#include "Ui/WindowManager.h"
#include "Ui/Windows/Construction/Construction.h"
#include "Vehicles/Vehicle.h"
#include "Vehicles/VehicleDraw.h"
#include "Vehicles/VehicleHead.h"
#include "World/Company.h"
#include "World/CompanyManager.h"
#include "World/IndustryManager.h"
#include "World/Station.h"
#include "World/StationManager.h"
#include <array>
#include <cstring>

namespace OpenLoco::Ui::MobileLayout
{
    static void drawTouchTextButton(Gfx::DrawingContext& ctx, const Widget& widget, const WidgetState& state)
    {
        auto face = widget;
        face.left = face.top = 0;
        face.right = widget.width() - 1;
        face.bottom = widget.height() - 1;
        MobileTheme::button(ctx, face, state.activated, state.disabled);
        MobileTheme::text(ctx, { 6, widget.height() / 2 - 12 }, widget.width() - 12, widget.text, FormatArgumentsView(widget.textArgs));
    }

    static void drawTouchMoveUnit(Gfx::DrawingContext& ctx, const Widget& widget, const WidgetState& state)
    {
        auto face = widget;
        face.left = face.top = 0;
        face.right = widget.width() - 1;
        face.bottom = widget.height() - 1;
        MobileTheme::button(ctx, face, state.activated, state.disabled);
        MobileTheme::verticalArrow(ctx, { widget.width() / 2, widget.height() / 2 }, widget.id == WidgetId("move_unit_up"), state.disabled ? Colour::grey : Colour::yellow);
    }

    static void drawTouchClose(Gfx::DrawingContext& ctx, const Widget& widget, const WidgetState& state)
    {
        auto face = widget;
        face.left = face.top = 0;
        face.right = widget.width() - 1;
        face.bottom = widget.height() - 1;
        MobileTheme::button(ctx, face, state.activated, state.disabled);
        const auto ink = Colours::getShade(Colour::white, 9);
        const int centreX = widget.width() / 2, centreY = widget.height() / 2;
        for (int i = -10; i <= 10; ++i)
        {
            ctx.fillRect(centreX + i - 1, centreY + i - 1, centreX + i + 1, centreY + i + 1, ink, Gfx::RectFlags::none);
            ctx.fillRect(centreX + i - 1, centreY - i - 1, centreX + i + 1, centreY - i + 1, ink, Gfx::RectFlags::none);
        }
    }

    static bool usesScaledTouchLayout(const Window& w)
    {
        return Ui::isTouchInputEnabled() && (w.type == WindowType::cheats || (!Ui::isMobileUi() && (w.type == WindowType::station || w.type == WindowType::industry)));
    }

    void restoreTouchLayout(Window& w)
    {
        if (usesScaledTouchLayout(w) && !w.touchBaseWidgets.empty())
        {
            w.widgets.assign(w.touchBaseWidgets.begin(), w.touchBaseWidgets.end());
            w.width = w.touchBaseSize.width;
            w.height = w.touchBaseSize.height;
        }
    }

    bool drawTouchScaled(Window& w, Gfx::DrawingContext& ctx)
    {
        if (!usesScaledTouchLayout(w) || w.touchBaseWidgets.empty() || !w.eventHandlers->draw)
        {
            return false;
        }
        const auto widgets = w.widgets;
        const auto size = w.size();
        const auto rt = ctx.currentRenderTarget();
        std::vector<uint8_t> pixels(w.touchBaseSize.width * w.touchBaseSize.height);
        const Gfx::RenderTarget sample{ pixels.data(), 0, 0, w.touchBaseSize.width, w.touchBaseSize.height, 0 };
        const auto viewport = w.viewports[0] ? std::make_optional(*w.viewports[0]) : std::nullopt;
        const auto scrollAreas = std::to_array(w.scrollAreas);
        restoreTouchLayout(w);
        for (auto& area : w.scrollAreas)
        {
            area.contentOffsetX /= w.touchRenderScale;
            area.contentOffsetY /= w.touchRenderScale;
            area.contentWidth /= w.touchRenderScale;
            area.contentHeight /= w.touchRenderScale;
        }
        for (size_t i = 0; i < w.widgets.size(); ++i)
        {
            if (w.widgets[i].type == WidgetType::scrollview)
            {
                ScrollView::updateThumbs(w, static_cast<WidgetIndex_t>(i));
            }
        }
        if (viewport)
        {
            for (const auto& widget : w.widgets)
            {
                if (widget.type == WidgetType::viewport)
                {
                    auto& vp = *w.viewports[0];
                    const auto centerX = vp.viewX + vp.viewWidth / 2;
                    const auto centerY = vp.viewY + vp.viewHeight / 2;
                    vp.x = widget.left + 1;
                    vp.y = widget.top + 1;
                    vp.width = widget.width() - 2;
                    vp.height = widget.height() - 2;
                    vp.viewWidth = vp.zoom.applyTo(vp.width);
                    vp.viewHeight = vp.zoom.applyTo(vp.height);
                    vp.viewX = centerX - vp.viewWidth / 2;
                    vp.viewY = centerY - vp.viewHeight / 2;
                }
            }
        }
        ctx.pushRenderTarget(sample);
        ctx.clear(Colours::getShade(w.getColour(WindowColour::secondary).c(), 4));
        w.eventHandlers->draw(w, ctx);
        ctx.popRenderTarget();
        if (viewport)
        {
            *w.viewports[0] = *viewport;
        }
        std::copy(scrollAreas.begin(), scrollAreas.end(), w.scrollAreas);
        w.widgets = widgets;
        w.width = size.width;
        w.height = size.height;
        for (int y = std::max(0, rt.y); y < std::min<int>(w.height, rt.y + rt.height); ++y)
        {
            auto* dest = rt.bits + (y - rt.y) * (rt.width + rt.pitch);
            const int sy = std::min<int>(sample.height - 1, y / w.touchRenderScale);
            for (int x = std::max(0, rt.x); x < std::min<int>(w.width, rt.x + rt.width); ++x)
            {
                dest[x - rt.x] = pixels[sy * sample.width + std::min<int>(sample.width - 1, x / w.touchRenderScale)];
            }
        }
        return true;
    }

    void prepareTouch(Window& w)
    {
        auto put = [&](Widget& widget, int x, int y, int width, int height) {
            widget.left = x;
            widget.right = x + width - 1;
            widget.top = y;
            widget.bottom = y + height - 1;
        };
        if (Ui::isMobileUi() && (w.type == WindowType::station || w.type == WindowType::industry))
        {
            const bool station = w.type == WindowType::station;
            w.width = std::min<int>(680, Ui::width() - 104);
            w.height = std::min<int>(station || w.currentTab == 3 ? 560 : 470, Ui::height() - 160);
            w.x = 80;
            w.y = 64;
            w.flags |= WindowFlags::transparent | WindowFlags::noBackground;
            w.touchRenderScale = station && (w.currentTab == 1 || w.currentTab == 2) ? 3.0f : 1.0f;
            w.touchBaseWidgets.assign(w.widgets.begin(), w.widgets.end());
            w.touchBaseSize = w.size();
            if (station && w.currentTab >= 3)
            {
                w.rowHeight = 64;
            }
            int tabRow = 0, actionRow = 0;
            for (size_t i = 0; i < w.widgets.size(); ++i)
            {
                auto& widget = w.widgets[i];
                if (widget.type == WidgetType::frame || widget.type == WidgetType::label)
                {
                    widget.hidden = true;
                }
                else if (widget.type == WidgetType::panel)
                {
                    put(widget, 64, 40, w.width - 64, w.height - 40);
                    widget.hidden = false;
                    widget.events.draw = nullptr;
                }
                else if (widget.type == WidgetType::caption)
                {
                    put(widget, 72, 0, w.width - 128, 40);
                    widget.events.draw = nullptr;
                }
                else if (widget.tooltip == StringIds::tooltip_close_window)
                {
                    put(widget, w.width - 48, 0, 44, 40);
                    widget.events.draw = nullptr;
                }
                else if (widget.type == WidgetType::tab)
                {
                    widget.hidden = w.isDisabled(static_cast<WidgetIndex_t>(i));
                    if (!widget.hidden)
                    {
                        put(widget, 0, 44 + tabRow++ * 56, 60, 52);
                    }
                    widget.events.draw = nullptr;
                }
                else if (widget.type == WidgetType::viewport)
                {
                    put(widget, 76, 52, w.width - 156, 156);
                    if (auto* vp = w.viewports[0])
                    {
                        vp->x = widget.left + 1;
                        vp->y = widget.top + 1;
                        vp->width = widget.width() - 2;
                        vp->height = widget.height() - 2;
                        vp->viewWidth = vp->zoom.applyTo(vp->width);
                        vp->viewHeight = vp->zoom.applyTo(vp->height);
                        if (!w.savedView.isEmpty())
                        {
                            const auto centre = vp->centre2dCoordinates({ w.savedView.mapX, w.savedView.mapY, w.savedView.surfaceZ });
                            vp->viewX = w.viewportConfigurations[0].savedViewX = centre.x;
                            vp->viewY = w.viewportConfigurations[0].savedViewY = centre.y;
                        }
                    }
                }
                else if (widget.type == WidgetType::scrollview)
                {
                    put(widget, 76, 52, w.width - 88, w.height - (station && w.currentTab == 1 ? 180 : 128));
                }
                else if (widget.type == WidgetType::buttonWithImage && !widget.hidden)
                {
                    put(widget, w.width - 68, 52 + actionRow++ * 60, 56, 56);
                    widget.events.draw = nullptr;
                }
            }
            return;
        }
        if (usesScaledTouchLayout(w))
        {
            for (auto& widget : w.widgets)
            {
                if (widget.tooltip == StringIds::tooltip_close_window)
                {
                    put(widget, w.width - 24, 1, 22, 18);
                }
            }
            w.touchBaseWidgets.assign(w.widgets.begin(), w.widgets.end());
            w.touchBaseSize = w.size();
            w.touchRenderScale = std::min({ 3.0f, float(Ui::width() - 32) / w.width, float(Ui::height() - 112) / w.height });
            for (auto& widget : w.widgets)
            {
                put(widget, widget.left * w.touchRenderScale, widget.top * w.touchRenderScale, widget.width() * w.touchRenderScale, widget.height() * w.touchRenderScale);
            }
            w.width *= w.touchRenderScale;
            w.height *= w.touchRenderScale;
            w.x = (Ui::width() - w.width) / 2;
            w.y = 56;
            return;
        }
        if (Ui::isMobileUi() && w.type == WindowType::vehicle)
        {
            if (w.touchBaseWidgets.empty())
            {
                w.touchBaseWidgets.assign(w.widgets.begin(), w.widgets.end());
                w.touchBaseSize = w.size();
            }
            const auto base = w.touchBaseSize;
            const bool details = w.currentTab == 1;
            w.width = std::min<int>(details ? 900 : 540, Ui::width() - 104);
            w.height = std::min<int>(details ? 440 : 370, Ui::height() - 168);
            w.x = 80;
            w.y = 64;
            const bool shopping = WindowManager::find(WindowType::buildVehicle) && details;
            if (shopping)
            {
                w.width = std::min<int>(900, Ui::width() - 104);
                w.height = std::min(336, Ui::height() - 368);
                w.y = Ui::height() - w.height - 30;
            }
            w.rowHeight = std::max<int>(44, w.rowHeight);
            w.flags |= WindowFlags::transparent | WindowFlags::noBackground;
            const auto isAction = [](const Widget& widget) {
                return widget.type == WidgetType::buttonWithImage || widget.type == WidgetType::button || widget.type == WidgetType::buttonWithColour;
            };
            int actionCount = 0;
            for (size_t i = 9; i < w.widgets.size(); ++i)
            {
                if (!w.widgets[i].hidden && isAction(w.widgets[i]))
                {
                    ++actionCount;
                }
            }
            const int columns = actionCount > 7 ? 2 : 1;
            const float sx = float(w.width - 72 - columns * 60) / std::max<int>(1, base.width - 28);
            const float sy = float(w.height - 104) / std::max<int>(1, base.height - 42);
            int action = 0;
            for (size_t i = 0; i < w.touchBaseWidgets.size(); ++i)
            {
                const auto& original = w.touchBaseWidgets[i];
                auto& widget = w.widgets[i];
                if (i == 0 || i == 3)
                {
                    put(widget, 64, i == 0 ? 0 : 32, w.width - 64, w.height - (i == 0 ? 0 : 32));
                    widget.hidden = true;
                }
                else if (i == 1)
                {
                    put(widget, 64, 0, w.width - 112, 30);
                }
                else if (i >= 4 && i <= 8)
                {
                    if (shopping)
                    {
                        put(widget, 64 + static_cast<int>(i - 4) * 60, 32, 56, 44);
                    }
                    else
                    {
                        put(widget, 0, 32 + static_cast<int>(i - 4) * 60, 56, 56);
                    }
                }
                else if (i > 8)
                {
                    if (isAction(original))
                    {
                        if (shopping)
                        {
                            const int dockColumns = std::max(1, (w.width - 368) / 48);
                            put(widget, 368 + action % dockColumns * 48, 32 + action / dockColumns * 48, 44, 44);
                        }
                        else
                        {
                            put(widget, w.width - columns * 60 + action % columns * 60, 56 + action / columns * 60, 56, 56);
                        }
                        if (!widget.hidden)
                        {
                            ++action;
                        }
                    }
                    else
                    {
                        put(widget, 68 + original.left * sx, 36 + std::max<int>(0, original.top - 42) * sy, original.width() * sx, original.height() * sy);
                    }
                    if (widget.type == WidgetType::scrollview)
                    {
                        widget.bottom = std::min<int>(widget.bottom, w.height - (w.currentTab == 2 ? 116 : 104));
                        if (shopping)
                        {
                            widget.hidden = true;
                        }
                    }
                    if (widget.type == WidgetType::viewport && w.viewports[0])
                    {
                        auto* viewport = w.viewports[0];
                        viewport->x = widget.left;
                        viewport->y = widget.top;
                        viewport->width = widget.width();
                        viewport->height = widget.height();
                        viewport->viewWidth = viewport->zoom.applyTo(viewport->width) * viewport->smoothScale;
                        viewport->viewHeight = viewport->zoom.applyTo(viewport->height) * viewport->smoothScale;
                    }
                }
            }
        }
        if (Ui::isMobileUi() && w.type == WindowType::vehicle && w.currentTab == 4)
        {
            auto byId = [&](WidgetId id, int x, int y, int width, int height) {
                for (auto& widget : w.widgets)
                {
                    if (widget.id == id)
                    {
                        put(widget, x, y, width, height);
                    }
                }
            };
            byId(WidgetId("localMode"), 68, 36, 144, 44);
            byId(WidgetId("expressMode"), 216, 36, 144, 44);
            byId(WidgetId("routeList"), 68, 88, w.width - 196, w.height - 156);
            const WidgetId copy("copy_routes"), paste("paste_routes");
            if (std::none_of(w.widgets.begin(), w.widgets.end(), [&](const auto& widget) { return widget.id == copy; }))
            {
                w.widgets.push_back(Widgets::Button(copy, { 0, 0 }, { 140, 44 }, WindowColour::secondary, StringIds::touch_copy_routes));
                w.widgets.push_back(Widgets::Button(paste, { 0, 0 }, { 140, 44 }, WindowColour::secondary, StringIds::touch_paste_routes));
            }
            byId(copy, 68, w.height - 60, 160, 44);
            byId(paste, 232, w.height - 60, 160, 44);
            for (auto& widget : w.widgets)
            {
                if (widget.id == copy || widget.id == paste)
                {
                    widget.events.draw = &drawTouchTextButton;
                }
            }
        }
        if (Ui::isMobileUi() && w.type == WindowType::vehicle && w.currentTab == 1)
        {
            const auto* head = EntityManager::get<Vehicles::VehicleHead>(EntityId(w.number));
            const bool owned = head && head->owner == CompanyManager::getControllingId();
            const bool land = head && (head->mode == TransportMode::rail || head->mode == TransportMode::road);
            auto control = [&](WidgetId id, int x, int width, StringId label, bool disabled) {
                auto it = std::find_if(w.widgets.begin(), w.widgets.end(), [&](const auto& widget) { return widget.id == id; });
                if (it == w.widgets.end())
                {
                    w.widgets.push_back(Widgets::Button(id, { 0, 0 }, { width, 44 }, WindowColour::secondary, label));
                    it = std::prev(w.widgets.end());
                }
                put(*it, x, 44, width, 44);
                it->text = label;
                it->hidden = !owned;
                it->events.draw = &drawTouchTextButton;
                const auto index = std::distance(w.widgets.begin(), it);
                w.disabledWidgets &= ~(1ULL << index);
                if (disabled)
                {
                    w.disabledWidgets |= 1ULL << index;
                }
            };
            control(WidgetId("buildNew"), 68, 128, StringIds::touch_add_vehicle, !land);
            control(WidgetId("replace_vehicle"), 202, 128, StringIds::touch_replace_vehicle, land && w.selectedVehicleComponent == EntityId::null);
            control(WidgetId("remove"), 336, 128, w.selectedVehicleComponent == EntityId::null ? StringIds::touch_sell_vehicle_title : StringIds::touch_sell_selected, false);
            control(WidgetId("clone_vehicle"), 470, 128, StringIds::touch_clone_vehicle, false);
            control(WidgetId("move_unit_up"), 604, 44, StringIds::touch_move_unit_up, !land || w.selectedVehicleComponent == EntityId::null);
            control(WidgetId("move_unit_down"), 654, 44, StringIds::touch_move_unit_down, !land || w.selectedVehicleComponent == EntityId::null);
            for (auto& widget : w.widgets)
            {
                if (widget.id == WidgetId("move_unit_up") || widget.id == WidgetId("move_unit_down"))
                {
                    widget.events.draw = &drawTouchMoveUnit;
                    widget.tooltip = widget.id == WidgetId("move_unit_up") ? StringIds::touch_move_unit_up : StringIds::touch_move_unit_down;
                }
                else if (widget.id == WidgetId("pickup"))
                {
                    put(widget, w.width - 128, 44, 56, 44);
                }
                else if (widget.id == WidgetId("paintBrush"))
                {
                    put(widget, w.width - 64, 44, 56, 44);
                }
                else if (widget.id == WidgetId("carList"))
                {
                    put(widget, 68, 142, w.width - 80, w.height - 246);
                    widget.hidden = false;
                }
                else if (widget.type == WidgetType::caption)
                {
                    widget.right = w.width - 52;
                }
                else if (widget.id == WidgetId("paintColourPrimary") || widget.id == WidgetId("paintColourSecondary"))
                {
                    put(widget, widget.id == WidgetId("paintColourPrimary") ? w.width - 108 : w.width - 56, w.height - 96, 44, 44);
                }
                else if (widget.type == WidgetType::tab)
                {
                    const auto index = &widget - w.widgets.data();
                    put(widget, 0, 32 + static_cast<int>(index - 4) * 60, 56, 56);
                }
            }
        }
        if (w.type == WindowType::landscapeGeneration)
        {
            if (w.touchBaseWidgets.empty())
            {
                w.touchBaseWidgets.assign(w.widgets.begin(), w.widgets.end());
                w.touchBaseSize = w.size();
            }
            const auto& base = w.touchBaseSize;
            w.width = std::min<int>(base.width * 2, Ui::width() - 24);
            w.height = std::min<int>(base.height * 3, Ui::height() - 100);
            const float sx = float(w.width) / base.width, sy = float(w.height) / base.height;
            for (size_t i = 0; i < w.touchBaseWidgets.size(); ++i)
            {
                const auto& original = w.touchBaseWidgets[i];
                auto& widget = w.widgets[i];
                put(widget, original.left * sx, original.top * sy, original.width() * sx, original.height() * sy);
                if (widget.type == WidgetType::button || widget.type == WidgetType::checkbox || widget.type == WidgetType::textbox)
                {
                    widget.bottom = std::max<int>(widget.bottom, widget.top + 39);
                }
            }
            for (size_t i = 0; i + 2 < w.widgets.size(); ++i)
            {
                auto& value = w.widgets[i];
                if (value.type != WidgetType::textbox || w.widgets[i + 1].text != StringIds::stepper_minus || w.widgets[i + 2].text != StringIds::stepper_plus)
                {
                    continue;
                }
                put(w.widgets[i + 1], value.right - 87, value.top, 44, value.height());
                put(w.widgets[i + 2], value.right - 43, value.top, 44, value.height());
            }
            w.x = std::clamp<int>(w.x, 0, std::max<int>(0, Ui::width() - w.width));
            w.y = std::clamp<int>(w.y, 0, std::max<int>(0, Ui::height() - w.height - 64));
        }
        if (!Ui::isMobileUi() && w.type == WindowType::construction)
        {
            for (const auto& widget : w.widgets)
            {
                if (widget.type == WidgetType::tab && !widget.hidden && widget.top < 44)
                {
                    w.width = std::max<int>(w.width, widget.right + 53);
                }
            }
            if (w.currentTab == 2)
            {
                w.height = 316;
            }
            for (auto& widget : w.widgets)
            {
                if (widget.type == WidgetType::frame || widget.type == WidgetType::panel)
                {
                    widget.right = w.width - 1;
                    widget.bottom = w.height - 1;
                }
            }
        }
        if (!Ui::isMobileUi() && w.type == WindowType::construction && w.currentTab == 2)
        {
            for (auto& widget : w.widgets)
            {
                if (widget.id == WidgetId("auto_mode"))
                {
                    put(widget, 4, 164, w.width - 8, 40);
                }
                else if (widget.id == WidgetId("step_label"))
                {
                    put(widget, 4, 208, 80, 40);
                }
                else if (widget.id == WidgetId("step_value"))
                {
                    put(widget, 4, 236, w.width - 100, 40);
                }
                else if (widget.id == WidgetId("step_decrease"))
                {
                    put(widget, w.width - 92, 236, 44, 40);
                }
                else if (widget.id == WidgetId("step_increase"))
                {
                    put(widget, w.width - 48, 236, 44, 40);
                }
            }
        }
        if (w.type == WindowType::editorStepController)
        {
            w.height = 60;
            w.y = Ui::height() - w.height;
            w.x = w.number == 0 ? 0 : Ui::width() - w.width;
            for (auto& widget : w.widgets)
            {
                put(widget, 2, 2, w.width - 4, w.height - 4);
            }
        }
        if (w.type == WindowType::confirmationPrompt)
        {
            w.height = w.mobilePage == 1 ? 330 : 170;
            w.width = std::min<int>(w.mobilePage == 1 ? 600 : 420, Ui::width() - 24);
            for (auto& widget : w.widgets)
            {
                if (widget.type == WidgetType::panel)
                {
                    put(widget, 0, 0, w.width, w.height);
                    if (Ui::isMobileUi())
                    {
                        widget.events.draw = nullptr;
                    }
                }
                else if (widget.id == WidgetId("caption"))
                {
                    put(widget, 1, 1, w.width - 2, 30);
                    if (Ui::isMobileUi())
                    {
                        widget.events.draw = nullptr;
                    }
                }
                else if (widget.id == WidgetId("okButton"))
                {
                    put(widget, 12, w.height - 56, w.width / 2 - 20, 44);
                    widget.events.draw = &drawTouchTextButton;
                }
                else if (widget.id == WidgetId("cancelButton"))
                {
                    put(widget, w.width / 2 + 8, w.height - 56, w.width / 2 - 20, 44);
                    widget.events.draw = &drawTouchTextButton;
                }
            }
            w.x = (Ui::width() - w.width) / 2;
            w.y = (Ui::height() - w.height) / 2;
        }
        if (w.type == WindowType::textInput)
        {
            w.width = std::min<int>(440, Ui::width() - 24);
            w.height = 206;
            for (auto& widget : w.widgets)
            {
                if (widget.type == WidgetType::frame)
                {
                    put(widget, 0, 0, w.width, w.height);
                }
                else if (widget.type == WidgetType::panel)
                {
                    put(widget, 0, 32, w.width, w.height - 32);
                }
                else if (widget.id == WidgetId("title"))
                {
                    put(widget, 1, 1, w.width - 2, 30);
                }
                else if (widget.id == WidgetId("input"))
                {
                    put(widget, 8, 88, w.width - 16, 44);
                }
                else if (widget.id == WidgetId("ok"))
                {
                    put(widget, w.width - 112, 150, 104, 44);
                    widget.events.draw = &drawTouchTextButton;
                }
                else if (widget.id == WidgetId("charLimit"))
                {
                    put(widget, 8, 164, w.width - 136, 20);
                }
            }
            w.x = (Ui::width() - w.width) / 2;
            w.y = std::max(8, (Ui::height() - w.height) / 3);
        }
        if (w.type == WindowType::fileBrowserPrompt)
        {
            // Keep filename and Save above the landscape iPad keyboard.
            w.x = (Ui::width() - w.width) / 2;
            w.y = 48;
            w.rowHeight = 40;
            for (auto& widget : w.widgets)
            {
                if (widget.id == WidgetId("parent_button"))
                {
                    put(widget, w.width - 100, 50, 44, 44);
                }
                else if (widget.id == WidgetId("home_button"))
                {
                    put(widget, w.width - 52, 50, 44, 44);
                }
                else if (widget.id == WidgetId("folder_path"))
                {
                    put(widget, 8, 42, w.width - 116, 36);
                }
                else if (widget.id == WidgetId("ok_button"))
                {
                    put(widget, w.width - 112, w.height - 52, 104, 44);
                    widget.events.draw = &drawTouchTextButton;
                }
                else if (widget.id == WidgetId("text_filename"))
                {
                    put(widget, 88, w.height - 104, w.width - 96, 44);
                }
                else if (widget.id == WidgetId("delete_button"))
                {
                    put(widget, 8, w.height - 52, 104, 44);
                    widget.events.draw = &drawTouchTextButton;
                }
                else if (widget.id == WidgetId("scrollview"))
                {
                    widget.top = 100;
                    widget.bottom = w.height - 112;
                }
            }
        }
        for (auto& widget : w.widgets)
        {
            const bool close = widget.tooltip == StringIds::tooltip_close_window || widget.id == WidgetId("close_button") || widget.id == WidgetId("closeButton") || widget.id == WidgetId("close");
            if (close && !widget.hidden && (widget.width() < 44 || widget.text == StringIds::touch_close))
            {
                put(widget, w.width - 48, 2, 44, 44);
                widget.events.draw = &drawTouchClose;
                widget.text = StringIds::touch_close;
                for (auto& other : w.widgets)
                {
                    if (&other == &widget || other.hidden)
                    {
                        continue;
                    }
                    if (other.type == WidgetType::caption)
                    {
                        other.right = widget.left - 4;
                    }
                    else if ((other.type == WidgetType::buttonWithImage || other.type == WidgetType::button) && other.top < 44 && other.right >= widget.left)
                    {
                        put(other, widget.left - other.width() - 4, other.top, other.width(), other.height());
                    }
                }
            }
        }
    }

    namespace
    {
        using namespace MobileTheme;
        constexpr const char* bridgeIds[] = { "mobile_bridge_0", "mobile_bridge_1", "mobile_bridge_2", "mobile_bridge_3", "mobile_bridge_4", "mobile_bridge_5", "mobile_bridge_6", "mobile_bridge_7", "mobile_bridge_8" };
        WidgetIndex_t find(const Window& w, WidgetId id)
        {
            for (size_t i = 0; i < w.widgets.size(); ++i)
            {
                if (w.widgets[i].id == id)
                {
                    return static_cast<WidgetIndex_t>(i);
                }
            }
            return kWidgetIndexNull;
        }
        void place(Window& w, WidgetId id, int x, int y, int width, int height)
        {
            const auto index = find(w, id);
            if (index == kWidgetIndexNull)
            {
                return;
            }
            auto& widget = w.widgets[index];
            widget.left = x;
            widget.right = x + width - 1;
            widget.top = y;
            widget.bottom = y + height - 1;
            widget.hidden = false;
        }
        void extra(Window& w, WidgetId id, int x, int y, int width = 56, int height = 56)
        {
            if (find(w, id) == kWidgetIndexNull)
            {
                w.widgets.push_back(Widgets::Button(id, { x, y }, { width, height }, WindowColour::secondary, StringIds::empty));
            }
            place(w, id, x, y, width, height);
        }
        Window* activate(Window& w, WidgetId id)
        {
            const auto type = w.type;
            const auto number = w.number;
            const auto index = find(w, id);
            if (index != kWidgetIndexNull)
            {
                w.callOnMouseUp(index, id);
            }
            return WindowManager::find(type, number);
        }
        bool companyPage(const Window& w) { return w.type == WindowType::company && (w.currentTab == 0 || w.currentTab >= 3); }
        bool listPage(const Window& w) { return w.type == WindowType::vehicleList || w.type == WindowType::stationList || (w.type == WindowType::companyList && w.currentTab == 0) || (w.type == WindowType::messages && w.currentTab == 0); }
        void bounds(Window& w, int width, int height)
        {
            w.x = 80;
            w.y = 76;
            w.width = std::min(width, Ui::width() - w.x - 12);
            w.height = std::min(height, Ui::height() - w.y - 112);
            w.flags |= WindowFlags::transparent | WindowFlags::noBackground;
        }
        constexpr StringId expenditures[] = { StringIds::train_income, StringIds::train_running_costs, StringIds::bus_income, StringIds::bus_running_costs, StringIds::truck_income, StringIds::truck_running_costs, StringIds::tram_income, StringIds::tram_running_costs, StringIds::aircraft_income, StringIds::aircraft_running_costs, StringIds::ship_income, StringIds::ship_running_costs, StringIds::construction, StringIds::vehicle_purchases, StringIds::vehicle_disposals, StringIds::loan_interest, StringIds::miscellaneous };
        void companyTabs(Window& w)
        {
            place(w, WidgetId("tab_status"), 0, 28, 60, 60);
            place(w, WidgetId("tab_finances"), 0, 92, 60, 60);
            extra(w, WidgetId("mobile_company_balance"), 0, 156, 60, 60);
            place(w, WidgetId("tab_cargo_delivered"), 0, 220, 60, 60);
            place(w, WidgetId("tab_challenge"), 0, 284, 60, 60);
        }
        void money(Gfx::DrawingContext& ctx, int x, int y, int width, StringId format, currency48_t value, Colour colour = Colour::white)
        {
            FormatArguments args{};
            args.push(value);
            text(ctx, { x, y }, width, format, args, colour);
        }
        void drawCompany(Window& w, Gfx::DrawingContext& ctx)
        {
            const auto* company = CompanyManager::get(CompanyId(w.number));
            const auto* skin = ObjectManager::get<InterfaceSkinObject>();
            const int body = 64, width = w.width - body;
            const auto title = w.currentTab == 3 ? w.mobilePage == 1 ? StringIds::mobile_balance_title : StringIds::mobile_finances_title
                : w.currentTab == 4              ? StringIds::mobile_statistics_title
                : w.currentTab == 5              ? StringIds::title_company_challenge
                                                 : company->name;
            panel(ctx, body, 0, width, w.height, title);
            w.draw(ctx);
            const std::pair<const char*, uint32_t> tabs[] = { { "tab_status", skin->img + InterfaceSkin::ImageIds::tab_company }, { "tab_finances", skin->img + InterfaceSkin::ImageIds::tab_cargo_payment_rates }, { "mobile_company_balance", skin->img + InterfaceSkin::ImageIds::tab_companies }, { "tab_cargo_delivered", skin->img + InterfaceSkin::ImageIds::tab_cargo_units_frame0 }, { "tab_challenge", skin->img + InterfaceSkin::ImageIds::tab_awards } };
            for (size_t i = 0; i < std::size(tabs); ++i)
            {
                const auto index = find(w, WidgetId(tabs[i].first));
                const auto& widget = w.widgets[index];
                const bool selected = i == 0 ? w.currentTab == 0 : i == 1 ? w.currentTab == 3 && w.mobilePage == 0
                    : i == 2                                              ? w.currentTab == 3 && w.mobilePage == 1
                    : i == 3                                              ? w.currentTab == 4
                                                                          : w.currentTab == 5;
                button(ctx, widget, selected);
                sprite(ctx, { widget.midX(), widget.midY() }, tabs[i].second);
            }
            if (w.currentTab == 0)
            {
                const auto* competitor = ObjectManager::get<CompetitorObject>(company->competitorId);
                sprite(ctx, { body + 40, 68 }, Gfx::recolour(competitor->images[enumValue(company->ownerEmotion)] + 1, company->mainColours.primary));
                text(ctx, { body + 80, 50 }, width - 90, company->ownerName);
                text(ctx, { body + 10, 114 }, width - 120, StringIds::main_colour_scheme);
                ctx.fillRectInset(w.width - 108, 106, w.width - 60, 148, company->mainColours.primary, Gfx::RectInsetFlags::none);
                ctx.fillRectInset(w.width - 54, 106, w.width - 8, 148, company->mainColours.secondary, Gfx::RectInsetFlags::none);
                FormatArguments performance{};
                formatPerformanceIndex(company->performanceIndex, performance);
                wrappedText(ctx, { body + 10, 164 }, width - 20, 104, StringIds::company_details_performance, performance);
                sprite(ctx, { w.width - 40, w.height - 36 }, skin->img + InterfaceSkin::ImageIds::build_headquarters);
                sprite(ctx, { body + 38, w.height - 36 }, skin->img + InterfaceSkin::ImageIds::vehicle_trucks_frame_0);
                sprite(ctx, { body + 102, w.height - 36 }, skin->img + InterfaceSkin::ImageIds::toolbar_stations, 54, 54, true);
            }
            else if (w.currentTab == 3 && w.mobilePage == 0)
            {
                money(ctx, body + 10, 46, width - 20, StringIds::cash_positive, company->cash);
                text(ctx, { body + 10, 84 }, width - 140, StringIds::company_current_loan);
                FormatArguments loan{};
                loan.push(company->currentLoan);
                text(ctx, { body + 90, 84 }, width - 220, StringIds::company_current_loan_value, loan);
                FormatArguments interest{};
                interest.push<uint16_t>(getGameState().loanInterestRate);
                text(ctx, { body + 10, 118 }, width - 20, StringIds::interest_per_year, interest);
                FormatArguments maximum{};
                maximum.push(Economy::getInflationAdjustedCost(CompanyManager::getMaxLoanSize(), 0, 8));
                text(ctx, { body + 10, 150 }, width - 20, StringIds::mobile_maximum_loan, maximum);
                money(ctx, body + 10, 192, width - 20, StringIds::company_value, company->companyValueHistory[0], Colour::yellow);
                money(ctx, body + 10, 232, width - 20, StringIds::profit_from_vehicles, company->vehicleProfit);
            }
            else if (w.currentTab == 3)
            {
                text(ctx, { body + 10, 36 }, 240, StringIds::expenditure_income, {}, Colour::yellow);
                for (size_t i = 0; i < std::size(expenditures); ++i)
                {
                    text(ctx, { body + 10, 64 + static_cast<int>(i) * 24 }, 240, expenditures[i]);
                }
                const int separatorY = 64 + static_cast<int>(std::size(expenditures)) * 24 - 3;
                const auto separatorColour = Colours::getShade(darkInk(ctx, { body + 8, separatorY }) ? Colour::black : Colour::white, 7);
                ctx.fillRect(body + 8, separatorY, w.width - 8, separatorY + 2, separatorColour, Gfx::RectFlags::none);
            }
            else if (w.currentTab == 4)
            {
                constexpr StringId counts[] = { StringIds::num_trains_plural, StringIds::num_buses_plural, StringIds::num_trucks_plural, StringIds::num_trams_plural, StringIds::num_aircrafts_plural, StringIds::num_ships_plural };
                int y = 40;
                for (int i = 0; i < 6; ++i)
                {
                    if (!company->transportTypeCount[i])
                    {
                        continue;
                    }
                    FormatArguments args{};
                    args.push(company->transportTypeCount[i]);
                    text(ctx, { body + 10, y }, width - 20, counts[i], args);
                    y += 26;
                }
                y += 18;
                text(ctx, { body + 10, y }, width - 20, StringIds::cargo_delivered);
                y += 28;
                for (uint8_t i = 0; i < std::size(company->cargoDelivered); ++i)
                {
                    const auto* cargo = ObjectManager::get<CargoObject>(i);
                    if (!cargo || !company->cargoDelivered[i])
                    {
                        continue;
                    }
                    sprite(ctx, { body + 20, y + 10 }, cargo->unitInlineSprite, 20, 20);
                    FormatArguments args{};
                    args.push(company->cargoDelivered[i]);
                    text(ctx, { body + 38, y }, width - 48, company->cargoDelivered[i] == 1 ? cargo->unitNameSingular : cargo->unitNamePlural, args, Colour::yellow);
                    y += 24;
                }
            }
            else if (w.currentTab == 5)
            {
                auto* buffer = StringManager::getBufferString(StringIds::buffer_2039);
                StringManager::locoStrcpy(buffer, getGameState().scenarioName);
                text(ctx, { body + 10, 42 }, width - 20, StringIds::buffer_2039);
                FormatArguments challenge{};
                Scenario::formatChallengeArguments(Scenario::getObjective(), Scenario::getObjectiveProgress(), challenge);
                auto point = wrappedText(ctx, { body + 10, 98 }, width - 20, w.height - 118, StringIds::challenge_value, challenge);
                point.y += 20;
                if ((company->challengeFlags & CompanyFlags::challengeCompleted) != CompanyFlags::none)
                {
                    FormatArguments completed{};
                    completed.push<uint16_t>(Scenario::getObjectiveProgress().completedChallengeInMonths / 12);
                    completed.push<uint16_t>(Scenario::getObjectiveProgress().completedChallengeInMonths % 12);
                    wrappedText(ctx, point, width - 20, w.height - point.y, StringIds::success_you_completed_the_challenge_in_years_months, completed);
                }
                else if ((company->challengeFlags & CompanyFlags::challengeFailed) != CompanyFlags::none)
                {
                    wrappedText(ctx, point, width - 20, w.height - point.y, StringIds::failed_you_failed_to_complete_the_challenge);
                }
                else if ((company->challengeFlags & CompanyFlags::challengeBeatenByOpponent) != CompanyFlags::none)
                {
                    FormatArguments beaten{};
                    beaten.push(CompanyManager::getOpponent()->ownerName);
                    beaten.skip(2);
                    beaten.push<uint16_t>(Scenario::getObjectiveProgress().completedChallengeInMonths / 12);
                    beaten.push<uint16_t>(Scenario::getObjectiveProgress().completedChallengeInMonths % 12);
                    wrappedText(ctx, point, width - 20, w.height - point.y, StringIds::beaten_by_other_player_completed_in_years_months, beaten);
                }
                else
                {
                    FormatArguments progress{};
                    progress.push<uint16_t>(company->challengeProgress);
                    wrappedText(ctx, point, width - 20, w.height - point.y, StringIds::progress_towards_completing_challenge_percent, progress);
                }
            }
        }
    }

    void prepare(Window& w)
    {
        if (w.type == WindowType::company && w.currentTab == 1 && ToolManager::isToolActive(WindowType::company, w.number))
        {
            w.x = 0;
            w.y = 48;
            w.width = Ui::width();
            w.height = Ui::height() - 48;
            w.flags |= WindowFlags::transparent | WindowFlags::noBackground;
            for (auto& widget : w.widgets)
            {
                widget.hidden = true;
            }
            place(w, WidgetId("rotate_hq"), w.width - 252, w.height - 64, 60, 60);
            return;
        }
        if (w.type == WindowType::industryList && w.currentTab == 1)
        {
            w.x = 80;
            w.y = 154;
            w.width = std::min(520, Ui::width() - 176);
            w.height = std::min(480, Ui::height() - w.y - 88);
            w.flags |= WindowFlags::transparent | WindowFlags::noBackground;
            for (auto& widget : w.widgets)
            {
                widget.hidden = true;
            }
            place(w, WidgetId("panel"), 0, 28, w.width, w.height - 28);
            w.widgets[3].events.draw = nullptr;
            place(w, WidgetId("scrollview"), 4, 32, w.width - 12, w.height - 144);
            const auto scrollIndex = find(w, WidgetId("scrollview"));
            int32_t contentWidth = 0, contentHeight = 0;
            w.callGetScrollSize(0, contentWidth, contentHeight);
            auto& scroll = w.scrollAreas[0];
            scroll.contentWidth = contentWidth + 1;
            scroll.contentHeight = contentHeight + 1;
            scroll.contentOffsetY = std::clamp<int>(scroll.contentOffsetY, 0, std::max(0, contentHeight + 1 - (w.widgets[scrollIndex].height() - 2)));
            ScrollView::updateThumbs(w, scrollIndex);
            return;
        }
        if (w.type == WindowType::construction && (Windows::Construction::getConstructionState().byte_1136063 & 0xC0) != 0)
        {
            w.x = 0;
            w.y = 48;
            w.width = Ui::width();
            w.height = Ui::height() - 48;
            w.flags |= WindowFlags::transparent | WindowFlags::noBackground;
            for (auto& widget : w.widgets)
            {
                widget.hidden = true;
            }
            place(w, WidgetId("station"), 76, w.height - 256, 270, 56);
            place(w, WidgetId("station_dropdown"), 348, w.height - 256, 52, 56);
            place(w, WidgetId("rotate"), w.width - 252, w.height - 64, 60, 60);
            w.widgets[Windows::Construction::Station::widx::rotate].image = ImageIds::rotate_object;
            extra(w, WidgetId("mobile_rotate_back"), w.width - 316, w.height - 64, 60, 60);
            return;
        }
        if (w.type == WindowType::terraform && w.currentTab <= 3)
        {
            const bool trees = w.currentTab == 3;
            w.x = trees ? 112 : 0;
            w.y = trees ? 172 : 48;
            w.width = trees ? std::min(520, Ui::width() - w.x - 16) : Ui::width();
            w.height = trees ? std::min(480, Ui::height() - w.y - 88) : Ui::height() - 48;
            w.flags |= WindowFlags::transparent | WindowFlags::noBackground;
            for (auto& widget : w.widgets)
            {
                widget.hidden = true;
            }
            if (trees)
            {
                place(w, WidgetId("panel"), 0, 28, w.width, w.height - 28);
                w.widgets[3].events.draw = nullptr;
                place(w, WidgetId("scrollview"), 4, 32, w.width - 12, w.height - 96);
                place(w, WidgetId("rotate_object"), w.width - 192, w.height - 60, 44, 44);
                place(w, WidgetId("object_colour"), w.width - 144, w.height - 60, 44, 44);
                place(w, WidgetId("plant_cluster_selected"), w.width - 96, w.height - 60, 44, 44);
                place(w, WidgetId("plant_cluster_random"), w.width - 48, w.height - 60, 44, 44);
            }
            else if (w.currentTab == 1)
            {
                place(w, WidgetId("mountain_mode"), 72, w.height - 328, 44, 44);
                place(w, WidgetId("paint_mode"), 120, w.height - 328, 44, 44);
                place(w, WidgetId("land_material"), 168, w.height - 328, 44, 44);
            }
            place(w, WidgetId("tab_build_walls"), trees ? 0 : 72, trees ? w.height - 60 : w.height - 200, 44, 44);
            return;
        }
        if (w.type == WindowType::construction && w.currentTab <= 3 && (Windows::Construction::getConstructionState().byte_1136063 & 0xC0) == 0)
        {
            namespace C = Windows::Construction;
            const auto& state = C::getConstructionState();
            const bool road = (state.trackType & 0x80) != 0;
            w.x = 0;
            w.y = 48;
            w.width = Ui::width();
            w.height = Ui::height() - 48;
            w.flags |= WindowFlags::transparent | WindowFlags::noBackground;
            for (int i = 0; i < 4; ++i)
            {
                w.widgets[i].hidden = true;
            }
            const int bottom = w.height - 160;
            place(w, WidgetId("tab_construction"), 4, bottom - (road ? 192 : 256), 60, 60);
            extra(w, WidgetId("mobile_bridge"), 4, bottom - (road ? 128 : 192), 60, 60);
            if (!road && !w.isDisabled(C::Common::widx::tab_signal))
            {
                place(w, WidgetId("tab_signal"), 4, bottom - 128, 60, 60);
            }
            else
            {
                w.widgets[C::Common::widx::tab_signal].hidden = true;
            }
            if (!w.isDisabled(C::Common::widx::tab_station))
            {
                place(w, WidgetId("tab_station"), 4, bottom - 64, 60, 60);
            }
            place(w, WidgetId("tab_overhead"), 72, bottom - (road ? 192 : 256), 60, 60);
            if (w.isDisabled(C::Common::widx::tab_overhead))
            {
                w.widgets[C::Common::widx::tab_overhead].hidden = true;
            }
            if (w.currentTab == 0)
            {
                const int order[] = { C::Construction::s_bend_dual_track_left, C::Construction::s_bend_left, C::Construction::left_hand_curve_large, C::Construction::left_hand_curve, C::Construction::left_hand_curve_small, C::Construction::left_hand_curve_very_small, C::Construction::straight, C::Construction::right_hand_curve_very_small, C::Construction::right_hand_curve_small, C::Construction::right_hand_curve, C::Construction::right_hand_curve_large, C::Construction::s_bend_right, C::Construction::s_bend_dual_track_right };
                int count = 0;
                for (const auto i : order)
                {
                    if (!w.widgets[i].hidden)
                    {
                        ++count;
                    }
                }
                const int columns = std::max(1, std::min(count, (w.width - 352) / 44));
                const int rows = std::max(1, (count + columns - 1) / columns);
                w.rowHeight = rows;
                const int size = std::min(64, (w.width - 352) / columns);
                const int startX = w.width - columns * size - 4;
                int x = startX, item = 0;
                for (const auto i : order)
                {
                    if (w.widgets[i].hidden)
                    {
                        continue;
                    }
                    const auto id = w.widgets[i].id;
                    place(w, id, x, w.height - 64 * rows + (item / columns) * 64, size - 2, 60);
                    ++item;
                    x = startX + (item % columns) * size;
                }
                x = w.width - (road ? 5 : 3) * 64 - 136;
                for (int i = C::Construction::steep_slope_down; i <= C::Construction::steep_slope_up; ++i)
                {
                    if (w.widgets[i].hidden)
                    {
                        continue;
                    }
                    const auto id = w.widgets[i].id;
                    place(w, id, x, w.height - 64 * (rows + 1), 60, 60);
                    x += 64;
                }
                for (const auto i : { C::Construction::construct, C::Construction::remove, C::Construction::bridge, C::Construction::bridge_dropdown, C::Construction::copy, C::Construction::paste })
                {
                    w.widgets[i].hidden = true;
                }
                if (!w.widgets[C::Construction::rotate_90].hidden)
                {
                    place(w, WidgetId("rotate_90"), w.width - 72, w.height - 64 * (rows + 1), 60, 60);
                    w.widgets[C::Construction::rotate_90].image = ImageIds::rotate_object;
                    w.widgets[C::Construction::rotate_90].tooltip = StringIds::rotate_90;
                    extra(w, WidgetId("mobile_rotate_back"), w.width - 136, w.height - 64 * (rows + 1), 60, 60);
                    auto& back = w.widgets[find(w, WidgetId("mobile_rotate_back"))];
                    back.type = WidgetType::buttonWithImage;
                    back.image = ImageIds::rotate_object;
                    back.events.draw = &Widgets::ImageButton::draw;
                }
                if (w.mobilePage == 1)
                {
                    for (size_t i = 0; i < std::size(bridgeIds) && state.bridgeList[i] != 0xFF; ++i)
                    {
                        extra(w, WidgetId(bridgeIds[i]), 76 + static_cast<int>(i % 3) * 168, bottom - 340 + static_cast<int>(i / 3) * 92, 164, 88);
                    }
                }
                else
                {
                    for (const auto* id : bridgeIds)
                    {
                        const auto index = find(w, WidgetId(id));
                        if (index != kWidgetIndexNull)
                        {
                            w.widgets[index].hidden = true;
                        }
                    }
                }
            }
            else if (w.currentTab == 1)
            {
                place(w, WidgetId("station"), 76, bottom - 64, 270, 56);
                place(w, WidgetId("station_dropdown"), 348, bottom - 64, 52, 56);
                w.widgets[C::Station::widx::rotate].hidden = true;
                w.widgets[C::Station::widx::image].hidden = true;
            }
            else if (w.currentTab == 2)
            {
                place(w, WidgetId("signal"), 76, w.height - 354, 270, 56);
                place(w, WidgetId("signal_dropdown"), 348, w.height - 354, 52, 56);
                place(w, WidgetId("both_directions"), w.width - 236, w.height - 64, 60, 60);
                place(w, WidgetId("single_direction"), w.width - 364, w.height - 64, 60, 60);
                extra(w, WidgetId("mobile_signal_reverse"), w.width - 300, w.height - 64, 60, 60);
                place(w, WidgetId("auto_mode"), 76, w.height - 286, 244, 40);
                place(w, WidgetId("step_label"), 76, w.height - 226, 170, 40);
                place(w, WidgetId("step_value"), 250, w.height - 226, 70, 40);
                place(w, WidgetId("step_decrease"), 324, w.height - 226, 48, 40);
                place(w, WidgetId("step_increase"), 376, w.height - 226, 48, 40);
            }
            else
            {
                const char* checks[] = { "checkbox_1", "checkbox_2", "checkbox_3", "checkbox_4" };
                for (int i = 0; i < 4; ++i)
                {
                    if (!w.widgets[8 + i].hidden)
                    {
                        place(w, WidgetId(checks[i]), 76, bottom - 192 + i * 44, 340, 40);
                    }
                }
                place(w, WidgetId("track"), 76, bottom - 12, 270, 40);
                place(w, WidgetId("track_dropdown"), 348, bottom - 12, 52, 40);
                w.widgets[Windows::Construction::Overhead::widx::image].hidden = true;
            }
            return;
        }
        if (w.type == WindowType::companyList && w.currentTab >= 1 && w.currentTab <= 5)
        {
            bounds(w, 848, 492);
            for (auto& widget : w.widgets)
            {
                widget.hidden = true;
            }
            place(w, WidgetId("panel"), 64, 28, w.width - 64, w.height - 28);
            w.widgets[3].events.draw = nullptr;
            const char* tabs[] = { "tab_performance", "tab_values", "tab_cargo_units", "tab_cargo_distance", "tab_payment_rates" };
            for (int i = 0; i < 5; ++i)
            {
                place(w, WidgetId(tabs[i]), 0, 28 + i * 64, 60, 60);
            }
            return;
        }
        if (companyPage(w))
        {
            int width = w.currentTab == 3 ? w.mobilePage == 1 ? 768 : 576 : w.currentTab == 5 ? 704
                                                                                              : 456;
            bounds(w, width, w.currentTab == 3 && w.mobilePage == 1 ? 508 : w.currentTab == 4 ? 440
                                                                                              : 384);
            for (auto& widget : w.widgets)
            {
                widget.hidden = true;
            }
            place(w, WidgetId("panel"), 64, 28, w.width - 64, w.height - 28);
            w.widgets[3].events.draw = nullptr;
            companyTabs(w);
            if (w.currentTab == 0)
            {
                place(w, WidgetId("face"), 72, 40, 56, 56);
                place(w, WidgetId("change_owner_name"), 140, 38, w.width - 150, 56);
                extra(w, WidgetId("mobile_company_rename"), w.width - 42, 0, 40, 28);
                extra(w, WidgetId("mobile_company_primary"), w.width - 108, 106, 48, 44);
                extra(w, WidgetId("mobile_company_secondary"), w.width - 54, 106, 48, 44);
                extra(w, WidgetId("mobile_company_hq"), w.width - 68, w.height - 64);
                extra(w, WidgetId("mobile_company_vehicles"), 74, w.height - 64);
                extra(w, WidgetId("mobile_company_stations"), 138, w.height - 64);
            }
            if (w.currentTab == 3 && w.mobilePage == 0)
            {
                place(w, WidgetId("loan_decrease"), w.width - 120, 78, 52, 48);
                place(w, WidgetId("loan_increase"), w.width - 64, 78, 52, 48);
            }
            if (w.currentTab == 3 && w.mobilePage == 1)
            {
                place(w, WidgetId("scrollview"), 324, 32, w.width - 332, w.height - 40);
            }
            return;
        }
        if (!listPage(w))
        {
            return;
        }
        const bool vehicle = w.type == WindowType::vehicleList;
        bounds(w, vehicle ? 444 : w.type == WindowType::stationList ? 452
                   : w.type == WindowType::messages                 ? 860
                                                                    : 612,
               vehicle ? 430 : w.type == WindowType::companyList ? std::clamp<int>(40 + w.rowCount * 72, 112, 500)
                                                                 : 520);
        for (auto& widget : w.widgets)
        {
            widget.hidden = true;
        }
        const int left = vehicle ? 64 : 0;
        place(w, WidgetId("panel"), left, 28, w.width - left, w.height - 28);
        w.widgets[3].events.draw = nullptr;
        place(w, WidgetId("scrollview"), left + 8, 32, w.width - left - 16, w.height - (vehicle ? 100 : 40));
        if (vehicle)
        {
            const char* tabs[] = { "tab_trains", "tab_buses", "tab_trucks", "tab_trams", "tab_aircraft", "tab_ships" };
            constexpr int order[] = { 2, 1, 0, 3, 4, 5 };
            int row = 0;
            for (int i = 0; i < 6; ++i)
            {
                const auto index = find(w, WidgetId(tabs[order[i]]));
                if (order[i] >= 4 && w.isDisabled(index))
                {
                    w.widgets[index].hidden = true;
                    continue;
                }
                place(w, WidgetId(tabs[order[i]]), 0, 28 + row++ * 60, 60, 56);
            }
            place(w, WidgetId("purchase"), left + 72, w.height - 64, 60, 56);
            w.rowHeight = 64;
        }
    }

    bool mouseUp(Window& w, [[maybe_unused]] WidgetIndex_t unusedIndex, WidgetId id)
    {
        if (w.type == WindowType::vehicle && id == WidgetId("replace_vehicle"))
        {
            const auto* head = EntityManager::get<Vehicles::VehicleHead>(EntityId(w.number));
            if (head && head->owner == CompanyManager::getControllingId())
            {
                Windows::BuildVehicle::openReplacement(head->id, head->mode == TransportMode::air || head->mode == TransportMode::water ? EntityId::null : w.selectedVehicleComponent);
            }
            return true;
        }
        if (w.type == WindowType::construction && w.currentTab == 1 && (Windows::Construction::getConstructionState().byte_1136063 & 0xC0)
            && (id == WidgetId("rotate") || id == WidgetId("mobile_rotate_back")))
        {
            auto& state = Windows::Construction::getConstructionState();
            Windows::Construction::removeConstructionGhosts();
            state.constructionRotation = (state.constructionRotation + (id == WidgetId("rotate") ? 1 : 3)) & 3;
            state.stationCost = GameCommands::kFailure;
            w.invalidate();
            return true;
        }
        if (w.type == WindowType::construction && id == WidgetId("tab_construction") && w.currentTab == 0)
        {
            const auto tracks = companyGetAvailableRailTracks(CompanyManager::getControllingId());
            const auto index = find(w, id);
            const auto& widget = w.widgets[index];
            Dropdown::show(w.x + widget.right + 4, w.y + widget.top, 220, 44, Colour::grey, tracks.size(), 44, 1 << 7);
            for (size_t i = 0; i < tracks.size(); ++i)
            {
                const auto type = tracks[i];
                Dropdown::add(i, (type & 0x80) != 0 ? ObjectManager::get<RoadObject>(type & 0x7F)->name : ObjectManager::get<TrackObject>(type)->name);
            }
            return true;
        }
        if (w.type == WindowType::construction && w.currentTab == 0 && (id == WidgetId("mobile_rotate_back") || id == WidgetId("rotate_90")))
        {
            Windows::Construction::Construction::rotateTouchPreview(w, id == WidgetId("rotate_90") ? 1 : -1);
            return true;
        }
        if (w.type == WindowType::construction && w.currentTab == 0)
        {
            for (size_t i = 0; i < std::size(bridgeIds); ++i)
            {
                if (id == WidgetId(bridgeIds[i]))
                {
                    const auto native = find(w, WidgetId("bridge_dropdown"));
                    w.callOnDropdown(native, WidgetId("bridge_dropdown"), static_cast<int16_t>(i));
                    return true;
                }
            }
        }
        if (w.type == WindowType::construction && w.currentTab == 2 && id == WidgetId("mobile_signal_reverse"))
        {
            const auto index = find(w, WidgetId("single_direction"));
            w.callOnMouseDown(index, WidgetId("single_direction"));
            if (auto* window = WindowManager::find(WindowType::construction))
            {
                window->mobilePage = 2;
                window->invalidate();
            }
            return true;
        }
        if (w.type == WindowType::construction && id == WidgetId("mobile_bridge"))
        {
            if (w.currentTab != 0)
            {
                if (auto* window = activate(w, WidgetId("tab_construction")))
                {
                    window->mobilePage = 1;
                    window->invalidate();
                }
                return true;
            }
            else
            {
                w.mobilePage ^= 1;
            }
            w.invalidate();
            return true;
        }
        if (w.type != WindowType::company)
        {
            return false;
        }
        if (id == WidgetId("tab_finances"))
        {
            w.mobilePage = 0;
            return false;
        }
        if (id == WidgetId("mobile_company_balance"))
        {
            if (auto* window = activate(w, WidgetId("tab_finances")))
            {
                window->mobilePage = 1;
                window->callPrepareDraw();
                window->initScrollWidgets();
                window->scrollAreas[0].contentOffsetX = 0;
            }
            return true;
        }
        if (id == WidgetId("mobile_company_rename"))
        {
            activate(w, WidgetId("caption"));
            return true;
        }
        if (id == WidgetId("mobile_company_primary") || id == WidgetId("mobile_company_secondary"))
        {
            if (CompanyId(w.number) != CompanyManager::getControllingId())
            {
                return true;
            }
            const auto* company = CompanyManager::get(CompanyId(w.number));
            const bool primary = id == WidgetId("mobile_company_primary");
            const auto colours = primary ? 0x7FFFFFFF & ~CompanyManager::competingColourMask(CompanyId(w.number)) : 0x7FFFFFFF;
            Dropdown::showColour(&w, &w.widgets[find(w, id)], colours, primary ? company->mainColours.primary : company->mainColours.secondary, w.getColour(WindowColour::secondary));
            return true;
        }
        if (id == WidgetId("mobile_company_hq"))
        {
            if (auto* window = activate(w, WidgetId("tab_details")))
            {
                activate(*window, WidgetId("build_hq"));
            }
            return true;
        }
        if (id == WidgetId("mobile_company_vehicles"))
        {
            Windows::VehicleList::open(CompanyId(w.number), getGameState().lastVehicleType);
            return true;
        }
        if (id == WidgetId("mobile_company_stations"))
        {
            Windows::StationList::open(CompanyId(w.number), 0);
            return true;
        }
        return false;
    }

    bool dropdown(Window& w, WidgetId id, int16_t item)
    {
        if (w.type == WindowType::construction && id == WidgetId("tab_construction"))
        {
            const auto tracks = companyGetAvailableRailTracks(CompanyManager::getControllingId());
            if (item >= 0 && static_cast<size_t>(item) < tracks.size())
            {
                Windows::Construction::openWithFlags(tracks[item]);
            }
            return true;
        }
        if (w.type != WindowType::company || (id != WidgetId("mobile_company_primary") && id != WidgetId("mobile_company_secondary")))
        {
            return false;
        }
        if (item >= 0 && CompanyId(w.number) == CompanyManager::getControllingId())
        {
            GameCommands::setErrorTitle(StringIds::error_cant_change_colour_scheme);
            GameCommands::ChangeCompanyColourSchemeArgs args{};
            args.companyId = CompanyId(w.number);
            args.colourType = 0;
            args.setColourMode = false;
            args.isPrimary = id == WidgetId("mobile_company_secondary");
            args.value = Dropdown::getItemArgument(item, 2);
            GameCommands::doCommand(args, GameCommands::Flags::apply);
        }
        return true;
    }

    bool draw(Window& w, Gfx::DrawingContext& ctx)
    {
        if (w.type == WindowType::station || w.type == WindowType::industry)
        {
            panel(ctx, 64, 0, w.width - 64, w.height, w.widgets[1].text, FormatArgumentsView(w.widgets[1].textArgs));
            w.draw(ctx); // Native viewport/scroll controls, with touch-sized chrome.
            const auto* skin = ObjectManager::get<InterfaceSkinObject>();
            for (size_t i = 0; i < w.widgets.size(); ++i)
            {
                const auto& widget = w.widgets[i];
                if (widget.hidden)
                {
                    continue;
                }
                if (widget.type == WidgetType::tab)
                {
                    button(ctx, widget, w.isActivated(static_cast<WidgetIndex_t>(i)));
                    uint32_t image = skin->img + InterfaceSkin::ImageIds::toolbar_stations;
                    if (w.type == WindowType::industry)
                    {
                        image = skin->img + (i == 4 ? InterfaceSkin::ImageIds::toolbar_menu_industries : i == 7 ? InterfaceSkin::ImageIds::tab_transported_frame0
                                                                                                                : InterfaceSkin::ImageIds::tab_production_frame0);
                    }
                    else if (i == 5)
                    {
                        image = skin->img + InterfaceSkin::ImageIds::tab_cargo_units_frame0;
                    }
                    else if (i == 6)
                    {
                        image = skin->img + InterfaceSkin::ImageIds::tab_performance_index_frame0;
                    }
                    else if (i >= 7)
                    {
                        constexpr uint32_t icons[] = { InterfaceSkin::ImageIds::vehicle_train_frame_0, InterfaceSkin::ImageIds::vehicle_buses_frame_0, InterfaceSkin::ImageIds::vehicle_trucks_frame_0, InterfaceSkin::ImageIds::vehicle_trams_frame_0, InterfaceSkin::ImageIds::vehicle_aircraft_frame_0, InterfaceSkin::ImageIds::vehicle_ships_frame_0 };
                        image = skin->img + icons[i - 7];
                    }
                    sprite(ctx, { widget.midX(), widget.midY() }, image, 48, 44, i == 4 && w.type == WindowType::station);
                }
                else if (widget.tooltip == StringIds::tooltip_close_window)
                {
                    button(ctx, widget);
                    const auto ink = Colours::getShade(Colour::white, 9);
                    ctx.drawLine({ widget.midX() - 9, widget.midY() - 9 }, { widget.midX() + 9, widget.midY() + 9 }, ink);
                    ctx.drawLine({ widget.midX() - 9, widget.midY() + 9 }, { widget.midX() + 9, widget.midY() - 9 }, ink);
                }
                else if (widget.type == WidgetType::buttonWithImage)
                {
                    button(ctx, widget, w.isActivated(static_cast<WidgetIndex_t>(i)), w.isDisabled(static_cast<WidgetIndex_t>(i)));
                    sprite(ctx, { widget.midX(), widget.midY() }, widget.image, 44, 44);
                }
            }
            const int left = 80, width = w.width - 104;
            if (w.type == WindowType::station)
            {
                auto* station = StationManager::get(StationId(w.number));
                if (!station)
                {
                    return true;
                }
                if (w.currentTab == 0)
                {
                    station->getStatusString(StringManager::getBufferString(StringIds::buffer_1250));
                    wrappedText(ctx, { left, 224 }, width, 70, StringIds::buffer_1250);
                }
                if (w.currentTab <= 1)
                {
                    const int y = w.currentTab == 0 ? 308 : w.height - 96;
                    text(ctx, { left, y }, width, StringIds::mobile_accepts, {}, Colour::yellow);
                    int x = left, rowY = y + 30;
                    for (uint8_t c = 0; c < std::size(station->cargoStats); ++c)
                    {
                        if (const auto* cargo = ObjectManager::get<CargoObject>(c); cargo && station->cargoStats[c].isAccepted())
                        {
                            sprite(ctx, { x + 15, rowY + 12 }, cargo->unitInlineSprite, 24, 24);
                            x += 32;
                            if (x > w.width - 48)
                            {
                                x = left;
                                rowY += 30;
                            }
                        }
                    }
                }
            }
            else
            {
                auto* industry = IndustryManager::get(IndustryId(w.number));
                if (!industry)
                {
                    return true;
                }
                const auto* object = industry->getObject();
                if (w.currentTab == 0)
                {
                    industry->getStatusString(StringManager::getBufferString(StringIds::buffer_1250));
                    wrappedText(ctx, { left, 222 }, width, 58, StringIds::buffer_1250);
                    auto* buffer = StringManager::getBufferString(StringIds::buffer_1250);
                    *buffer = 0;
                    object->getRequiredCargoString(buffer);
                    FormatArguments required{};
                    required.push(*buffer ? StringIds::buffer_1250 : StringIds::touch_building_none);
                    wrappedText(ctx, { left, 294 }, width, 66, StringIds::mobile_industry_requires, required);
                    *buffer = 0;
                    object->getProducedCargoString(buffer);
                    FormatArguments produced{};
                    produced.push(StringIds::buffer_1250);
                    wrappedText(ctx, { left, 366 }, width, 66, StringIds::mobile_industry_produces, produced);
                }
                else if (w.currentTab == 1 || w.currentTab == 2)
                {
                    const int cargoIndex = w.currentTab - 1;
                    const auto* cargo = object->producedCargoType[cargoIndex] == 0xFF ? nullptr : ObjectManager::get<CargoObject>(object->producedCargoType[cargoIndex]);
                    if (cargo)
                    {
                        FormatArguments label{};
                        label.push(cargo->unitsAndCargoName);
                        text(ctx, { left, 56 }, width, StringIds::production_graph_label, label);
                    }
                    const auto* history = cargoIndex == 0 ? industry->producedCargoMonthlyHistory1 : industry->producedCargoMonthlyHistory2;
                    const int count = industry->producedCargoMonthlyHistorySize[cargoIndex];
                    const int graphLeft = left + 112, graphTop = 108, graphBottom = w.height - 58, graphWidth = width - 124;
                    for (int tick = 0; tick <= 5; ++tick)
                    {
                        const int y = graphBottom - tick * (graphBottom - graphTop) / 5;
                        ctx.drawLine({ graphLeft, y }, { graphLeft + graphWidth, y }, Colours::getShade(Colour::grey, 7));
                        FormatArguments value{};
                        value.push<int32_t>(tick * 2550);
                        text(ctx, { left, y - 10 }, 104, StringIds::population_graph_people, value);
                    }
                    for (int i = 1; i < count; ++i)
                    {
                        const int x1 = graphLeft + (i - 1) * graphWidth / std::max(1, count - 1);
                        const int x2 = graphLeft + i * graphWidth / std::max(1, count - 1);
                        ctx.drawLine({ x1, graphBottom - history[i - 1] * (graphBottom - graphTop) / 255 }, { x2, graphBottom - history[i] * (graphBottom - graphTop) / 255 }, Colours::getShade(Colour::yellow, 9));
                    }
                    const int currentMonth = getCurrentYear() * 12 + enumValue(getCurrentMonth());
                    int previousLabelX = -100;
                    for (int i = 0; i < count; ++i)
                    {
                        const int month = currentMonth - (count - 1 - i);
                        const int x = graphLeft + i * graphWidth / std::max(1, count - 1);
                        if ((month % 12 == 0 || i == 0 || i == count - 1) && x - previousLabelX >= 74)
                        {
                            FormatArguments label{};
                            label.push<uint16_t>(month / 12);
                            text(ctx, { x - 35, graphBottom + 14 }, 70, StringIds::population_graph_year, label);
                            previousLabelX = x;
                        }
                    }
                }
                else
                {
                    const bool twoColumns = industry->canReceiveCargo() && industry->canProduceCargo();
                    const int columnWidth = twoColumns ? (width - 24) / 2 : width;
                    const int outputLeft = twoColumns ? left + columnWidth + 24 : left;
                    const auto cargoAmount = [&](int x, int y, uint8_t type, uint32_t amount) {
                        if (type == 0xFF)
                        {
                            return;
                        }
                        if (const auto* cargo = ObjectManager::get<CargoObject>(type))
                        {
                            FormatArguments args{};
                            args.push(amount == 1 ? cargo->unitNameSingular : cargo->unitNamePlural);
                            args.push<uint32_t>(amount);
                            text(ctx, { x, y }, columnWidth, StringIds::black_stringid, args);
                        }
                    };
                    if (industry->canReceiveCargo())
                    {
                        wrappedText(ctx, { left, 56 }, columnWidth, 60, StringIds::received_cargo, {}, Colour::yellow);
                        int y = 122;
                        for (int i = 0; i < 3; ++i)
                        {
                            if (object->requiredCargoType[i] == 0xFF)
                            {
                                continue;
                            }
                            cargoAmount(left, y, object->requiredCargoType[i], industry->receivedCargoQuantityPreviousMonth[i]);
                            y += 32;
                        }
                        wrappedText(ctx, { left, 282 }, columnWidth, 60, StringIds::cargo_awaiting_processing, {}, Colour::yellow);
                        y = 348;
                        for (int i = 0; i < 3; ++i)
                        {
                            if (object->requiredCargoType[i] == 0xFF)
                            {
                                continue;
                            }
                            cargoAmount(left, y, object->requiredCargoType[i], industry->receivedCargoQuantityDailyTotal[i]);
                            y += 32;
                        }
                    }
                    if (industry->canProduceCargo())
                    {
                        wrappedText(ctx, { outputLeft, 56 }, columnWidth, 60, StringIds::produced_cargo, {}, Colour::yellow);
                        int y = 122;
                        for (int i = 0; i < 2; ++i)
                        {
                            if (object->producedCargoType[i] == 0xFF)
                            {
                                continue;
                            }
                            cargoAmount(outputLeft, y, object->producedCargoType[i], industry->producedCargoQuantityPreviousMonth[i]);
                            FormatArguments percent{};
                            percent.push<uint16_t>(industry->producedCargoPercentTransportedPreviousMonth[i]);
                            text(ctx, { outputLeft + 12, y + 28 }, columnWidth - 12, StringIds::production_transported_percent, percent);
                            y += 64;
                        }
                        wrappedText(ctx, { outputLeft, 282 }, columnWidth, 60, StringIds::cargo_awaiting_transport, {}, Colour::yellow);
                        y = 348;
                        for (int i = 0; i < 2; ++i)
                        {
                            if (object->producedCargoType[i] == 0xFF)
                            {
                                continue;
                            }
                            cargoAmount(outputLeft, y, object->producedCargoType[i], industry->outputBuffer[i]);
                            y += 32;
                        }
                    }
                }
            }
            return true;
        }
        if (w.type == WindowType::vehicle)
        {
            panel(ctx, 64, 0, w.width - 64, w.height, StringIds::empty);
            return false; // Keep native full-train content and vehicle commands.
        }

        if (w.type == WindowType::company && w.currentTab == 1 && ToolManager::isToolActive(WindowType::company, w.number))
        {
            w.draw(ctx);
            return true;
        }
        if (w.type == WindowType::industryList && w.currentTab == 1)
        {
            panel(ctx, 0, 0, w.width, w.height, StringIds::title_fund_new_industries);
            w.draw(ctx);
            const auto selected = w.rowHover;
            if (selected >= 0 && selected != 0xFFFF)
            {
                if (const auto* industry = ObjectManager::get<IndustryObject>(selected))
                {
                    text(ctx, { 8, w.height - 104 }, w.width - 16, industry->name);
                    auto* buffer = StringManager::getBufferString(StringIds::buffer_2039);
                    *buffer = 0;
                    industry->getRequiredCargoString(buffer);
                    FormatArguments required{};
                    required.push(StringIds::buffer_2039);
                    text(ctx, { 8, w.height - 72 }, w.width - 16, StringIds::mobile_industry_requires, required, Colour::yellow);
                    *buffer = 0;
                    industry->getProducedCargoString(buffer);
                    FormatArguments produced{};
                    produced.push(StringIds::buffer_2039);
                    text(ctx, { 8, w.height - 40 }, w.width - 16, StringIds::mobile_industry_produces, produced, Colour::yellow);
                }
            }
            return true;
        }
        if (w.type == WindowType::construction && (Windows::Construction::getConstructionState().byte_1136063 & 0xC0) != 0)
        {
            w.draw(ctx);
            for (const auto& widget : w.widgets)
            {
                if (!widget.hidden && (widget.id == WidgetId("rotate") || widget.id == WidgetId("mobile_rotate_back")))
                {
                    button(ctx, widget);
                    sprite(ctx, { widget.midX(), widget.midY() }, ImageIds::rotate_object, 48, 48, false, widget.id == WidgetId("mobile_rotate_back"));
                }
            }
            const auto station = find(w, WidgetId("station"));
            if (station != kWidgetIndexNull)
            {
                panel(ctx, 4, w.height - 170, 452, 58, w.widgets[station].text);
            }
            return true;
        }
        if (w.type == WindowType::terraform && w.currentTab <= 3)
        {
            if (w.currentTab == 3)
            {
                panel(ctx, 0, 0, w.width, w.height, StringIds::title_plant_trees);
            }
            w.draw(ctx);
            if (w.currentTab == 3 && w.rowHover >= 0)
            {
                if (const auto* tree = ObjectManager::get<TreeObject>(w.rowHover))
                {
                    text(ctx, { 8, w.height - 28 }, w.width - 16, tree->name);
                }
            }
            if (w.currentTab != 3)
            {
                const auto id = w.currentTab == 0 ? StringIds::clear_area : w.currentTab == 1 ? StringIds::title_adjust_land
                                                                                              : StringIds::title_adjust_water;
                text(ctx, { 8, w.height - 118 }, 450, id);
            }
            return true;
        }
        if (w.type == WindowType::construction && w.currentTab <= 3 && (Windows::Construction::getConstructionState().byte_1136063 & 0xC0) == 0)
        {
            namespace C = Windows::Construction;
            const auto& state = C::getConstructionState();
            const auto* skin = ObjectManager::get<InterfaceSkinObject>();
            w.draw(ctx);
            const bool road = (state.trackType & 0x80) != 0;
            const uint32_t typeImage = road ? ObjectManager::get<RoadObject>(state.trackType & 0x7F)->image : ObjectManager::get<TrackObject>(state.trackType)->image + TrackObj::ImageIds::kUiPreviewImage0;
            const uint32_t tabImages[] = { typeImage, skin->img + InterfaceSkin::ImageIds::toolbar_stations, ImageIds::tab_object_signals, ImageIds::construction_straight };
            for (int i = 4; i < static_cast<int>(w.widgets.size()); ++i)
            {
                const auto& widget = w.widgets[i];
                if (widget.hidden)
                {
                    continue;
                }
                if (i >= 4 && i <= 7)
                {
                    button(ctx, widget, w.currentTab == i - 4);
                    sprite(ctx, { widget.midX(), widget.midY() }, tabImages[i - 4], 54, 54, i == 5);
                }
                else if (widget.id == WidgetId("mobile_bridge"))
                {
                    button(ctx, widget, w.currentTab == 0 && w.mobilePage == 1);
                    if (state.lastSelectedBridge != 0xFF)
                    {
                        if (const auto* bridge = ObjectManager::get<BridgeObject>(state.lastSelectedBridge))
                        {
                            sprite(ctx, { widget.midX(), widget.midY() }, bridge->image);
                        }
                    }
                }
                else if (widget.id == WidgetId("mobile_rotate_back") || widget.id == WidgetId("rotate_90"))
                {
                    button(ctx, widget);
                    sprite(ctx, { widget.midX(), widget.midY() }, ImageIds::rotate_object, 48, 48, false, widget.id == WidgetId("mobile_rotate_back"));
                }
                else if (widget.type == WidgetType::buttonWithImage && widget.content != Widget::kContentNull)
                {
                    button(ctx, widget, (w.activatedWidgets & (1ULL << i)) != 0, w.isDisabled(i));
                    sprite(ctx, { widget.midX(), widget.midY() }, widget.content & ~Widget::kImageIdColourSet);
                }
                else if (w.currentTab == 2 && (widget.id == WidgetId("both_directions") || widget.id == WidgetId("single_direction") || widget.id == WidgetId("mobile_signal_reverse")))
                {
                    const int direction = widget.id == WidgetId("both_directions") ? 0 : widget.id == WidgetId("single_direction") ? 1
                                                                                                                                   : 2;
                    button(ctx, widget, w.mobilePage == direction);
                    const auto image = ObjectManager::get<TrainSignalObject>(state.lastSelectedSignal)->image;
                    sprite(ctx, { widget.midX() + (direction == 0 ? -12 : 0), widget.midY() }, image + (direction == 2 ? 4 : 0), 32, 48);
                    if (direction == 0)
                    {
                        sprite(ctx, { widget.midX() + 12, widget.midY() }, image + 4, 32, 48);
                    }
                }
                else if (w.currentTab == 0)
                {
                    for (size_t b = 0; b < std::size(bridgeIds); ++b)
                    {
                        if (widget.id != WidgetId(bridgeIds[b]) || state.bridgeList[b] == 0xFF)
                        {
                            continue;
                        }
                        button(ctx, widget, state.lastSelectedBridge == state.bridgeList[b]);
                        const auto* bridge = ObjectManager::get<BridgeObject>(state.bridgeList[b]);
                        sprite(ctx, { widget.midX(), widget.top + 29 }, bridge->image, 100, 46);
                        FormatArguments speed{};
                        speed.push(bridge->maxSpeed);
                        text(ctx, { widget.left + 6, widget.bottom - 27 }, widget.width() - 12, bridge->maxSpeed == kSpeed16Null ? StringIds::unlimited_speed : StringIds::velocity, speed);
                    }
                }
            }
            const StringId type = road ? ObjectManager::get<RoadObject>(state.trackType & 0x7F)->name : ObjectManager::get<TrackObject>(state.trackType)->name;
            panel(ctx, 4, w.height - 170, 452, 58, type);
            const auto cost = w.currentTab == 0 ? state.trackCost : w.currentTab == 1 ? state.stationCost
                : w.currentTab == 2                                                   ? state.signalCost
                                                                                      : state.modCost;
            if (cost != GameCommands::kFailure)
            {
                FormatArguments args{};
                args.push<uint32_t>(cost);
                text(ctx, { 12, w.height - 140 }, 436, StringIds::company_current_loan_value, args, Colour::yellow);
            }
            return true;
        }
        if (companyPage(w))
        {
            drawCompany(w, ctx);
            return true;
        }
        if (!listPage(w))
        {
            return false;
        }
        const bool vehicle = w.type == WindowType::vehicleList;
        const int left = vehicle ? 64 : 0;
        const auto title = w.type == WindowType::messages ? StringIds::mobile_events_title : w.type == WindowType::companyList ? StringIds::companies_plural
            : vehicle && CompanyId(w.number) == CompanyManager::getControllingId()                                             ? StringIds::mobile_owned_trains + w.currentTab
            : w.type == WindowType::stationList && CompanyId(w.number) == CompanyManager::getControllingId()                   ? StringIds::mobile_owned_stations
                                                                                                                               : w.widgets[1].text;
        panel(ctx, left, 0, w.width - left, w.height, title, w.widgets[1].textArgs);
        w.draw(ctx);
        if (vehicle)
        {
            const auto* skin = ObjectManager::get<InterfaceSkinObject>();
            const char* tabs[] = { "tab_trains", "tab_buses", "tab_trucks", "tab_trams", "tab_aircraft", "tab_ships" };
            constexpr uint32_t icons[] = { InterfaceSkin::ImageIds::vehicle_train_frame_0, InterfaceSkin::ImageIds::vehicle_buses_frame_0, InterfaceSkin::ImageIds::vehicle_trucks_frame_0, InterfaceSkin::ImageIds::vehicle_trams_frame_0, InterfaceSkin::ImageIds::vehicle_aircraft_frame_0, InterfaceSkin::ImageIds::vehicle_ships_frame_0 };
            for (int i = 0; i < 6; ++i)
            {
                const auto& widget = w.widgets[find(w, WidgetId(tabs[i]))];
                if (widget.hidden)
                {
                    continue;
                }
                button(ctx, widget, w.currentTab == i);
                sprite(ctx, { widget.midX(), widget.midY() }, Gfx::recolour(skin->img + icons[i], CompanyManager::getPlayerCompanyColour()));
            }
        }
        return true;
    }

    bool drawGraphFrame(Window& w, Gfx::DrawingContext& ctx)
    {
        if (!Ui::isMobileUi() || w.currentTab < 1 || w.currentTab > 5)
        {
            return false;
        }
        panel(ctx, 64, 0, w.width - 64, w.height, w.widgets[1].text, w.widgets[1].textArgs);
        const auto* skin = ObjectManager::get<InterfaceSkinObject>();
        const char* tabs[] = { "tab_performance", "tab_values", "tab_cargo_units", "tab_cargo_distance", "tab_payment_rates" };
        constexpr uint32_t images[] = { InterfaceSkin::ImageIds::tab_performance_index_frame0, InterfaceSkin::ImageIds::tab_production_frame0, InterfaceSkin::ImageIds::tab_cargo_units_frame0, InterfaceSkin::ImageIds::tab_cargo_distance_frame0, InterfaceSkin::ImageIds::tab_cargo_payment_rates };
        constexpr int pages[] = { 1, 4, 2, 3, 5 };
        for (int i = 0; i < 5; ++i)
        {
            const auto& widget = w.widgets[find(w, WidgetId(tabs[i]))];
            button(ctx, widget, w.currentTab == pages[i]);
            sprite(ctx, { widget.midX(), widget.midY() }, skin->img + images[i]);
        }
        return true;
    }

    bool drawScroll(Window& w, Gfx::DrawingContext& ctx, [[maybe_unused]] uint32_t index)
    {
        if (w.type == WindowType::station)
        {
            const auto* station = StationManager::get(StationId(w.number));
            if (!station)
            {
                return true;
            }
            if (w.currentTab >= 3)
            {
                for (int i = 0; i < w.rowCount; ++i)
                {
                    const auto* head = EntityManager::get<Vehicles::VehicleHead>(EntityId(w.rowInfo[i]));
                    if (!head)
                    {
                        continue;
                    }
                    const int y = i * w.rowHeight;
                    FormatArguments name{};
                    name.push(head->ordinalNumber);
                    text(ctx, { 8, y }, w.width - 110, head->name, name, Colour::yellow);
                    drawTrainInline(ctx, Vehicles::Vehicle(*head), { 8, y + 34 });
                }
                return true;
            }
            int y = 0;
            for (uint8_t i = 0; i < std::size(station->cargoStats); ++i)
            {
                const auto& stats = station->cargoStats[i];
                const auto* cargo = ObjectManager::get<CargoObject>(i);
                if (!cargo || (w.currentTab == 1 ? stats.quantity == 0 : stats.empty()))
                {
                    continue;
                }
                sprite(ctx, { 18, y + 14 }, cargo->unitInlineSprite, 24, 24);
                if (w.currentTab == 1)
                {
                    FormatArguments args{};
                    args.push(cargo->unitNamePlural);
                    args.push<uint32_t>(stats.quantity);
                    text(ctx, { 40, y + 2 }, w.width - 140, StringIds::black_stringid, args);
                    y += 36;
                    if (stats.origin != StationId(w.number))
                    {
                        if (const auto* origin = StationManager::get(stats.origin))
                        {
                            FormatArguments name{};
                            name.push(origin->name);
                            name.push(origin->town);
                            text(ctx, { 40, y }, w.width - 140, StringIds::title_station, name);
                        }
                        y += 30;
                    }
                }
                else
                {
                    text(ctx, { 40, y + 2 }, w.width - 240, cargo->name);
                    FormatArguments percent{};
                    percent.push<uint16_t>(stats.rating * 100 / 256);
                    text(ctx, { w.width - 210, y + 2 }, 116, StringIds::station_cargo_rating_percent, percent);
                    y += 30;
                }
            }
            return true;
        }
        if (companyPage(w) && w.currentTab == 3 && w.mobilePage == 1)
        {
            const auto* company = CompanyManager::get(CompanyId(w.number));
            for (int year = 0; year < company->numExpenditureYears; ++year)
            {
                const int x = year * 180;
                FormatArguments yearArgs{};
                yearArgs.push<uint16_t>(getCurrentYear() - year);
                text(ctx, { x + 8, 4 }, 172, StringIds::uint16_raw, yearArgs, Colour::yellow);
                currency48_t total = 0;
                for (size_t row = 0; row < std::size(expenditures); ++row)
                {
                    const currency48_t value = company->expenditures[year][row];
                    total += value;
                    if (value.asInt64() == 0)
                    {
                        continue;
                    }
                    money(ctx, x + 8, 32 + static_cast<int>(row) * 24, 172, StringIds::currency48, value, value.asInt64() < 0 ? Colour::red : Colour::green);
                }
                const int totalY = 32 + static_cast<int>(std::size(expenditures)) * 24;
                const auto separatorColour = Colours::getShade(darkInk(ctx, { x, totalY - 3 }) ? Colour::black : Colour::white, 7);
                ctx.fillRect(x, totalY - 3, x + 179, totalY - 1, separatorColour, Gfx::RectFlags::none);
                money(ctx, x + 8, totalY, 172, StringIds::currency48, total, total.asInt64() < 0 ? Colour::red : Colour::green);
            }
            return true;
        }
        if (!listPage(w))
        {
            return false;
        }
        const auto& rt = ctx.currentRenderTarget();
        if (w.type == WindowType::vehicleList)
        {
            for (int i = 0; i < w.rowCount; ++i)
            {
                const int y = i * 64;
                if (y + 64 < rt.y || y >= rt.y + rt.height)
                {
                    continue;
                }
                const auto* head = EntityManager::get<Vehicles::VehicleHead>(EntityId(w.rowInfo[i]));
                if (!head)
                {
                    continue;
                }
                FormatArguments name{};
                name.push(head->ordinalNumber);
                text(ctx, { 8, y + 1 }, w.width - 90, head->name, name, Colour::yellow);
                auto train = Vehicles::Vehicle(*head);
                drawTrainInline(ctx, train, { 4, y + 34 });
                const auto status = head->getStatus();
                FormatArguments statusArgs{};
                statusArgs.push(status.status1Args);
                text(ctx, { 8, y + 43 }, w.width - 90, status.status1, statusArgs);
            }
            return true;
        }
        if (w.type == WindowType::companyList)
        {
            for (int i = 0; i < w.rowCount; ++i)
            {
                const int y = i * 72;
                if (y + 72 < rt.y || y >= rt.y + rt.height)
                {
                    continue;
                }
                const auto* company = CompanyManager::get(CompanyId(w.rowInfo[i]));
                if (!company || company->empty())
                {
                    continue;
                }
                const auto* competitor = ObjectManager::get<CompetitorObject>(company->competitorId);
                sprite(ctx, { 68, y + 32 }, Gfx::recolour(competitor->images[enumValue(company->ownerEmotion)] + 1, company->mainColours.primary));
                FormatArguments rank{};
                rank.push<uint16_t>(i + 1);
                text(ctx, { 4, y + 24 }, 36, StringIds::uint16_raw, rank);
                text(ctx, { 104, y + 5 }, w.width - 344, company->name);
                FormatArguments rating{};
                rating.push(company->performanceIndex);
                text(ctx, { w.width - 228, y + 5 }, 80, StringIds::player_info_performance, rating);
                text(ctx, { w.width - 144, y + 5 }, 136, getCorporateRatingAsStringId(company->currentRating));
                FormatArguments status{};
                status.skip(sizeof(StringId));
                const auto statusId = CompanyManager::getOwnerStatus(company->id(), status);
                status.rewind();
                status.push(statusId);
                text(ctx, { 104, y + 34 }, w.width - 116, StringIds::wcolour2_stringid, status, Colour::yellow);
            }
            return true;
        }
        if (w.type == WindowType::stationList)
        {
            for (int i = 0; i < w.rowCount; ++i)
            {
                const int y = i * 72;
                if (y + 72 < rt.y || y >= rt.y + rt.height)
                {
                    continue;
                }
                const auto* station = StationManager::get(StationId(w.rowInfo[i]));
                if (!station || station->empty())
                {
                    continue;
                }
                FormatArguments name{};
                name.push(station->name);
                name.push<uint16_t>(enumValue(station->town));
                name.push<uint16_t>(getTransportIconsFromStationFlags(station->flags));
                text(ctx, { 8, y + 2 }, w.width - 24, StringIds::stringid_stringid, name);
                text(ctx, { 8, y + 34 }, 86, StringIds::mobile_accepts, {}, Colour::yellow);
                int acceptedX = 94;
                for (uint8_t c = 0; c < std::size(station->cargoStats); ++c)
                {
                    const auto* cargo = ObjectManager::get<CargoObject>(c);
                    if (cargo && station->cargoStats[c].isAccepted())
                    {
                        sprite(ctx, { acceptedX + 10, y + 46 }, cargo->unitInlineSprite, 20, 20);
                        acceptedX += 22;
                    }
                }
                const int waitingX = std::max(acceptedX + 8, w.width / 2);
                text(ctx, { waitingX, y + 34 }, 92, StringIds::mobile_waiting, {}, Colour::yellow);
                int x = waitingX + 94;
                for (uint8_t c = 0; c < std::size(station->cargoStats); ++c)
                {
                    const auto* cargo = ObjectManager::get<CargoObject>(c);
                    if (!cargo || !station->cargoStats[c].quantity)
                    {
                        continue;
                    }
                    sprite(ctx, { x + 10, y + 46 }, cargo->unitInlineSprite, 20, 20);
                    x += 22;
                    FormatArguments quantity{};
                    quantity.push<uint32_t>(station->cargoStats[c].quantity);
                    text(ctx, { x, y + 34 }, 64, StringIds::int_32, quantity);
                    x += 64;
                }
            }
            return true;
        }
        if (w.type == WindowType::messages)
        {
            const int count = MessageManager::getNumMessages();
            for (int row = 0; row < count; ++row)
            {
                const int y = row * 64;
                if (y + 64 < rt.y || y >= rt.y + rt.height)
                {
                    continue;
                }
                const auto* message = MessageManager::get(MessageId(count - row - 1));
                const auto when = calcDate(message->date);
                FormatArguments date{};
                date.push<uint16_t>(when.day);
                date.push<StringId>(StringIds::month_short_january + enumValue(when.month));
                date.push<uint16_t>(when.year);
                text(ctx, { 8, y + 2 }, w.width - 28, StringIds::mobile_short_date, date, Colour::yellow);
                auto* buffer = StringManager::getBufferString(StringIds::buffer_2039);
                StringManager::locoStrcpyS(buffer, 512, message->messageString, sizeof(message->messageString));
                text(ctx, { 8, y + 28 }, w.width - 28, StringIds::buffer_2039, {}, Colour::green);
            }
            return true;
        }
        return false;
    }
}
