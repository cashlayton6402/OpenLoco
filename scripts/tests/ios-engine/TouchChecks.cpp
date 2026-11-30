#include "EngineSession.h"
#include "GameTouch.h"
#include <OpenLoco/Config.h>
#include <OpenLoco/Date.h>
#include <OpenLoco/Entities/EntityManager.h>
#include <OpenLoco/Game.h>
#include <OpenLoco/GameCommands/GameCommands.h>
#include <OpenLoco/Graphics/Gfx.h>
#include <OpenLoco/Graphics/RenderTarget.h>
#include <OpenLoco/Graphics/SoftwareDrawingEngine.h>
#include <OpenLoco/Gui.h>
#include <OpenLoco/Input.h>
#include <OpenLoco/Localisation/Formatting.h>
#include <OpenLoco/Map/MapSelection.h>
#include <OpenLoco/Map/StationElement.h>
#include <OpenLoco/Map/SurfaceElement.h>
#include <OpenLoco/Map/TileManager.h>
#include <OpenLoco/Objects/IndustryObject.h>
#include <OpenLoco/Objects/ObjectManager.h>
#include <OpenLoco/Objects/RoadObject.h>
#include <OpenLoco/Objects/TrackObject.h>
#include <OpenLoco/Objects/VehicleObject.h>
#include <OpenLoco/SceneManager.h>
#include <OpenLoco/Ui.h>
#include <OpenLoco/Ui/Dropdown.h>
#include <OpenLoco/Ui/ToolManager.h>
#include <OpenLoco/Ui/ViewportInteraction.h>
#include <OpenLoco/Ui/WindowManager.h>
#include <OpenLoco/Ui/Windows/Construction/Construction.h>
#include <OpenLoco/Vehicles/Vehicle.h>
#include <OpenLoco/Vehicles/VehicleManager.h>
#include <OpenLoco/Viewport.hpp>
#include <OpenLoco/World/Company.h>
#include <OpenLoco/World/CompanyManager.h>
#include <SDL3/SDL.h>
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string_view>

namespace
{
    using namespace OpenLoco;
    using namespace OpenLoco::Ui;
    void check(bool value, const char* message)
    {
        if (!value)
        {
            throw std::runtime_error(message);
        }
    }
    void ticks(App::EngineSession& engine, int count = 3)
    {
        for (int i = 0; i < count; ++i)
        {
            SDL_Delay(32);
            engine.tick();
        }
    }
    void screenshot(const fs::path& output)
    {
        const auto& image = Gfx::getDrawingEngine().getScreenRT();
        auto* surface = SDL_CreateSurfaceFrom(image.width, image.height, SDL_PIXELFORMAT_INDEX8, image.bits, image.width + image.pitch);
        check(surface != nullptr, "Read Mobile engine frame");
        check(SDL_SetSurfacePalette(surface, Gfx::getDrawingEngine().getPalette()), "Apply engine palette");
        check(SDL_SavePNG(surface, output.string().c_str()), "Save Mobile UI evidence");
        SDL_DestroySurface(surface);
    }
    Ios::TouchPoint widgetPoint(WindowType type, WidgetId id)
    {
        auto* window = WindowManager::find(type);
        check(window != nullptr, "Touch regression window exists");
        for (const auto& widget : window->widgets)
        {
            if (widget.id == id && widget.type != WidgetType::empty && !widget.hidden)
            {
                return { static_cast<float>(window->x + widget.midX()), static_cast<float>(window->y + widget.midY()) };
            }
        }
        throw std::runtime_error("Touch regression widget missing");
    }
    void finger(App::GameTouch& touch, uint32_t type, Ios::TouchPoint point, uint64_t id = 1)
    {
        SDL_Event event{};
        event.type = type;
        event.tfinger.fingerID = id;
        event.tfinger.x = point.x / 1024;
        event.tfinger.y = point.y / 768;
        check(touch.event(event), "Route raw finger event");
    }
    void queueTap(App::GameTouch& touch, Ios::TouchPoint point)
    {
        finger(touch, SDL_EVENT_FINGER_DOWN, point);
        finger(touch, SDL_EVENT_FINGER_UP, point);
    }
    void tap(App::EngineSession& engine, App::GameTouch& touch, WindowType type, WidgetId id)
    {
        queueTap(touch, widgetPoint(type, id));
        ticks(engine);
    }
    Ios::TouchPoint row(int index)
    {
        auto* dropdown = WindowManager::find(WindowType::dropdown);
        check(dropdown != nullptr, "Tap keeps dropdown open");
        for (int y = dropdown->y; y < dropdown->y + dropdown->height; ++y)
        {
            auto item = Dropdown::dropdownIndexFromPoint(dropdown, dropdown->x + 10, y);
            if (item && *item == index)
            {
                return { static_cast<float>(dropdown->x + 10), static_cast<float>(y + 3) };
            }
        }
        throw std::runtime_error("Dropdown row missing");
    }

    Ios::TouchPoint paletteCell(int index)
    {
        auto* dropdown = WindowManager::find(WindowType::dropdown);
        check(dropdown != nullptr, "Colour palette exists");
        for (int y = dropdown->y + 2; y < dropdown->y + dropdown->height - 2; y += 2)
        {
            for (int x = dropdown->x + 2; x < dropdown->x + dropdown->width - 2; x += 2)
            {
                if (const auto item = Dropdown::dropdownIndexFromPoint(dropdown, x, y); item && *item == index)
                {
                    return { static_cast<float>(x + 3), static_cast<float>(y + 3) };
                }
            }
        }
        throw std::runtime_error("Colour palette item missing");
    }

    void appearance(App::EngineSession& engine, App::GameTouch& touch, int colour, int opacityRow)
    {
        tap(engine, touch, WindowType::options, WidgetId("mobile_menu_colour"));
        queueTap(touch, paletteCell(colour));
        ticks(engine);
        tap(engine, touch, WindowType::options, WidgetId("mobile_menu_opacity_btn"));
        queueTap(touch, row(opacityRow));
        ticks(engine);
    }
    struct ModalFeed
    {
        App::GameTouch* touch;
        SDL_Window* window;
        bool save;
        int stage = 0, frames = 0;
        static void pump(void* context)
        {
            auto& self = *static_cast<ModalFeed*>(context);
            check(++self.frames < 240, "Touch save dialog must not hang");
            if (WindowManager::find(WindowType::fileBrowserPrompt) != nullptr)
            {
                if (self.stage == 0)
                {
                    check(SDL_TextInputActive(self.window), "File name focuses the software keyboard");
                    // Dismiss it as a user can, then tap the same textbox to reopen.
                    SDL_StopTextInput(self.window);
                    queueTap(*self.touch, widgetPoint(WindowType::fileBrowserPrompt, WidgetId("text_filename")));
                    self.stage = 1;
                }
                else if (self.stage == 1)
                {
                    check(SDL_TextInputActive(self.window), "Tapping an already-focused textbox reopens the keyboard");
                    queueTap(*self.touch, widgetPoint(WindowType::fileBrowserPrompt, self.save ? WidgetId("ok_button") : WidgetId("close_button")));
                    self.stage = 2;
                }
            }
            self.touch->process();
        }
    };

    size_t transportCount()
    {
        size_t result = 0;
        for (int16_t y = 0; y < World::kMapRows; ++y)
        {
            for (int16_t x = 0; x < World::kMapColumns; ++x)
            {
                for (const auto& element : World::TileManager::get(World::TilePos2{ x, y }))
                {
                    if (!element.isGhost() && (element.type() == World::ElementType::track || element.type() == World::ElementType::road))
                    {
                        ++result;
                    }
                }
            }
        }
        return result;
    }

    void terrainChecks(App::EngineSession& engine, App::GameTouch& touch, const fs::path& evidence)
    {
        namespace Terraform = Windows::Terraform;
        Windows::Terraform::openAdjustLand();
        ticks(engine);
        for (int i = 0; Terraform::mobileAreaSize() > 1 && i < 10; ++i)
        {
            tap(engine, touch, WindowType::topToolbar, WidgetId("mobile_area_less"));
        }
        tap(engine, touch, WindowType::topToolbar, WidgetId("mobile_area_more"));
        check(Terraform::mobileAreaSize() == 2, "Area increase enlarges the land brush");
        tap(engine, touch, WindowType::topToolbar, WidgetId("mobile_area_less"));
        check(Terraform::mobileAreaSize() == 1, "Area decrease restores a single tile");
        Ios::TouchPoint target{};
        World::Pos2 position{};
        bool found = false;
        for (int y = 240; y < 520 && !found; y += 24)
        {
            for (int x = 280; x < 800 && !found; x += 32)
            {
                const auto loc = ViewportInteraction::getSurfaceLocFromUi({ x, y });
                if (!loc || WindowManager::findAt(x, y)->type != WindowType::main)
                {
                    continue;
                }
                const auto tile = World::TileManager::get(loc->first);
                const auto* surface = tile.surface();
                if (!surface || surface->slope() != 0 || surface->water() != 0 || surface->isIndustrial())
                {
                    continue;
                }
                bool empty = true;
                for (const auto& element : tile)
                {
                    if (element.type() != World::ElementType::surface)
                    {
                        empty = false;
                    }
                }
                if (!empty)
                {
                    continue;
                }
                target = { static_cast<float>(x), static_cast<float>(y) };
                position = loc->first;
                found = true;
            }
        }
        check(found, "Find a bare flat tile for real terrain commands");
        const auto height = World::TileManager::get(position).surface()->baseZ();
        const auto cash = CompanyManager::getPlayerCompany()->cash.asInt64();
        tap(engine, touch, WindowType::topToolbar, WidgetId("mobile_corner_all"));
        queueTap(touch, target);
        ticks(engine);
        check(Ui::hasTouchBuildPreview(), "Terrain tap selects a target");
        check(World::TileManager::get(position).surface()->baseZ() == height && CompanyManager::getPlayerCompany()->cash.asInt64() == cash, "Selecting land neither changes terrain nor charges money");
        screenshot(evidence / "mobile-land-selection.png");
        tap(engine, touch, WindowType::topToolbar, WidgetId("mobile_raise"));
        check(World::TileManager::get(position).surface()->baseZ() > height, "Dedicated Raise applies the native land command");
        tap(engine, touch, WindowType::topToolbar, WidgetId("mobile_lower"));
        check(World::TileManager::get(position).surface()->baseZ() == height, "Dedicated Lower returns the tile to its original height");
        const char* corners[] = { "mobile_corner_top", "mobile_corner_right", "mobile_corner_bottom", "mobile_corner_left" };
        for (int corner = 0; corner < 4; ++corner)
        {
            tap(engine, touch, WindowType::topToolbar, WidgetId(corners[corner]));
            queueTap(touch, target);
            ticks(engine);
            tap(engine, touch, WindowType::topToolbar, WidgetId("mobile_raise"));
            const auto slope = World::TileManager::get(position).surface()->slopeCorners();
            check(slope != 0 && (slope & (slope - 1)) == 0, "Corner Raise changes one corner of the selected tile");
            tap(engine, touch, WindowType::topToolbar, WidgetId("mobile_lower"));
            check(World::TileManager::get(position).surface()->slope() == 0, "Corner Lower restores a flat tile");
        }
        finger(touch, SDL_EVENT_FINGER_DOWN, target);
        finger(touch, SDL_EVENT_FINGER_MOTION, { target.x + 40, target.y });
        finger(touch, SDL_EVENT_FINGER_UP, { target.x + 40, target.y });
        ticks(engine);
        check(!Ui::hasTouchBuildPreview(), "Panning invalidates the terrain target");
        const auto afterPanCash = CompanyManager::getPlayerCompany()->cash.asInt64();
        tap(engine, touch, WindowType::topToolbar, WidgetId("mobile_raise"));
        check(CompanyManager::getPlayerCompany()->cash.asInt64() == afterPanCash, "Raise cannot act on a stale target after panning");
        WindowManager::closeAllFloatingWindows();
        std::cout << "PASS terrain selection, explicit raise/lower, brush size, all four corners, and pan cancellation\n";
    }
    void construction(App::EngineSession& engine, App::GameTouch& touch, bool road, const fs::path& evidence = {})
    {
        namespace Construction = Ui::Windows::Construction;
        uint8_t object = 0;
        while (object < 8 && (road ? ObjectManager::get<RoadObject>(object) == nullptr : ObjectManager::get<TrackObject>(object) == nullptr))
        {
            ++object;
        }
        check(object < 8, "Construction object available");
        Construction::openWithFlags(object | (road ? 0x80 : 0));
        ticks(engine);
        check(ToolManager::isToolActive(WindowType::construction), "Initial placement tool active");
        const auto before = transportCount();
        const auto cash = CompanyManager::getPlayerCompany()->cash.asInt64();
        Ios::TouchPoint preview{};
        int validPreviews = 0;
        for (int y = 280; y < 700 && validPreviews < 2; y += 70)
        {
            for (int x = 260; x < 900 && validPreviews < 2; x += 80)
            {
                auto* hit = WindowManager::findAt(x, y);
                if (hit == nullptr || hit->type != WindowType::main)
                {
                    continue;
                }
                preview = { static_cast<float>(x), static_cast<float>(y) };
                queueTap(touch, preview);
                ticks(engine, 2);
                check(transportCount() == before, "Moving the construction preview must not build anywhere");
                check(CompanyManager::getPlayerCompany()->cash.asInt64() == cash, "Preview must not charge the company");
                const auto& state = Construction::getConstructionState();
                if (Construction::Common::hasGhostVisibilityFlag(Construction::GhostVisibilityFlags::track)
                    && state.trackCost != GameCommands::kFailure)
                {
                    ++validPreviews;
                }
            }
        }
        check(validPreviews == 2, "Two different valid construction previews rendered");
        for (const float delta : { 30.0f, -30.0f })
        {
            finger(touch, SDL_EVENT_FINGER_DOWN, preview);
            finger(touch, SDL_EVENT_FINGER_MOTION, { preview.x + delta, preview.y });
            finger(touch, SDL_EVENT_FINGER_UP, { preview.x + delta, preview.y });
            ticks(engine, 2);
        }
        check(transportCount() == before, "Panning with the placement tool active must not build");
        check(!Construction::Common::hasGhostVisibilityFlag(Construction::GhostVisibilityFlags::track), "Panning clears the old ghost as well as its confirmation");
        queueTap(touch, preview);
        ticks(engine, 2);
        check(transportCount() == before, "Panning invalidates the earlier confirmation");
        queueTap(touch, preview);
        ticks(engine);
        if (Ui::isMobileUi())
        {
            check(transportCount() == before, "Repeated Mobile map taps never build");
            if (!evidence.empty())
            {
                screenshot(evidence / (road ? "mobile-road-preview.png" : "mobile-track-preview.png"));
            }
            tap(engine, touch, WindowType::topToolbar, WidgetId("mobile_build"));
            ticks(engine);
        }
        check(transportCount() > before, "Confirm the preview to place actual track/road");
        check(CompanyManager::getPlayerCompany()->cash.asInt64() < cash, "Confirmed placement pays actual construction cost");
        if (Ui::isMobileUi())
        {
            std::vector<World::Pos3> stationRail;
            if (!road)
            {
                for (int i = 0; i < 4; ++i)
                {
                    const auto& state = Construction::getConstructionState();
                    stationRail.emplace_back(state.x, state.y, state.constructionZ);
                    // Give the isolated fixture a level five-module station bed.
                    // Fractional zoom can select a different hillside from the native
                    // zoom fixture; a slope failure is not an auto-advance failure.
                    auto* surface = World::TileManager::get(World::Pos2{ state.x, state.y }).surface();
                    surface->setBaseZ(state.constructionZ / World::kSmallZStep);
                    surface->setClearZ(state.constructionZ / World::kSmallZStep);
                    surface->setSlope(0);
                    surface->setWater(0);
                    const auto rails = transportCount();
                    auto* main = WindowManager::getMainWindow();
                    if (i == 0)
                    {
                        // Put the next section close to the screen edge, then build
                        // through the real toolbar rather than calling camera follow directly.
                        const auto* vp = main->viewports[0];
                        const auto map = World::gameToScreen(stationRail.back(), WindowManager::getCurrentRotation());
                        main->viewportConfigurations[0].savedViewX = map.x - static_cast<int>((Ui::width() - 40 - vp->x) * vp->zoom.applyTo(1) * vp->smoothScale);
                        main->viewportsUpdatePosition();
                    }
                    tap(engine, touch, WindowType::topToolbar, WidgetId("mobile_build"));
                    check(transportCount() == rails + 1, "Create each real rail in the five-module station fixture");
                    if (i == 0)
                    {
                        const auto& nextState = Construction::getConstructionState();
                        const auto point = main->viewports[0]->viewportToWindow(World::gameToScreen(World::Pos3{ nextState.x, nextState.y, nextState.constructionZ }, WindowManager::getCurrentRotation()));
                        check(point.x > 100 && point.x < Ui::width() - 100 && point.y > 100 && point.y < Ui::height() - 100, "Construction camera follows the next rail away from the screen edge");
                        screenshot(evidence / "mobile-build-camera-follow.png");
                    }
                }
            }
            for (const bool signal : { false, true })
            {
                if (road && signal)
                {
                    continue;
                }
                if (signal)
                {
                    // Stations and signals cannot occupy the same rail piece.
                    WindowManager::close(WindowType::construction);
                    Construction::openWithFlags(object);
                    ticks(engine);
                    bool fresh = false;
                    for (int y = 360; y < 680 && !fresh; y += 60)
                    {
                        for (int x = 300; x < 880 && !fresh; x += 80)
                        {
                            queueTap(touch, { static_cast<float>(x), static_cast<float>(y) });
                            ticks(engine, 2);
                            fresh = Construction::Common::hasGhostVisibilityFlag(Construction::GhostVisibilityFlags::track)
                                && Construction::getConstructionState().trackCost != GameCommands::kFailure;
                            if (fresh)
                            {
                                preview = { static_cast<float>(x), static_cast<float>(y) };
                            }
                        }
                    }
                    check(fresh, "Fresh rail preview for signals");
                    tap(engine, touch, WindowType::topToolbar, WidgetId("mobile_build"));
                    ticks(engine);
                }
                tap(engine, touch, WindowType::construction, WidgetId(signal ? "tab_signal" : "tab_station"));
                const auto startCash = CompanyManager::getPlayerCompany()->cash.asInt64();
                const auto flag = signal ? Construction::GhostVisibilityFlags::signal : Construction::GhostVisibilityFlags::station;
                if (!road && !signal && stationRail.size() > 1)
                {
                    const auto point = WindowManager::getMainWindow()->viewports[0]->viewportToWindow(World::gameToScreen(stationRail[1] + World::Pos3{ 16, 16, 0 }, WindowManager::getCurrentRotation()));
                    queueTap(touch, { static_cast<float>(point.x), static_cast<float>(point.y) });
                    ticks(engine);
                }
                bool found = !road && !signal && Construction::Common::hasGhostVisibilityFlag(flag);
                Ios::TouchPoint chosen{};
                for (int dy = -12; dy <= 12 && !found; dy += 4)
                {
                    for (int dx = -16; dx <= 16 && !found; dx += 4)
                    {
                        queueTap(touch, { preview.x + dx, preview.y + dy });
                        ticks(engine, 2);
                        check(CompanyManager::getPlayerCompany()->cash.asInt64() == startCash, "Station/signal preview spends nothing");
                        const auto& state = Construction::getConstructionState();
                        found = Construction::Common::hasGhostVisibilityFlag(flag) && (signal ? state.signalCost : state.stationCost) != GameCommands::kFailure;
                        if (found)
                        {
                            chosen = { preview.x + dx, preview.y + dy };
                        }
                    }
                }
                check(found, signal ? "Signal ghost is visible" : "Station ghost is visible");
                if (signal)
                {
                    const auto* signalWindow = WindowManager::find(WindowType::construction);
                    for (const auto id : { WidgetId("auto_mode"), WidgetId("step_label"), WidgetId("step_value"), WidgetId("step_decrease"), WidgetId("step_increase") })
                    {
                        const auto widget = std::find_if(signalWindow->widgets.begin(), signalWindow->widgets.end(), [&](const auto& w) { return w.id == id; });
                        check(widget != signalWindow->widgets.end() && widget->bottom <= signalWindow->height - 182, "Signal repeat/step controls leave a clear gap above construction information");
                    }
                    const auto anchor = Construction::getConstructionState().signalGhostPos;
                    const bool alternative = Construction::getConstructionState().signalList[1] != 0xFF;
                    tap(engine, touch, WindowType::construction, WidgetId("signal_dropdown"));
                    queueTap(touch, row(alternative ? 1 : 0));
                    ticks(engine);
                    check(Construction::Common::hasGhostVisibilityFlag(flag) && Construction::getConstructionState().signalGhostPos == anchor, "Changing signal type preserves and revalidates its rail anchor");
                    const std::pair<const char*, uint16_t> directions[] = { { "single_direction", 0x8000 }, { "mobile_signal_reverse", 0x4000 }, { "both_directions", 0xC000 } };
                    for (const auto& [id, sides] : directions)
                    {
                        tap(engine, touch, WindowType::construction, WidgetId(id));
                        queueTap(touch, chosen);
                        ticks(engine);
                        check(Construction::Common::hasGhostVisibilityFlag(flag) && Construction::getConstructionState().signalGhostSides == sides, "Signal buttons choose forward, reverse and bidirectional ghosts");
                        check(CompanyManager::getPlayerCompany()->cash.asInt64() == startCash, "Changing signal direction never purchases a signal");
                    }
                }
                if (!evidence.empty())
                {
                    screenshot(evidence / (signal ? "mobile-signal-preview.png" : road ? "mobile-road-station-preview.png"
                                                                                       : "mobile-rail-station-preview.png"));
                }
                if (!signal)
                {
                    auto* main = WindowManager::getMainWindow();
                    const auto camera = main->viewportConfigurations[0];
                    const auto windowFlags = main->flags;
                    const auto viewport = *main->viewports[0];
                    main->viewportZoomSet(ZoomLevel::full, false);
                    main->viewportCentreOnTile(Construction::getConstructionState().stationGhostPos);
                    main->flags &= ~WindowFlags::scrollingToLocation;
                    main->viewportsUpdatePosition();
                    for (bool catchment : { false, true })
                    {
                        if (catchment)
                        {
                            World::setMapSelectionFlags(World::MapSelectionFlags::catchmentArea);
                        }
                        else
                        {
                            World::resetMapSelectionFlag(World::MapSelectionFlags::catchmentArea);
                        }
                        const auto started = std::chrono::steady_clock::now();
                        for (int frame = 0; frame < 20; ++frame)
                        {
                            Gfx::render(0, 0, Ui::width(), Ui::height());
                        }
                        const auto elapsed = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - started).count();
                        std::cout << "TIMING " << (road ? "road" : "rail") << " station catchment=" << catchment << " full-render-ms=" << elapsed / 20 << '\n';
                    }
                    screenshot(evidence / (road ? "mobile-road-catchment-closeup.png" : "mobile-rail-catchment-closeup.png"));
                    *main->viewports[0] = viewport;
                    main->viewportConfigurations[0] = camera;
                    main->flags = windowFlags;
                    main->viewportsUpdatePosition();
                }
                tap(engine, touch, WindowType::topToolbar, WidgetId("mobile_build"));
                ticks(engine);
                check(CompanyManager::getPlayerCompany()->cash.asInt64() < startCash, "Explicit Build places station/signal and pays cost");
                if (!road && !signal)
                {
                    const auto countStations = []() {
                        int count = 0;
                        for (int16_t y = 0; y < World::kMapRows; ++y)
                        {
                            for (int16_t x = 0; x < World::kMapColumns; ++x)
                            {
                                for (const auto& element : World::TileManager::get(World::TilePos2{ x, y }))
                                {
                                    const auto* station = element.as<World::StationElement>();
                                    count += station && !station->isGhost();
                                }
                            }
                        }
                        return count;
                    };
                    const int first = countStations();
                    for (int i = 0; i < 4; ++i)
                    {
                        std::cerr << "CHECK station chain i=" << i << " stations=" << countStations() << " ready=" << Ui::hasTouchBuildPreview() << " ghost=" << Construction::Common::hasGhostVisibilityFlag(flag) << " cost=" << Construction::getConstructionState().stationCost << "\n";
                        if (!Ui::hasTouchBuildPreview())
                        {
                            screenshot(evidence / "station-chain-failure.png");
                        }
                        check(Ui::hasTouchBuildPreview(), "Next station module is previewed without another map contact");
                        tap(engine, touch, WindowType::topToolbar, WidgetId("mobile_build"));
                        check(countStations() == first + i + 1, "Each repeated Build places exactly one station module");
                    }
                    check(!Ui::hasTouchBuildPreview(), "Station advance stops when both connected ends are exhausted");
                    screenshot(evidence / "mobile-station-chain.png");
                }
            }
        }
        if (Ui::isMobileUi())
        {
            tap(engine, touch, WindowType::topToolbar, WidgetId("mobile_cancel"));
        }
        else
        {
            tap(engine, touch, WindowType::construction, WidgetId("close_button"));
        }
        std::cout << "PASS " << (road ? "road" : "track") << " preview, relocation without build/payment, and same-location confirmation\n";
    }
}

void runTouchChecks(OpenLoco::App::EngineSession& engine, SDL_Window* window, const fs::path& user)
{
    using namespace OpenLoco;
    using namespace OpenLoco::Ui;
    App::GameTouch touch;
    touch.attach(window);
    try
    {
        // Complete/dismiss the scenario's owner naming prompt through raw taps.
        if (WindowManager::find(WindowType::textInput))
        {
            tap(engine, touch, WindowType::textInput, WidgetId("input"));
            check(SDL_TextInputActive(window), "Owner textbox brings up keyboard");
            tap(engine, touch, WindowType::textInput, WidgetId("close"));
            check(!SDL_TextInputActive(window), "Closing text dialog hides keyboard");
        }
        WindowManager::closeAllFloatingWindows();
        Windows::BuildVehicle::openByType(VehicleType::train);
        ticks(engine);
        auto* build = WindowManager::find(WindowType::buildVehicle);
        auto oldTab = build->currentTab;
        tap(engine, touch, WindowType::buildVehicle, WidgetId("tab_build_new_buses"));
        check(WindowManager::find(WindowType::buildVehicle)->currentTab != oldTab, "Tap switches vehicle tabs");
        oldTab = WindowManager::find(WindowType::buildVehicle)->currentTab;
        tap(engine, touch, WindowType::buildVehicle, WidgetId("tab_build_new_trucks"));
        check(WindowManager::find(WindowType::buildVehicle)->currentTab != oldTab, "Tap switches to truck purchases");
        tap(engine, touch, WindowType::buildVehicle, WidgetId("close_button"));
        check(!WindowManager::find(WindowType::buildVehicle), "Tap closes build-vehicle window");
        Windows::StationList::open(CompanyManager::getControllingId());
        ticks(engine);
        tap(engine, touch, WindowType::stationList, WidgetId("tab_rail_stations"));
        check(WindowManager::find(WindowType::stationList)->currentTab == 1, "Tap switches station filters");
        tap(engine, touch, WindowType::stationList, WidgetId("close_button"));
        check(!WindowManager::find(WindowType::stationList), "Tap closes station-list window");
        std::cout << "PASS raw-touch vehicle tabs, station tabs and window close buttons\n";

        tap(engine, touch, WindowType::topToolbar, WidgetId("loadsave_menu"));
        check(Input::state() == Input::State::dropdownActive && !WindowManager::find(WindowType::fileBrowserPrompt), "First toolbar tap must not activate default Save");
        queueTap(touch, row(4));
        ticks(engine);
        check(WindowManager::find(WindowType::options) != nullptr, "Choose Options instead of default Save");
        tap(engine, touch, WindowType::options, WidgetId("close_button"));
        check(!WindowManager::find(WindowType::options), "Close options after tap selection");
        std::cout << "PASS toolbar tap opens menu and selects Options without opening Save\n";

        for (bool save : { false, true })
        {
            tap(engine, touch, WindowType::topToolbar, WidgetId("loadsave_menu"));
            ModalFeed feed{ &touch, window, save };
            Input::setTouchInputHook(ModalFeed::pump, &feed);
            queueTap(touch, row(1));
            ticks(engine);
            check(feed.stage == 2 && !WindowManager::find(WindowType::fileBrowserPrompt), "Save modal exits through its touch controls");
            check(!SDL_TextInputActive(window), "Save/Cancel hides the keyboard");
            touch.attach(window);
        }
        bool saved = false;
        for (const auto& entry : fs::directory_iterator(user / "save"))
        {
            saved |= entry.path().extension() == ".SV5";
        }
        check(saved, "Touch menu Save writes an actual game file");
        std::cout << "PASS nested Save dialog, filename keyboard reopening, Cancel and actual Save\n";

        auto* main = WindowManager::getMainWindow();
        const auto beforeX = main->viewportConfigurations[0].savedViewX;
        finger(touch, SDL_EVENT_FINGER_DOWN, { 520, 400 });
        finger(touch, SDL_EVENT_FINGER_MOTION, { 580, 400 });
        finger(touch, SDL_EVENT_FINGER_UP, { 580, 400 });
        ticks(engine);
        check(main->viewportConfigurations[0].savedViewX < beforeX, "Drag pans the map with the finger");
        main->viewportZoomOut(false);
        const auto zoom = main->viewports[0]->zoom;
        const auto viewWidth = main->viewports[0]->viewWidth;
        finger(touch, SDL_EVENT_FINGER_DOWN, { 400, 400 }, 10);
        finger(touch, SDL_EVENT_FINGER_DOWN, { 500, 400 }, 11);
        finger(touch, SDL_EVENT_FINGER_MOTION, { 550, 400 }, 11);
        finger(touch, SDL_EVENT_FINGER_UP, { 550, 400 }, 11);
        finger(touch, SDL_EVENT_FINGER_UP, { 400, 400 }, 10);
        ticks(engine);
        check(main->viewports[0]->viewWidth < viewWidth, "Pinch out zooms in");
        main->viewportZoomSet(zoom, false);
        ticks(engine);
        finger(touch, SDL_EVENT_FINGER_DOWN, { 400, 400 }, 10);
        finger(touch, SDL_EVENT_FINGER_DOWN, { 500, 400 }, 11);
        for (int i = 1; i <= 12; ++i)
        {
            const auto before = main->viewports[0]->viewWidth;
            finger(touch, SDL_EVENT_FINGER_MOTION, { 500.0f + i, 400 }, 11);
            ticks(engine, 1);
            const auto after = main->viewports[0]->viewWidth;
            check(after < before && after > before * 0.95f, "Slow pinch changes the view by small increments without a native zoom jump");
            const Point point{ 450, 400 };
            const auto projected = main->viewports[0]->windowToViewport(point);
            const auto roundtrip = main->viewports[0]->viewportToWindow(projected);
            check(std::abs(roundtrip.x - point.x) <= 1 && std::abs(roundtrip.y - point.y) <= 1, "Fractional zoom uses consistent rendering and hit-test transforms");
            if (i == 6 || i == 12)
            {
                screenshot(user / (i == 6 ? "smooth-pinch-middle.png" : "smooth-pinch-end.png"));
            }
        }
        finger(touch, SDL_EVENT_FINGER_UP, { 512, 400 }, 11);
        finger(touch, SDL_EVENT_FINGER_UP, { 400, 400 }, 10);
        ticks(engine);
        screenshot(user / "smooth-pinch-released.png");
        std::cout << "PASS continuous slow pinch, release persistence and coordinate transforms\n";
        std::cout << "PASS raw-touch viewport drag and two-finger zoom\n";
        SceneManager::setPauseFlag(PauseFlags::player);
        construction(engine, touch, false);
        construction(engine, touch, true);
        // Exercise the real Settings dropdown, rather than changing only the
        // config field and bypassing profile transition/cancellation behavior.
        Windows::Options::open();
        ticks(engine);
        tap(engine, touch, WindowType::options, WidgetId("tab_rendering"));
        tap(engine, touch, WindowType::options, WidgetId("ui_profile_btn"));
        queueTap(touch, row(1));
        ticks(engine);
        check(Ui::isMobileUi(), "Settings selects Mobile profile");
        appearance(engine, touch, 2, 5);
        check(Config::get().mobileMenuColour == 2 && Config::get().mobileMenuOpacity == 100, "Menu colour and opacity update from touch controls");
        Config::get().mobileMenuColour = 0;
        Config::get().mobileMenuOpacity = 0;
        Config::read();
        check(Config::get().mobileMenuColour == 2 && Config::get().mobileMenuOpacity == 100, "Menu colour and opacity survive preference reload");
        screenshot(user / "mobile-appearance-settings.png");
        tap(engine, touch, WindowType::options, WidgetId("mobile_menu_colour"));
        screenshot(user / "mobile-colour-palette.png");
        queueTap(touch, paletteCell(2));
        ticks(engine);
        appearance(engine, touch, 1, 5);
        check(!WindowManager::find(WindowType::timePanel), "Mobile replaces Classic status panels");
        screenshot(user / "profile-settings.png");
        tap(engine, touch, WindowType::options, WidgetId("close_button"));
        check(WindowManager::findAt(500, 450)->type == WindowType::main, "Mobile HUD leaves the map interactive");
        screenshot(user / "mobile-hud.png");
        // Unremapped primary-colour entries are white placeholders in the display
        // palette. The three legacy button-face glyphs must use the grey ramp.
        const auto* toolbar = WindowManager::find(WindowType::topToolbar);
        const auto& hudFrame = Gfx::getDrawingEngine().getScreenRT();
        for (const auto id : { WidgetId("stations_menu"), WidgetId("port_menu"), WidgetId("terraform_menu") })
        {
            const auto widget = std::find_if(toolbar->widgets.begin(), toolbar->widgets.end(), [&](const auto& w) { return w.id == id; });
            check(widget != toolbar->widgets.end() && !widget->hidden, "Legacy toolbar glyph is visible");
            for (int y = widget->top + 5; y <= widget->bottom - 5; ++y)
            {
                for (int x = widget->left + 5; x <= widget->right - 5; ++x)
                {
                    const auto pixel = hudFrame.bits[(toolbar->y + y) * (hudFrame.width + hudFrame.pitch) + toolbar->x + x];
                    check(pixel >= 10 && pixel < 246, "Toolbar button faces contain no unremapped white palette placeholders");
                }
            }
        }
        for (const auto expected : { GameSpeed::FastForward, GameSpeed::ExtraFastForward, GameSpeed::Normal })
        {
            tap(engine, touch, WindowType::topToolbar, WidgetId("mobile_speed"));
            check(SceneManager::getGameSpeed() == expected, "Mobile speed action cycles all simulation speeds");
        }
        Config::get().uiProfile = Config::UiProfile::classic;
        Config::read();
        check(Ui::isMobileUi(), "Profile preference survives config reload");
        if (!SceneManager::isPaused())
        {
            tap(engine, touch, WindowType::topToolbar, WidgetId("mobile_pause"));
        }
        tap(engine, touch, WindowType::topToolbar, WidgetId("mobile_settings"));
        check(WindowManager::find(WindowType::options) != nullptr, "Mobile Settings action opens Options");
        tap(engine, touch, WindowType::options, WidgetId("close_button"));
        const auto rotation = WindowManager::getCurrentRotation();
        tap(engine, touch, WindowType::topToolbar, WidgetId("rotate_menu"));
        check(WindowManager::getCurrentRotation() != rotation, "Right compass arrow rotates directly");
        tap(engine, touch, WindowType::topToolbar, WidgetId("mobile_rotate_left"));
        check(WindowManager::getCurrentRotation() == rotation, "Opposite compass arrow restores rotation");
        tap(engine, touch, WindowType::topToolbar, WidgetId("mobile_map"));
        check(WindowManager::find(WindowType::map) != nullptr, "Globe opens the existing minimap");
        const std::pair<const char*, int> filters[] = { { "tabOverall", 0 }, { "tabRoutes", 3 }, { "tabIndustries", 2 }, { "tabOwnership", 4 } };
        for (const auto& [id, expected] : filters)
        {
            tap(engine, touch, WindowType::map, WidgetId(id));
            check(WindowManager::find(WindowType::map)->currentTab == expected, "Minimap selects the existing requested filter");
            screenshot(user / ("mobile-minimap-filter-" + std::to_string(expected) + ".png"));
        }
        screenshot(user / "mobile-minimap.png");
        WindowManager::closeAllFloatingWindows();
        tap(engine, touch, WindowType::topToolbar, WidgetId("mobile_charts"));
        check(WindowManager::find(WindowType::companyList)->currentTab == 1, "Charts button opens existing performance graphs");
        screenshot(user / "mobile-chart-performance.png");
        const char* graphTabs[] = { "tab_values", "tab_cargo_units", "tab_cargo_distance", "tab_payment_rates" };
        for (const auto* id : graphTabs)
        {
            tap(engine, touch, WindowType::companyList, WidgetId(id));
        }
        screenshot(user / "mobile-chart-payments.png");
        WindowManager::closeAllFloatingWindows();
        tap(engine, touch, WindowType::topToolbar, WidgetId("mobile_profile"));
        check(WindowManager::find(WindowType::company) != nullptr, "Portrait opens the existing company profile");
        screenshot(user / "mobile-company-overview.png");
        for (const auto* swatch : { "mobile_company_primary", "mobile_company_secondary" })
        {
            tap(engine, touch, WindowType::company, WidgetId(swatch));
            check(WindowManager::find(WindowType::dropdown) != nullptr, "Summary colour swatches open the native palette directly");
            const auto selected = static_cast<Colour>(Dropdown::getItemArgument(0, 2));
            queueTap(touch, row(0));
            ticks(engine);
            const auto* company = CompanyManager::getPlayerCompany();
            check((std::string_view(swatch) == "mobile_company_primary" ? company->mainColours.primary : company->mainColours.secondary) == selected, "Summary palette applies the native company colour command");
            check(WindowManager::find(WindowType::company)->currentTab == 0, "Colour editing retains the five-tab summary layout");
        }
        tap(engine, touch, WindowType::company, WidgetId("tab_finances"));
        const auto initialLoan = CompanyManager::getPlayerCompany()->currentLoan;
        tap(engine, touch, WindowType::company, WidgetId("loan_increase"));
        check(CompanyManager::getPlayerCompany()->currentLoan > initialLoan, "Mobile loan increase uses the native finance command");
        tap(engine, touch, WindowType::company, WidgetId("loan_decrease"));
        check(CompanyManager::getPlayerCompany()->currentLoan == initialLoan, "Mobile loan decrease repays the amount borrowed");
        screenshot(user / "mobile-company-finances.png");
        tap(engine, touch, WindowType::company, WidgetId("mobile_company_balance"));
        screenshot(user / "mobile-company-balance.png");
        tap(engine, touch, WindowType::company, WidgetId("tab_cargo_delivered"));
        screenshot(user / "mobile-company-statistics.png");
        tap(engine, touch, WindowType::company, WidgetId("tab_challenge"));
        screenshot(user / "mobile-company-challenge.png");
        WindowManager::closeAllFloatingWindows();
        tap(engine, touch, WindowType::topToolbar, WidgetId("mobile_balance"));
        check(WindowManager::find(WindowType::company) != nullptr, "Balance opens existing company finances");
        WindowManager::closeAllFloatingWindows();
        tap(engine, touch, WindowType::topToolbar, WidgetId("mobile_companies"));
        check(WindowManager::find(WindowType::companyList)->sortMode == 2, "Companies use the existing performance ordering");
        WindowManager::closeAllFloatingWindows();
        tap(engine, touch, WindowType::topToolbar, WidgetId("mobile_messages"));
        check(WindowManager::find(WindowType::messages) != nullptr, "Events icon opens existing message history");
        screenshot(user / "mobile-events.png");
        tap(engine, touch, WindowType::topToolbar, WidgetId("mobile_messages"));
        check(WindowManager::find(WindowType::messages) == nullptr, "Events section toggles closed from its management icon");
        tap(engine, touch, WindowType::topToolbar, WidgetId("stations_menu"));
        check(WindowManager::find(WindowType::stationList) != nullptr, "Stations icon opens the existing station list");
        screenshot(user / "mobile-stations.png");
        WindowManager::closeAllFloatingWindows();
        tap(engine, touch, WindowType::topToolbar, WidgetId("terraform_menu"));
        const char* tools[] = { "mobile_terrain_clear", "mobile_terrain_land", "mobile_terrain_water", "mobile_terrain_trees" };
        for (int i = 0; i < 4; ++i)
        {
            tap(engine, touch, WindowType::topToolbar, WidgetId(tools[i]));
            check(WindowManager::find(WindowType::terraform)->currentTab == i, "Vertical Terraform controls select existing tool tabs");
            check(WindowManager::find(WindowType::terraform)->widgets[4 + i].hidden, "Mobile Terraform does not duplicate horizontal tool tabs");
        }
        screenshot(user / "mobile-terraform.png");
        WindowManager::closeAllFloatingWindows();
        terrainChecks(engine, touch, user);
        tap(engine, touch, WindowType::topToolbar, WidgetId("port_menu"));
        tap(engine, touch, WindowType::topToolbar, WidgetId("mobile_industries"));
        check(WindowManager::find(WindowType::industryList)->currentTab == 1, "Construction category opens the native fund-industry grid");
        check(WindowManager::find(WindowType::industryList)->scrollAreas[0].contentOffsetY == 0, "An industry grid that fits its contents cannot hide its first row");
        const auto beforeIndustry = CompanyManager::getPlayerCompany()->cash.asInt64();
        const auto industryGrid = widgetPoint(WindowType::industryList, WidgetId("scrollview"));
        queueTap(touch, { industryGrid.x - 120, industryGrid.y - 60 });
        ticks(engine);
        check(CompanyManager::getPlayerCompany()->cash.asInt64() == beforeIndustry, "Choosing an industry never purchases it");
        screenshot(user / "mobile-industry-grid.png");
        const auto originalYear = getCurrentYear();
        const bool originallyPaused = SceneManager::isPaused();
        SceneManager::setPauseFlag(PauseFlags::player);
        std::ofstream catalogue(user / "industry-catalogue.tsv");
        catalogue << "year\tname\tfundable\tdesigned\tobsolete\trequires_cargo\tlisted\n";
        for (const int16_t year : std::array<int16_t, 2>{ static_cast<int16_t>(originalYear), 2005 })
        {
            setCurrentYear(year);
            tap(engine, touch, WindowType::topToolbar, WidgetId("mobile_industries"));
            auto* industryWindow = WindowManager::find(WindowType::industryList);
            int eligible = 0;
            for (uint16_t object = 0; object < ObjectManager::getMaxObjects(ObjectType::industry); ++object)
            {
                const auto* industry = ObjectManager::get<IndustryObject>(object);
                if (!industry)
                {
                    continue;
                }
                const bool fundable = industry->hasFlags(IndustryObjectFlags::canBeFoundedByPlayer);
                const bool expected = fundable && year >= industry->designedYear && year <= industry->obsoleteYear;
                bool listed = false;
                for (int row = 0; row < industryWindow->rowCount; ++row)
                {
                    listed |= industryWindow->rowInfo[row] == object;
                }
                check(listed == expected, "Fund-industry grid includes every eligible loaded industry and preserves date/funding rules");
                char name[512];
                StringManager::formatString(name, sizeof(name), industry->name);
                catalogue << year << '\t' << name << '\t' << fundable << '\t' << industry->designedYear << '\t' << industry->obsoleteYear << '\t' << industry->requiresCargo() << '\t' << listed << '\n';
                eligible += expected;
            }
            check(industryWindow->rowCount == eligible, "No eligible industry is lost from the grid");
            screenshot(user / (year == 2005 ? "mobile-industry-grid-2005.png" : "mobile-industry-grid-current.png"));
        }
        setCurrentYear(originalYear);
        if (!originallyPaused)
        {
            SceneManager::unsetPauseFlag(PauseFlags::player);
        }
        std::cout << "PASS complete eligible-industry catalogue in current year and 2005\n";
        WindowManager::closeAllFloatingWindows();
        tap(engine, touch, WindowType::topToolbar, WidgetId("port_menu"));
        std::cout << "PASS numbered HUD routing: compass, four minimap filters, company portrait, charts and vertical Terraform tools\n";
        Windows::ScenarioSelect::open();
        ticks(engine);
        const auto scenarioPoint = widgetPoint(WindowType::scenarioSelect, WidgetId("list"));
        auto* scenarios = WindowManager::find(WindowType::scenarioSelect);
        queueTap(touch, { scenarioPoint.x, static_cast<float>(scenarios->y + scenarios->widgets[9].top + 12) });
        ticks(engine);
        check(SceneManager::isPlayMode() && scenarios->info != 0 && scenarios->info != 0xFFFFFFFF, "Mobile scenario tap selects without starting");
        screenshot(user / "mobile-scenarios.png");
        tap(engine, touch, WindowType::scenarioSelect, WidgetId("close"));
        std::cerr << "CHECK Mobile scenario picker closed\n";
        const auto inventionYear = getCurrentYear();
        setCurrentYear(1800);
        VehicleManager::determineAvailableVehicles(*CompanyManager::getPlayerCompany());
        Windows::BuildVehicle::openByType(VehicleType::train);
        ticks(engine);
        for (const auto id : { WidgetId("tab_build_new_aircraft"), WidgetId("tab_build_new_ships") })
        {
            const auto* page = WindowManager::find(WindowType::buildVehicle);
            const auto widget = std::find_if(page->widgets.begin(), page->widgets.end(), [&](const auto& w) { return w.id == id; });
            check(widget != page->widgets.end() && widget->hidden, "Purchase hides aircraft and ship tabs before invention");
        }
        check(Config::get().mobileMenuOpacity == 100, "Default review purchase pages are fully opaque");
        screenshot(user / "mobile-shop-before-invention.png");
        Windows::VehicleList::open(CompanyManager::getControllingId(), VehicleType::train);
        ticks(engine);
        for (const auto id : { WidgetId("tab_aircraft"), WidgetId("tab_ships") })
        {
            const auto* page = WindowManager::find(WindowType::vehicleList);
            const auto widget = std::find_if(page->widgets.begin(), page->widgets.end(), [&](const auto& w) { return w.id == id; });
            check(widget != page->widgets.end() && widget->hidden, "Owned vehicles hide aircraft and ship tabs before invention");
        }
        screenshot(user / "mobile-owned-before-invention.png");
        setCurrentYear(inventionYear);
        VehicleManager::determineAvailableVehicles(*CompanyManager::getPlayerCompany());
        Windows::BuildVehicle::openByType(VehicleType::train);
        std::cerr << "CHECK Mobile vehicle shop opened\n";
        ticks(engine);
        build = WindowManager::find(WindowType::buildVehicle);
        check(build != nullptr, "Mobile shop window exists");
        std::cerr << "CHECK Mobile vehicle shop ticked\n";
        check(build->rowCount > 0, "Mobile vehicle shop has available vehicles");
        const auto cash = CompanyManager::getPlayerCompany()->cash.asInt64();
        const auto list = widgetPoint(WindowType::buildVehicle, WidgetId("scrollview_vehicle_selection"));
        queueTap(touch, { list.x, static_cast<float>(build->y + [&]() { for (const auto& widget : build->widgets){ if (widget.id == WidgetId("scrollview_vehicle_selection")){ return widget.top;
}} return int32_t(0); }() + 8) });
        ticks(engine);
        screenshot(user / "mobile-shop-selection.png");
        build = WindowManager::find(WindowType::buildVehicle);
        std::cerr << "CHECK selected=" << build->rowHover << " first=" << build->rowInfo[0] << " offset=" << build->scrollAreas[0].contentOffsetY << "\n";
        check(build->rowHover == build->rowInfo[0], "Vehicle row selects its statistics");
        check(CompanyManager::getPlayerCompany()->cash.asInt64() == cash, "Selecting a vehicle never purchases it");
        const auto selectedVehicle = build->rowHover;
        Windows::Options::open();
        ticks(engine);
        check(!WindowManager::find(WindowType::buildVehicle), "Settings replaces the purchase page");
        tap(engine, touch, WindowType::options, WidgetId("tab_rendering"));
        appearance(engine, touch, 2, 5);
        tap(engine, touch, WindowType::options, WidgetId("close_button"));
        Windows::BuildVehicle::openByType(VehicleType::train);
        ticks(engine);
        WindowManager::find(WindowType::buildVehicle)->rowHover = selectedVehicle;
        Gfx::invalidateScreen();
        ticks(engine);
        screenshot(user / "mobile-shop-light-opaque.png");
        Windows::Options::open();
        ticks(engine);
        tap(engine, touch, WindowType::options, WidgetId("tab_rendering"));
        appearance(engine, touch, 1, 5);
        tap(engine, touch, WindowType::options, WidgetId("close_button"));
        Windows::BuildVehicle::openByType(VehicleType::train);
        ticks(engine);
        WindowManager::find(WindowType::buildVehicle)->rowHover = selectedVehicle;
        Gfx::invalidateScreen();
        ticks(engine);
        screenshot(user / "mobile-shop.png");
        check(SDL_SetWindowSize(window, 768, 1024), "Rotate Mobile shop to portrait");
        ticks(engine, 4);
        build = WindowManager::find(WindowType::buildVehicle);
        check(build->x >= 80 && build->x + build->width <= Ui::width() - 80, "Mobile shop fits portrait content area");
        const auto closePoint = widgetPoint(WindowType::buildVehicle, WidgetId("close_button"));
        check(WindowManager::findAt(static_cast<int>(closePoint.x), static_cast<int>(closePoint.y))->type == WindowType::buildVehicle, "Compass never intercepts the shop close button in portrait");
        screenshot(user / "mobile-shop-portrait.png");
        check(SDL_SetWindowSize(window, 1024, 768), "Restore Mobile shop landscape");
        ticks(engine, 4);
        tap(engine, touch, WindowType::buildVehicle, WidgetId("buy_vehicle"));
        ticks(engine);
        check(CompanyManager::getPlayerCompany()->cash.asInt64() < cash, "Dedicated Buy purchases the selected vehicle");
        check(WindowManager::find(WindowType::buildVehicle) && !WindowManager::find(WindowType::vehicle), "Purchase stays in the shop without an overlapping details window");
        const auto engineCash = CompanyManager::getPlayerCompany()->cash.asInt64();
        const auto trainId = GameCommands::getLegacyReturnState().lastCreatedVehicleId;
        build = WindowManager::find(WindowType::buildVehicle);
        auto carriage = int16_t(-1);
        for (int i = 0; i < build->rowCount; ++i)
        {
            const auto* object = ObjectManager::get<VehicleObject>(build->rowInfo[i]);
            if (object && object->power == 0)
            {
                carriage = build->rowInfo[i];
                break;
            }
        }
        check(carriage >= 0, "Train shop offers compatible cars after buying the engine");
        build->rowHover = carriage;
        for (int i = 0; i < 10; ++i)
        {
            const auto before = CompanyManager::getPlayerCompany()->cash.asInt64();
            tap(engine, touch, WindowType::buildVehicle, WidgetId("buy_vehicle"));
            check(WindowManager::find(WindowType::buildVehicle) && !WindowManager::find(WindowType::vehicle), "Each carriage purchase keeps the shop open");
            check(CompanyManager::getPlayerCompany()->cash.asInt64() < before, "Each carriage purchase pays once");
        }
        auto consist = Vehicles::Vehicle(trainId);
        check(std::distance(consist.cars.begin(), consist.cars.end()) == 11, "One engine and ten cars share the same train");
        screenshot(user / "mobile-purchase-stays-open.png");
        check(CompanyManager::getPlayerCompany()->cash.asInt64() < engineCash, "Only explicit carriage purchases spend money");
        tap(engine, touch, WindowType::buildVehicle, WidgetId("mobile_shop_view"));
        check(!WindowManager::find(WindowType::buildVehicle) && WindowManager::find(WindowType::vehicle), "View vehicle navigates to full train details");
        screenshot(user / "mobile-purchased-vehicle-details.png");
        WindowManager::closeAllFloatingWindows();
        Windows::VehicleList::open(CompanyManager::getControllingId(), VehicleType::train);
        ticks(engine);
        screenshot(user / "mobile-owned-vehicles.png");
        tap(engine, touch, WindowType::vehicleList, WidgetId("tab_buses"));
        check(WindowManager::find(WindowType::vehicleList)->currentTab == 1, "Mobile owned-vehicle transport tabs work");
        WindowManager::closeAllFloatingWindows();
        tap(engine, touch, WindowType::topToolbar, WidgetId("vehicles_menu"));
        check(WindowManager::find(WindowType::vehicleList)->currentTab == 1, "Vehicles icon reopens the last transport tab directly");
        tap(engine, touch, WindowType::vehicleList, WidgetId("purchase"));
        check(WindowManager::find(WindowType::buildVehicle) != nullptr, "Mobile owned-vehicle Purchase action opens shop");
        check(!WindowManager::find(WindowType::vehicleList), "Purchase replaces the owned-vehicle list");
        tap(engine, touch, WindowType::topToolbar, WidgetId("railroad_menu"));
        check(!WindowManager::find(WindowType::buildVehicle) && WindowManager::find(WindowType::construction), "Rail construction replaces the shop");
        check(!WindowManager::find(WindowType::dropdown) && (Windows::Construction::getConstructionState().trackType & 0x80) == 0, "Rail button defaults directly to railway without a popup");
        tap(engine, touch, WindowType::construction, WidgetId("tab_construction"));
        check(WindowManager::find(WindowType::dropdown) != nullptr, "Construction track icon offers alternative track types");
        queueTap(touch, row(0));
        ticks(engine);
        tap(engine, touch, WindowType::topToolbar, WidgetId("build_vehicles_menu"));
        check(!WindowManager::find(WindowType::construction) && WindowManager::find(WindowType::buildVehicle), "Shop replaces construction and cancels its tool");
        tap(engine, touch, WindowType::topToolbar, WidgetId("build_vehicles_menu"));
        check(!WindowManager::find(WindowType::buildVehicle), "Purchase icon toggles the shop closed");
        for (auto id : { WidgetId("road_menu"), WidgetId("railroad_menu"), WidgetId("terraform_menu"), WidgetId("port_menu") })
        {
            tap(engine, touch, WindowType::topToolbar, id);
            tap(engine, touch, WindowType::topToolbar, id);
            check(!WindowManager::find(WindowType::construction) && !WindowManager::find(WindowType::terraform), "Each bottom icon toggles its menu closed");
        }
        WindowManager::closeAllFloatingWindows();
        construction(engine, touch, false, user);
        construction(engine, touch, true, user);
        std::cout << "PASS Mobile settings, persisted profile, select/stats/Buy, track/road/station/signal previews and explicit Build\n";
        Windows::Construction::openWithFlags(0);
        ticks(engine);
        queueTap(touch, { 500, 450 });
        ticks(engine);
        const auto countBeforeProfile = transportCount();
        Windows::CompanyWindow::open(CompanyManager::getControllingId());
        Windows::StationList::open(CompanyManager::getControllingId(), 0);
        ticks(engine);
        Windows::Options::open();
        ticks(engine);
        tap(engine, touch, WindowType::options, WidgetId("tab_rendering"));
        tap(engine, touch, WindowType::options, WidgetId("ui_profile_btn"));
        queueTap(touch, row(0));
        ticks(engine);
        check(!Ui::isMobileUi() && WindowManager::find(WindowType::timePanel), "Settings restores Classic profile");
        check(!WindowManager::find(WindowType::company) && !WindowManager::find(WindowType::stationList), "Profile switch discards all adapted panel widgets");
        check(!Input::hasFlag(Input::Flags::toolActive) && !Ui::hasTouchBuildPreview() && transportCount() == countBeforeProfile, "Profile switch cancels pending construction without building");
        tap(engine, touch, WindowType::options, WidgetId("close_button"));
        check(WindowManager::find(WindowType::topToolbar)->height == 28, "Classic toolbar geometry restored");
        screenshot(user / "classic-restored.png");
        SceneManager::unsetPauseFlag(PauseFlags::player);
    }
    catch (...)
    {
        touch.detach();
        throw;
    }
    touch.detach();
}
