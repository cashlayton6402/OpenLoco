#include "EngineSession.h"
#include "GameTouch.h"
#include <OpenLoco/Config.h>
#include <OpenLoco/Date.h>
#include <OpenLoco/EditorController.h>
#include <OpenLoco/Entities/EntityManager.h>
#include <OpenLoco/Game.h>
#include <OpenLoco/GameCommands/GameCommands.h>
#include <OpenLoco/GameCommands/Road/CreateRoad.h>
#include <OpenLoco/GameCommands/Road/CreateRoadStation.h>
#include <OpenLoco/GameCommands/Track/CreateTrack.h>
#include <OpenLoco/GameCommands/Track/CreateTrainStation.h>
#include <OpenLoco/GameCommands/Vehicles/CloneVehicle.h>
#include <OpenLoco/GameCommands/Vehicles/CreateVehicle.h>
#include <OpenLoco/GameCommands/Vehicles/VehicleOrderDelete.h>
#include <OpenLoco/GameCommands/Vehicles/VehicleOrderInsert.h>
#include <OpenLoco/GameCommands/Vehicles/VehiclePlace.h>
#include <OpenLoco/GameCommands/Vehicles/VehicleSell.h>
#include <OpenLoco/GameState.h>
#include <OpenLoco/GameStateFlags.h>
#include <OpenLoco/Graphics/Gfx.h>
#include <OpenLoco/Graphics/ImageIds.h>
#include <OpenLoco/Graphics/RenderTarget.h>
#include <OpenLoco/Graphics/SoftwareDrawingContext.h>
#include <OpenLoco/Graphics/SoftwareDrawingEngine.h>
#include <OpenLoco/Gui.h>
#include <OpenLoco/Input.h>
#include <OpenLoco/Localisation/Formatting.h>
#include <OpenLoco/Map/BuildingElement.h>
#include <OpenLoco/Map/MapSelection.h>
#include <OpenLoco/Map/RoadElement.h>
#include <OpenLoco/Map/SignalElement.h>
#include <OpenLoco/Map/StationElement.h>
#include <OpenLoco/Map/SurfaceElement.h>
#include <OpenLoco/Map/TileLoop.hpp>
#include <OpenLoco/Map/TileManager.h>
#include <OpenLoco/Map/Track/TrackData.h>
#include <OpenLoco/Map/TrackElement.h>
#include <OpenLoco/Objects/CurrencyObject.h>
#include <OpenLoco/Objects/IndustryObject.h>
#include <OpenLoco/Objects/ObjectIndex.h>
#include <OpenLoco/Objects/ObjectManager.h>
#include <OpenLoco/Objects/RoadObject.h>
#include <OpenLoco/Objects/TrackObject.h>
#include <OpenLoco/Objects/VehicleObject.h>
#include <OpenLoco/S5/S5.h>
#include <OpenLoco/S5/S5Industry.h>
#include <OpenLoco/Scenario/Scenario.h>
#include <OpenLoco/Scenario/ScenarioManager.h>
#include <OpenLoco/Scenario/ScenarioOptions.h>
#include <OpenLoco/SceneManager.h>
#include <OpenLoco/Ui.h>
#include <OpenLoco/Ui/Dropdown.h>
#include <OpenLoco/Ui/MobileTheme.h>
#include <OpenLoco/Ui/ToolManager.h>
#include <OpenLoco/Ui/ViewportInteraction.h>
#include <OpenLoco/Ui/WindowManager.h>
#include <OpenLoco/Ui/Windows/Construction/Construction.h>
#include <OpenLoco/Vehicles/OrderManager.h>
#include <OpenLoco/Vehicles/Orders.h>
#include <OpenLoco/Vehicles/Vehicle.h>
#include <OpenLoco/Vehicles/Vehicle2.h>
#include <OpenLoco/Vehicles/VehicleBogie.h>
#include <OpenLoco/Vehicles/VehicleHead.h>
#include <OpenLoco/Vehicles/VehicleManager.h>
#include <OpenLoco/Vehicles/VehicleReplacement.h>
#include <OpenLoco/Viewport.hpp>
#include <OpenLoco/World/Company.h>
#include <OpenLoco/World/CompanyManager.h>
#include <OpenLoco/World/IndustryManager.h>
#include <OpenLoco/World/StationManager.h>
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
    int stationResizeCalls = 0;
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
        window->callPrepareDraw();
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

    void referenceSprite(Gfx::DrawingContext& ctx, Point centre, uint32_t image, int maxWidth = 54, int maxHeight = 54, bool remapButtonFace = false)
    {
        const auto* element = Gfx::getG1Element(ImageId::fromUInt32(image).getIndex());
        if (!element || element->width <= 0 || element->height <= 0 || element->width > 512 || element->height > 512)
        {
            return;
        }
        const int w = element->width, h = element->height;
        std::vector<uint8_t> bits(static_cast<size_t>(w) * h, 0);
        const Gfx::RenderTarget target{ bits.data(), 0, 0, w, h, 0 };
        ctx.pushRenderTarget(target);
        if (remapButtonFace)
        {
            // These legacy glyphs use the primary-colour ramp for their button
            // face. Leaving it unremapped displays the palette's white placeholders.
            image = ImageId::fromUInt32(image).withPrimary(Colour::grey).toUInt32();
        }
        ctx.drawImage(ZoomLevel::full, -element->xOffset, -element->yOffset, image);
        ctx.popRenderTarget();
        int minX = w, minY = h, maxX = -1, maxY = -1;
        for (int y = 0; y < h; ++y)
        {
            for (int x = 0; x < w; ++x)
            {
                if (bits[static_cast<size_t>(y) * w + x] != 0)
                {
                    minX = std::min(minX, x);
                    minY = std::min(minY, y);
                    maxX = std::max(maxX, x);
                    maxY = std::max(maxY, y);
                }
            }
        }
        if (maxX < minX || maxY < minY)
        {
            return;
        }
        const int contentWidth = maxX - minX + 1, contentHeight = maxY - minY + 1;
        const int scale = std::max(1, std::min(maxWidth * 100 / contentWidth, maxHeight * 100 / contentHeight));
        const int outWidth = std::max(1, contentWidth * scale / 100), outHeight = std::max(1, contentHeight * scale / 100);
        const int left = centre.x - outWidth / 2, top = centre.y - outHeight / 2;
        for (int y = minY; y <= maxY; ++y)
        {
            const int outTop = top + (y - minY) * outHeight / contentHeight;
            const int outBottom = top + (y - minY + 1) * outHeight / contentHeight - 1;
            if (outBottom < outTop)
            {
                continue;
            }
            for (int x = minX; x <= maxX;)
            {
                const auto colour = bits[static_cast<size_t>(y) * w + x];
                const int begin = x++;
                while (x <= maxX && bits[static_cast<size_t>(y) * w + x] == colour)
                {
                    ++x;
                }
                const int outLeft = left + (begin - minX) * outWidth / contentWidth;
                const int outRight = left + (x - minX) * outWidth / contentWidth - 1;
                if (colour != 0 && outRight >= outLeft)
                {
                    ctx.fillRect(outLeft, outTop, outRight, outBottom, colour, Gfx::RectFlags::none);
                }
            }
        }
    }
    void renderChecks()
    {
        for (const auto image : { ImageIds::tab_object_world, ImageIds::colour_swatch_recolourable, ImageIds::tab_object_landscape })
        {
            for (int limit : { 15, 44, 60, 91 })
            {
                for (int offset : { -20, 0, 40 })
                {
                    std::vector<uint8_t> expected(167 * 140, 17), actual = expected;
                    Gfx::SoftwareDrawingContext reference, optimized;
                    reference.pushRenderTarget({ expected.data(), 13, 19, 160, 140, 7 });
                    optimized.pushRenderTarget({ actual.data(), 13, 19, 160, 140, 7 });
                    referenceSprite(reference, { static_cast<int16_t>(50 + offset), 62 }, image, limit, limit, true);
                    MobileTheme::sprite(optimized, { static_cast<int16_t>(50 + offset), 62 }, image, limit, limit, true);
                    check(actual == expected, "Optimized sprite blit exactly matches reference including clipping and pitch");
                }
            }
        }
        auto viewport = *WindowManager::getMainWindow()->viewports[0];
        const auto centreX = viewport.viewX + viewport.viewWidth / 2, centreY = viewport.viewY + viewport.viewHeight / 2;
        for (const auto zoom : { ZoomLevel::full, ZoomLevel::quarter, ZoomLevel::eighth })
        {
            viewport.zoom = zoom;
            viewport.smoothScale = zoom == ZoomLevel::full ? 1.4f : 1.0f;
            viewport.viewWidth = viewport.zoom.applyTo(viewport.width) * viewport.smoothScale;
            viewport.viewHeight = viewport.zoom.applyTo(viewport.height) * viewport.smoothScale;
            viewport.viewX = centreX - viewport.viewWidth / 2;
            viewport.viewY = centreY - viewport.viewHeight / 2;
            std::vector<uint8_t> baseline(1024 * 768), parallel(baseline.size());
            auto render = [&](std::vector<uint8_t>& pixels, bool touch) {
                Ui::setTouchInputEnabled(touch);
                Gfx::SoftwareDrawingContext context;
                context.pushRenderTarget({ pixels.data(), 0, 0, 1024, 768, 0 });
                viewport.render(context);
            };
            render(baseline, false);
            render(parallel, true);
            check(baseline == parallel, "Bounded map workers match existing renderer pixel for pixel");
            for (const bool touch : { false, true })
            {
                const auto start = std::chrono::steady_clock::now();
                for (int i = 0; i < 24; ++i)
                {
                    render(parallel, touch);
                }
                const auto ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count() / 24;
                std::cout << "TIMING map zoom=" << int(zoom) << " bounded-workers=" << touch << " render-ms=" << ms << '\n';
            }
        }
        Ui::setTouchInputEnabled(true);
        std::cout << "PASS clipped sprite pixel equivalence and bounded map renderer equivalence at three zoom levels\n";
    }

    struct QuoteFeed
    {
        App::GameTouch* touch;
        bool accept;
        fs::path image;
        int64_t cash;
        int frames = 0, stage = 0;
        static void pump(void* context)
        {
            auto& self = *static_cast<QuoteFeed*>(context);
            check(++self.frames < 120, "Clone quote must not hang");
            if (WindowManager::find(WindowType::confirmationPrompt) && self.stage++ == 1)
            {
                check(CompanyManager::getPlayerCompany()->cash.asInt64() == self.cash, "Clone quote never spends money before approval");
                screenshot(self.image);
                queueTap(*self.touch, widgetPoint(WindowType::confirmationPrompt, WidgetId(self.accept ? "okButton" : "cancelButton")));
            }
            self.touch->process();
        }
    };

    void cloneChecks(App::EngineSession& engine, App::GameTouch& touch, EntityId trainId, const fs::path& user)
    {
        GameCommands::VehicleCloneArgs clone{};
        clone.vehicleHeadId = trainId;
        const auto cloneCost = GameCommands::doCommand(clone, GameCommands::Flags::none);
        check(cloneCost != GameCommands::kFailure, "Native clone price can be quoted");
        for (const bool accept : { false, true })
        {
            const auto beforeClone = CompanyManager::getPlayerCompany()->cash.asInt64();
            std::cout << "CHECK before clone tap accept=" << accept << " state=" << int(Input::state()) << " tab=" << WindowManager::find(WindowType::vehicle)->currentTab << '\n';
            if (!Ui::isMobileUi())
            {
                tap(engine, touch, WindowType::vehicle, WidgetId("buildNew"));
            }
            std::cout << "CHECK after clone tap state=" << int(Input::state()) << " dropdown=" << (WindowManager::find(WindowType::dropdown) != nullptr) << " shop=" << (WindowManager::find(WindowType::buildVehicle) != nullptr) << '\n';
            screenshot(user / "clone-menu-debug.png");
            QuoteFeed quote{ &touch, accept, user / (accept ? "clone-confirm.png" : "clone-cancel.png"), beforeClone };
            Input::setTouchInputHook(QuoteFeed::pump, &quote);
            queueTap(touch, Ui::isMobileUi() ? widgetPoint(WindowType::vehicle, WidgetId("clone_vehicle")) : row(1));
            ticks(engine);
            Input::setTouchInputHook([](void* context) { static_cast<App::GameTouch*>(context)->process(); }, &touch);
            check(CompanyManager::getPlayerCompany()->cash.asInt64() == beforeClone - (accept ? cloneCost : 0), "Clone Cancel costs nothing; confirmation spends exactly the quoted price");
            if (accept)
            {
                const auto created = GameCommands::getLegacyReturnState().lastCreatedVehicleId;
                check(created != trainId && EntityManager::get<Vehicles::VehicleHead>(created) != nullptr, "Confirmed clone creates a separate playable vehicle");
                auto* sourceHead = EntityManager::get<Vehicles::VehicleHead>(trainId);
                const auto originalOrders = sourceHead->sizeOfOrderTable;
                Vehicles::OrderRouteWaypoint waypoint(World::TilePos2{ 40, 40 }, 0, 0, 0);
                GameCommands::VehicleOrderInsertArgs order{};
                order.head = trainId;
                order.orderOffset = sourceHead->sizeOfOrderTable - 1;
                order.rawOrder = waypoint.getRaw();
                check(GameCommands::doCommand(order, GameCommands::Flags::apply) != GameCommands::kFailure, "Create native route-copy fixture");
                WindowManager::closeAllFloatingWindows();
                Windows::Vehicle::Details::open(sourceHead);
                ticks(engine);
                tap(engine, touch, WindowType::vehicle, WidgetId("tabRoute"));
                tap(engine, touch, WindowType::vehicle, WidgetId("copy_routes"));
                WindowManager::closeAllFloatingWindows();
                Windows::Vehicle::Details::open(EntityManager::get<Vehicles::VehicleBase>(created));
                ticks(engine);
                tap(engine, touch, WindowType::vehicle, WidgetId("tabRoute"));
                tap(engine, touch, WindowType::vehicle, WidgetId("paste_routes"));
                check(EntityManager::get<Vehicles::VehicleHead>(created)->sizeOfOrderTable == sourceHead->sizeOfOrderTable, "Paste copies the complete route list to another vehicle");
                screenshot(user / "routes-copied.png");
                GameCommands::VehicleOrderDeleteArgs restoreOrders{};
                restoreOrders.head = trainId;
                restoreOrders.orderOffset = originalOrders - 1;
                check(GameCommands::doCommand(restoreOrders, GameCommands::Flags::apply) != GameCommands::kFailure, "Restore source route fixture");
                WindowManager::closeAllFloatingWindows();
                GameCommands::VehicleSellArgs cleanup{};
                cleanup.car = created;
                check(GameCommands::doCommand(cleanup, GameCommands::Flags::apply) != GameCommands::kFailure, "Sell clone fixture so later construction checks retain their budget");
                Windows::Vehicle::Details::open(sourceHead);
                ticks(engine);
            }
        }
        std::cout << "PASS clone cost preview, cancel and exact quoted purchase price\n";
    }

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
        std::optional<World::Pos3> placedBed;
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
            for (const auto* id : { "rotate_90", "mobile_rotate_back" })
            {
                const auto point = widgetPoint(WindowType::construction, WidgetId(id));
                check(WindowManager::findAt(point.x, point.y)->type == WindowType::construction, "Rotation controls do not overlap the Build or Remove buttons");
            }
            const auto anchor = Construction::getConstructionState().ghostRemovalTrackPos;
            const auto rotation = Construction::getConstructionState().constructionRotation;
            for (const auto* id : { "rotate_90", "mobile_rotate_back" })
            {
                for (int turn = 0; turn < 4; ++turn)
                {
                    tap(engine, touch, WindowType::construction, WidgetId(id));
                    const auto& state = Construction::getConstructionState();
                    check(Construction::Common::hasGhostVisibilityFlag(Construction::GhostVisibilityFlags::track), "Each rotation revalidates the actual ghost");
                    check(state.ghostRemovalTrackPos == anchor, "Rotation preserves the exact world tile and height");
                    check(state.ghostRemovalTrackRotation == (state.constructionRotation & 3), "Track hologram rotates with the construction arrow");
                    bool physicalGhost = false;
                    for (const auto& entry : World::TileManager::get(World::Pos2{ anchor.x, anchor.y }))
                    {
                        if (const auto* track = entry.as<World::TrackElement>(); track && entry.isGhost())
                        {
                            physicalGhost |= track->rotation() == state.ghostRemovalTrackRotation;
                        }
                        if (const auto* track = entry.as<World::RoadElement>(); track && entry.isGhost())
                        {
                            physicalGhost |= track->rotation() == state.ghostRemovalTrackRotation;
                        }
                    }
                    check(physicalGhost, "The rendered map element has the selected orientation");
                }
            }
            tap(engine, touch, WindowType::construction, WidgetId("rotate_90"));
            check(Construction::Common::hasGhostVisibilityFlag(Construction::GhostVisibilityFlags::track), "Initial track rotation retains its anchored hologram");
            const auto rightRotation = Construction::getConstructionState().constructionRotation;
            tap(engine, touch, WindowType::construction, WidgetId("mobile_rotate_back"));
            std::cout << "CHECK rotation road=" << road << " before=" << int(rotation) << " right=" << int(rightRotation) << " back=" << int(Construction::getConstructionState().constructionRotation) << " hover=" << Construction::getConstructionState().constructionHover << "\n";
            check(Construction::getConstructionState().constructionRotation == rotation, "Track rotation works in both directions");
            check(Construction::Common::hasGhostVisibilityFlag(Construction::GhostVisibilityFlags::track) && transportCount() == before, "Counterclockwise rotation keeps preview and never buys track");

            if (!evidence.empty())
            {
                screenshot(evidence / (road ? "mobile-road-preview.png" : "mobile-track-preview.png"));
            }
            const auto expected = Construction::getConstructionState().ghostRemovalTrackPos;
            const auto expectedRotation = Construction::getConstructionState().ghostRemovalTrackRotation;
            placedBed = expected + World::Pos3{ 16, 16, 0 };
            tap(engine, touch, WindowType::topToolbar, WidgetId("mobile_build"));
            ticks(engine);
            bool atPreview = false;
            for (const auto& entry : World::TileManager::get(World::Pos2{ expected.x, expected.y }))
            {
                if (const auto* track = entry.as<World::TrackElement>(); track && !entry.isGhost())
                {
                    atPreview |= track->baseHeight() == expected.z && track->rotation() == expectedRotation;
                }
                if (const auto* track = entry.as<World::RoadElement>(); track && !entry.isGhost())
                {
                    atPreview |= track->baseHeight() == expected.z && track->rotation() == expectedRotation;
                }
            }
            check(atPreview, "Build commits the exact visible tile, height and orientation");
        }
        check(transportCount() > before, "Confirm the preview to place actual track/road");
        check(CompanyManager::getPlayerCompany()->cash.asInt64() < cash, "Confirmed placement pays actual construction cost");
        if (Ui::isMobileUi())
        {
            if (road && placedBed)
            {
                ticks(engine, 24);
                const auto point = WindowManager::getMainWindow()->viewports[0]->viewportToWindow(World::gameToScreen(*placedBed, WindowManager::getCurrentRotation()));
                preview = { static_cast<float>(point.x), static_cast<float>(point.y) };
            }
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
                    const auto signalBed = Construction::getConstructionState().ghostRemovalTrackPos + World::Pos3{ 16, 16, 0 };
                    tap(engine, touch, WindowType::topToolbar, WidgetId("mobile_build"));
                    ticks(engine, 24);
                    const auto screen = WindowManager::getMainWindow()->viewports[0]->viewportToWindow(World::gameToScreen(signalBed, WindowManager::getCurrentRotation()));
                    preview = { static_cast<float>(screen.x), static_cast<float>(screen.y) };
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
                    auto* stationWindow = WindowManager::find(WindowType::construction);
                    const auto* handlers = stationWindow->eventHandlers;
                    auto observedHandlers = *handlers;
                    observedHandlers.onResize = [](Window&) { ++stationResizeCalls; };
                    stationResizeCalls = 0;
                    stationWindow->eventHandlers = &observedHandlers;
                    for (int draw = 0; draw < 8; ++draw)
                    {
                        stationWindow->callPrepareDraw();
                    }
                    stationWindow->eventHandlers = handlers;
                    check(stationResizeCalls == 0, "Drawing a mobile station ghost never resizes and re-dirties the full viewport");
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
                    double tickTime = 0;
                    for (int frame = 0; frame < 20; ++frame)
                    {
                        SDL_Delay(32);
                        const auto started = std::chrono::steady_clock::now();
                        engine.tick();
                        tickTime += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - started).count();
                    }
                    std::cout << "TIMING " << (road ? "road" : "rail") << " station catchment full-update-ms=" << tickTime / 20 << '\n';
                    screenshot(evidence / (road ? "mobile-road-catchment-closeup.png" : "mobile-rail-catchment-closeup.png"));
                    *main->viewports[0] = viewport;
                    main->viewportConfigurations[0] = camera;
                    main->flags = windowFlags;
                    main->viewportsUpdatePosition();
                }
                tap(engine, touch, WindowType::topToolbar, WidgetId("mobile_build"));
                ticks(engine);
                check(CompanyManager::getPlayerCompany()->cash.asInt64() < startCash, "Explicit Build places station/signal and pays cost");
                if (signal)
                {
                    const auto railCount = transportCount();
                    const auto signalPos = Construction::getConstructionState().signalGhostPos;
                    auto countSignals = [&] {
                        int count = 0;
                        for (const auto& entry : World::TileManager::get(World::Pos2{ signalPos.x, signalPos.y }))
                        {
                            count += entry.type() == World::ElementType::signal && !entry.isGhost();
                        }
                        return count;
                    };
                    check(countSignals() > 0, "Built signal exists on the selected track");
                    queueTap(touch, chosen);
                    ticks(engine);
                    check(Construction::Signal::selectedSignalName().has_value(), "Signal deletion identifies the existing signal model");
                    screenshot(evidence / "mobile-signal-selected.png");
                    tap(engine, touch, WindowType::topToolbar, WidgetId("mobile_remove"));
                    check(transportCount() == railCount, "Signal removal preserves the rail track");
                    check(countSignals() == 0, "Minus removes the existing rail signals");
                    screenshot(evidence / "mobile-signal-removed.png");
                    WindowManager::close(WindowType::construction);
                    Construction::openWithFlags(object);
                    ticks(engine);
                    auto* main = WindowManager::getMainWindow();
                    main->viewportZoomSet(ZoomLevel::full, false);
                    main->viewportCentreOnTile(signalPos);
                    main->flags &= ~WindowFlags::scrollingToLocation;
                    main->viewportsUpdatePosition();
                    const auto screen = main->viewports[0]->viewportToWindow(World::gameToScreen(signalPos + World::Pos3{ 16, 16, 0 }, WindowManager::getCurrentRotation()));
                    for (int dy = -8; dy <= 8 && transportCount() == railCount; dy += 4)
                    {
                        queueTap(touch, { static_cast<float>(screen.x), static_cast<float>(screen.y + dy) });
                        ticks(engine, 2);
                        tap(engine, touch, WindowType::topToolbar, WidgetId("mobile_remove"));
                    }
                    check(transportCount() == railCount - 1, "Reopened construction removes an existing track selected on the map");
                    std::cout << "PASS selected signal identification/removal and existing track removal after reopening construction\n";
                    screenshot(evidence / "mobile-old-track-removed.png");
                }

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

void runRemovalTouchChecks(OpenLoco::App::EngineSession& engine, SDL_Window* window, const fs::path& user)
{
    using namespace OpenLoco;
    using namespace OpenLoco::Ui;
    namespace C = Windows::Construction;
    fs::create_directories(user);
    Config::get().uiProfile = Config::UiProfile::mobile;
    App::GameTouch touch;
    touch.attach(window);
    WindowManager::closeAllFloatingWindows();
    Gui::applyUiProfile();
    SceneManager::setPauseFlag(PauseFlags::player);
    GameCommands::setUpdatingCompanyId(CompanyManager::getControllingId());
    // A private, empty patch makes the test independent of the scenario terrain.
    for (int16_t y = 32; y < 56; ++y)
    {
        for (int16_t x = 32; x < 56; ++x)
        {
            auto tile = World::TileManager::get(World::TilePos2{ x, y });
            check(tile.size() == 1, "Removal fixture uses empty terrain");
            auto* surface = tile.surface();
            surface->setBaseZ(8);
            surface->setClearZ(8);
            surface->setSlope(0);
            surface->setWater(0);
        }
    }
    uint8_t object = 0;
    while (object < 8 && ObjectManager::get<TrackObject>(object) == nullptr)
    {
        ++object;
    }
    check(object < 8, "Rail object available for removal fixture");
    std::array<World::Pos3, 6> rails;
    auto pos = World::Pos3{ 44 * 32, 44 * 32, 32 };
    const auto before = transportCount();
    for (auto& rail : rails)
    {
        rail = pos;
        GameCommands::TrackPlacementArgs args{};
        args.pos = pos;
        args.trackObjectId = object;
        args.bridge = 0xFF;
        check(GameCommands::doCommand(args, GameCommands::Flags::apply) != GameCommands::kFailure, "Build preexisting rail fixture");
        pos += World::TrackData::getUnkTrack(0).pos;
    }
    ticks(engine);
    // Use the actual dock icon to open, close and reopen construction.
    tap(engine, touch, WindowType::topToolbar, WidgetId("railroad_menu"));
    tap(engine, touch, WindowType::topToolbar, WidgetId("railroad_menu"));
    check(!WindowManager::find(WindowType::construction), "Dock closes construction");
    tap(engine, touch, WindowType::topToolbar, WidgetId("railroad_menu"));
    auto* main = WindowManager::getMainWindow();
    main->viewportZoomSet(ZoomLevel::full, false);
    main->viewportCentreOnTile(rails.back());
    main->flags &= ~WindowFlags::scrollingToLocation;
    main->viewportsUpdatePosition();
    ticks(engine);
    const auto pointAt = [&](World::Pos3 p, int offset = 0) {
        const auto screen = main->viewports[0]->viewportToWindow(World::gameToScreen(p + World::Pos3{ 16, 16, 0 }, WindowManager::getCurrentRotation()));
        return Ios::TouchPoint{ static_cast<float>(screen.x), static_cast<float>(screen.y + offset) };
    };
    const auto stationsAt = [](World::Pos3 p) {
        int count = 0;
        for (const auto& entry : World::TileManager::get(p))
        {
            count += entry.type() == World::ElementType::station && !entry.isGhost();
        }
        return count;
    };
    tap(engine, touch, WindowType::construction, WidgetId("tab_station"));
    auto* construction = WindowManager::find(WindowType::construction);
    construction->callPrepareDraw();
    check(construction->widgets[C::Station::widx::rotate].hidden, "Rail stations have no redundant rotation button");
    for (int i = 0; i < 2; ++i)
    {
        GameCommands::TrainStationPlacementArgs args{};
        args.pos = rails[i];
        args.trackObjectId = object;
        args.type = C::getConstructionState().lastSelectedStationType;
        check(GameCommands::doCommand(args, GameCommands::Flags::apply) != GameCommands::kFailure, "Build old rail-station fixture");
    }
    queueTap(touch, pointAt(rails[0], 6));
    ticks(engine);
    check(C::Construction::hasTouchRemovalTarget(), "Map contact selects an existing rail station");
    screenshot(user / "rail-station-selected.png");
    tap(engine, touch, WindowType::topToolbar, WidgetId("mobile_remove"));
    check(stationsAt(rails[0]) == 0 && stationsAt(rails[1]) == 1, "Minus deletes only the selected station module");
    check(transportCount() == before + 6, "Removing a rail station preserves its underlying rail");
    tap(engine, touch, WindowType::topToolbar, WidgetId("railroad_menu"));
    tap(engine, touch, WindowType::topToolbar, WidgetId("railroad_menu"));
    tap(engine, touch, WindowType::construction, WidgetId("tab_station"));
    queueTap(touch, pointAt(rails[1], 6));
    ticks(engine);
    tap(engine, touch, WindowType::topToolbar, WidgetId("mobile_remove"));
    check(stationsAt(rails[1]) == 0 && transportCount() == before + 6, "Reopened station tab removes an old module without removing track");
    screenshot(user / "rail-station-removed.png");
    tap(engine, touch, WindowType::construction, WidgetId("tab_construction"));
    const auto screen = main->viewports[0]->viewportToWindow(World::gameToScreen(rails.back() + World::Pos3{ 16, 16, 0 }, WindowManager::getCurrentRotation()));
    queueTap(touch, { static_cast<float>(screen.x), static_cast<float>(screen.y + 6) });
    ticks(engine);
    screenshot(user / "old-rail-selected.png");
    check(transportCount() == before + 6, "Selection alone does not remove rails");
    tap(engine, touch, WindowType::topToolbar, WidgetId("mobile_remove"));
    check(transportCount() == before + 5, "Reopened minus removes an old rail with a normal finger-sized contact");
    tap(engine, touch, WindowType::topToolbar, WidgetId("mobile_remove"));
    check(transportCount() == before + 4, "Repeated minus continues along old connected rails without placing a new piece");
    screenshot(user / "old-rail-removed.png");
    queueTap(touch, pointAt(rails[0], 6));
    ticks(engine);
    tap(engine, touch, WindowType::topToolbar, WidgetId("mobile_remove"));
    check(transportCount() == before + 3, "A different old rail can be selected while construction is connected");
    for (int i = 0; i < 3; ++i)
    {
        tap(engine, touch, WindowType::topToolbar, WidgetId("mobile_remove"));
    }
    check(transportCount() == before, "Deletion continues from either end of an old rail chain");
    std::cout << "PASS old rail removal from both ends, repeated minus, rail-station removal, and hidden station rotation\n";
    for (int8_t zoom = ZoomLevel::full; zoom <= ZoomLevel::eighth; ++zoom)
    {
        tap(engine, touch, WindowType::topToolbar, WidgetId("railroad_menu"));
        tap(engine, touch, WindowType::topToolbar, WidgetId("railroad_menu"));
        GameCommands::TrackPlacementArgs args{};
        args.pos = rails[2];
        args.trackObjectId = object;
        args.rotation = zoom;
        args.bridge = 0xFF;
        check(GameCommands::doCommand(args, GameCommands::Flags::apply) != GameCommands::kFailure, "Build independent rail selection fixture");
        main->viewportZoomSet(ZoomLevel{ zoom }, false);
        main->viewportCentreOnTile(args.pos);
        main->flags &= ~WindowFlags::scrollingToLocation;
        main->viewportsUpdatePosition();
        ticks(engine);
        queueTap(touch, pointAt(args.pos + World::Pos3{ 0, 64, 0 }));
        ticks(engine);
        check(!C::Construction::hasTouchRemovalTarget(), "Empty terrain never selects a neighbouring rail for removal");
        tap(engine, touch, WindowType::topToolbar, WidgetId("mobile_remove"));
        check(transportCount() == before + 1, "Minus on empty terrain does not delete a previous target");
        queueTap(touch, pointAt(args.pos, std::max(1, 12 >> zoom)));
        ticks(engine);
        check(C::Construction::hasTouchRemovalTarget(), "Tile-sized rail target works at every native zoom and orientation");
        screenshot(user / ("old-rail-zoom-" + std::to_string(zoom) + ".png"));
        tap(engine, touch, WindowType::topToolbar, WidgetId("mobile_remove"));
        check(transportCount() == before, "Minus removes the selected old rail at every zoom and orientation");
    }
    std::cout << "PASS tile-sized rail targets at full, half, quarter and eighth zoom, all four orientations, and empty-tile safety\n";
    tap(engine, touch, WindowType::topToolbar, WidgetId("road_menu"));
    const auto road = C::getConstructionState().trackType & 0x7F;
    const World::Pos3 roadPos{ 44 * 32, 48 * 32, 32 };
    GameCommands::RoadPlacementArgs roadArgs{};
    roadArgs.pos = roadPos;
    roadArgs.roadObjectId = road;
    roadArgs.bridge = 0xFF;
    check(GameCommands::doCommand(roadArgs, GameCommands::Flags::apply) != GameCommands::kFailure, "Build old road fixture");
    tap(engine, touch, WindowType::construction, WidgetId("tab_station"));
    GameCommands::RoadStationPlacementArgs stopArgs{};
    stopArgs.pos = roadPos;
    stopArgs.roadObjectId = road;
    stopArgs.type = C::getConstructionState().lastSelectedStationType;
    check(GameCommands::doCommand(stopArgs, GameCommands::Flags::apply) != GameCommands::kFailure, "Build old road-station fixture");
    main->viewportZoomSet(ZoomLevel::full, false);
    main->viewportCentreOnTile(roadPos);
    main->flags &= ~WindowFlags::scrollingToLocation;
    main->viewportsUpdatePosition();
    ticks(engine);
    queueTap(touch, pointAt(roadPos, 6));
    ticks(engine);
    screenshot(user / "road-station-selected.png");
    tap(engine, touch, WindowType::topToolbar, WidgetId("mobile_remove"));
    check(stationsAt(roadPos) == 0 && transportCount() == before + 1, "Road-station removal preserves the road");
    tap(engine, touch, WindowType::construction, WidgetId("tab_construction"));
    queueTap(touch, pointAt(roadPos, 6));
    ticks(engine);
    tap(engine, touch, WindowType::topToolbar, WidgetId("mobile_remove"));
    check(transportCount() == before, "The same minus action removes an old road after its station is removed");
    std::cout << "PASS road-station and road removal through raw touch\n";
    tap(engine, touch, WindowType::topToolbar, WidgetId("railroad_menu"));
    GameCommands::TrackPlacementArgs curve{};
    curve.pos = rails[2];
    curve.trackObjectId = object;
    curve.trackId = 4; // A multi-tile small curve.
    curve.bridge = 0xFF;
    check(GameCommands::doCommand(curve, GameCommands::Flags::apply) != GameCommands::kFailure, "Build old multi-tile curve fixture");
    const auto pieces = World::TrackData::getTrackPiece(curve.trackId);
    const auto& part = pieces.back();
    const auto selected = curve.pos + World::Pos3{ part.x, part.y, part.z };
    main->viewportCentreOnTile(selected);
    main->flags &= ~WindowFlags::scrollingToLocation;
    main->viewportsUpdatePosition();
    ticks(engine);
    queueTap(touch, pointAt(selected, 6));
    ticks(engine);
    screenshot(user / "old-curve-selected.png");
    tap(engine, touch, WindowType::topToolbar, WidgetId("mobile_remove"));
    check(transportCount() == before, "Selecting a non-origin tile removes the whole old curve at the correct origin");
    std::cout << "PASS multi-tile curve removal from a non-origin tile\n";
    touch.detach();
    WindowManager::closeAllFloatingWindows();
}

void runGameplayInputChecks(OpenLoco::App::EngineSession& engine, SDL_Window* window)
{
    using namespace OpenLoco;
    using namespace OpenLoco::Ui;
    App::GameTouch touch;
    touch.attach(window);
    try
    {
        SceneManager::setPauseFlag(PauseFlags::player);
        ticks(engine);
        if (Ui::isMobileUi())
        {
            tap(engine, touch, WindowType::topToolbar, WidgetId("mobile_settings"));
            check(WindowManager::find(WindowType::options), "Resumed Mobile toolbar responds to touch");
            tap(engine, touch, WindowType::options, WidgetId("close_button"));
        }
        else
        {
            tap(engine, touch, WindowType::topToolbar, WidgetId("loadsave_menu"));
            check(WindowManager::find(WindowType::dropdown), "Resumed Classic toolbar responds to touch");
            Input::cancelTouchPointer();
        }
        auto* main = WindowManager::getMainWindow();
        const auto before = main->viewportConfigurations[0].savedViewX;
        finger(touch, SDL_EVENT_FINGER_DOWN, { 600, 350 });
        finger(touch, SDL_EVENT_FINGER_MOTION, { 660, 350 });
        finger(touch, SDL_EVENT_FINGER_UP, { 660, 350 });
        ticks(engine);
        check(main->viewportConfigurations[0].savedViewX != before, "Resumed map responds to touch panning");
    }
    catch (...)
    {
        touch.detach();
        throw;
    }
    touch.detach();
}

void runMainMenuInputChecks(OpenLoco::App::EngineSession& engine, SDL_Window* window)
{
    using namespace OpenLoco;
    using namespace OpenLoco::Ui;
    App::GameTouch touch;
    touch.attach(window);
    try
    {
        tap(engine, touch, WindowType::titleMenu, WidgetId("scenario_list_btn"));
        check(WindowManager::find(WindowType::scenarioSelect), "Fresh main menu responds to New Game touch");
        WindowManager::close(WindowType::scenarioSelect);
    }
    catch (...)
    {
        touch.detach();
        throw;
    }
    touch.detach();
}

void runTouchChecks(OpenLoco::App::EngineSession& engine, SDL_Window* window, const fs::path& user)
{
    using namespace OpenLoco;
    using namespace OpenLoco::Ui;
    App::GameTouch touch;
    touch.attach(window);
    renderChecks();
    try
    {
        std::cerr << "CHECK start touch regression\n";
        // Complete/dismiss the scenario's owner naming prompt through raw taps.
        if (WindowManager::find(WindowType::textInput))
        {
            tap(engine, touch, WindowType::textInput, WidgetId("input"));
            check(SDL_TextInputActive(window), "Owner textbox brings up keyboard");
            tap(engine, touch, WindowType::textInput, WidgetId("close"));
            check(!SDL_TextInputActive(window), "Closing text dialog hides keyboard");
        }
        std::cerr << "CHECK open classic shop\n";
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
        Windows::Construction::openWithFlags(0);
        ticks(engine);
        auto* classicBuild = WindowManager::find(WindowType::construction);
        if (!classicBuild->isDisabled(Windows::Construction::Common::widx::tab_signal))
        {
            tap(engine, touch, WindowType::construction, WidgetId("tab_signal"));
            classicBuild = WindowManager::find(WindowType::construction);
            for (const auto& widget : classicBuild->widgets)
            {
                if (widget.id == WidgetId("auto_mode"))
                {
                    check(widget.height() >= 40, "Classic auto signal checkbox has a larger touch target");
                }
                if (widget.type == WidgetType::tab && !widget.hidden)
                {
                    check(widget.right < classicBuild->width - 48, "Classic construction tabs stay clear of the enlarged close button");
                }
            }
            screenshot(user / "classic-auto-signal.png");
        }
        tap(engine, touch, WindowType::construction, WidgetId("close_button"));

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
        tap(engine, touch, WindowType::topToolbar, WidgetId("cheats_menu"));
        check(WindowManager::find(WindowType::dropdown) != nullptr, "Mobile gear opens the native cheats and sandbox menu");
        screenshot(user / "mobile-gear-menu.png");
        Input::cancelTouchPointer();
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
        check(WindowManager::find(WindowType::buildVehicle) && WindowManager::find(WindowType::vehicle), "Purchase shows live consist details alongside the shop");
        auto* liveDetails = WindowManager::find(WindowType::vehicle);
        auto* shop = WindowManager::find(WindowType::buildVehicle);
        check(shop->y + shop->height <= liveDetails->y, "Live consist details are docked below purchase screen");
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
            check(WindowManager::find(WindowType::buildVehicle) && WindowManager::find(WindowType::vehicle), "Each carriage purchase keeps the shop and live consist open");
            check(CompanyManager::getPlayerCompany()->cash.asInt64() < before, "Each carriage purchase pays once");
        }
        auto consist = Vehicles::Vehicle(trainId);
        check(std::distance(consist.cars.begin(), consist.cars.end()) == 11, "One engine and ten cars share the same train");
        auto* followMain = WindowManager::getMainWindow();
        const auto focus = consist.veh2->id;
        for (const auto point : { Ios::TouchPoint{ 700, 320 }, widgetPoint(WindowType::topToolbar, WidgetId("mobile_status")) })
        {
            const auto viewX = followMain->viewports[0]->viewX;
            const auto viewY = followMain->viewports[0]->viewY;
            followMain->viewportConfigurations[0].viewportTargetSprite = focus;
            finger(touch, SDL_EVENT_FINGER_DOWN, point);
            touch.process();
            check(followMain->viewportConfigurations[0].viewportTargetSprite == EntityId::null, "Any touch immediately cancels vehicle follow, including toolbar touches");
            check(followMain->viewportConfigurations[0].savedViewX == viewX && followMain->viewportConfigurations[0].savedViewY == viewY, "Canceling follow retains the current camera position");
            touch.cancel();
            touch.process();
        }
        screenshot(user / "mobile-purchase-stays-open.png");
        std::cout << "PASS immediate follow cancellation from map and toolbar contact without camera snap\n";
        check(CompanyManager::getPlayerCompany()->cash.asInt64() < engineCash, "Only explicit carriage purchases spend money");
        tap(engine, touch, WindowType::buildVehicle, WidgetId("mobile_shop_view"));
        check(!WindowManager::find(WindowType::buildVehicle) && WindowManager::find(WindowType::vehicle), "View vehicle navigates to full train details");
        screenshot(user / "mobile-purchased-vehicle-details.png");
        for (const auto* tab : { "tabMain", "tabDetails", "tabCargo", "tabFinances", "tabRoute" })
        {
            tap(engine, touch, WindowType::vehicle, WidgetId(tab));
            auto* viewer = WindowManager::find(WindowType::vehicle);
            for (const auto& widget : viewer->widgets)
            {
                if (!widget.hidden && (widget.type == WidgetType::button || widget.type == WidgetType::buttonWithImage))
                {
                    check(widget.top >= 0 && widget.bottom < viewer->height && widget.left >= 0 && widget.right < viewer->width, "Every owned-vehicle action fits its mobile panel");
                }
            }
            screenshot(user / (std::string("vehicle-") + tab + ".png"));
        }
        WindowManager::closeAllFloatingWindows();
        Windows::Cheats::open();
        for (const char* tab : { "tab_finances", "tab_companies", "tab_vehicles", "tab_towns" })
        {
            tap(engine, touch, WindowType::cheats, WidgetId(tab));
            auto* cheatWindow = WindowManager::find(WindowType::cheats);
            check(cheatWindow->touchRenderScale > 1.5f && cheatWindow->height <= Ui::height() - 100, "Every cheat tab has enlarged controls and text");
            screenshot(user / (std::string("cheats-") + tab + ".png"));
        }
        tap(engine, touch, WindowType::cheats, WidgetId("tab_finances"));
        tap(engine, touch, WindowType::cheats, WidgetId("cash_step_value"));
        check(WindowManager::find(WindowType::textInput) && SDL_TextInputActive(window), "Financial cheat accepts software-keyboard text");
        SDL_Event amount{};
        amount.type = SDL_EVENT_TEXT_INPUT;
        amount.text.text = "2500";
        Input::processEvent(amount);
        ticks(engine);
        tap(engine, touch, WindowType::textInput, WidgetId("ok"));
        check(!WindowManager::find(WindowType::textInput), "Financial cheat commits typed amount");
        auto* finances = WindowManager::find(WindowType::cheats);
        finances->callPrepareDraw();
        const auto cashWidget = std::find_if(finances->widgets.begin(), finances->widgets.end(), [](const auto& widget) { return widget.id == WidgetId("cash_step_value"); });
        currency32_t cashAmount = 0;
        std::memcpy(&cashAmount, cashWidget->textArgs.data(), sizeof(cashAmount));
        const auto currencyMultiplier = 1 << ObjectManager::get<CurrencyObject>()->factor;
        check(cashAmount * currencyMultiplier == 2500, "Typed financial amount displays exactly the entered currency value");
        const auto cashBeforeCheat = CompanyManager::getPlayerCompany()->cash.asInt64();
        tap(engine, touch, WindowType::cheats, WidgetId("cash_step_apply"));
        check(CompanyManager::getPlayerCompany()->cash.asInt64() == cashBeforeCheat + cashAmount, "Cash cheat adds exactly the displayed amount");
        std::cout << "PASS typed cash amount preserves displayed currency and applies the exact value\n";
        tap(engine, touch, WindowType::cheats, WidgetId("hold_year"));
        check(isYearHeld(), "Hold-year checkbox works through touch");
        tap(engine, touch, WindowType::cheats, WidgetId("hold_year"));
        tap(engine, touch, WindowType::cheats, WidgetId("close_button"));
        Windows::Vehicle::Details::open(EntityManager::get<Vehicles::VehicleBase>(trainId));
        ticks(engine);
        tap(engine, touch, WindowType::vehicle, WidgetId("tabDetails"));
        cloneChecks(engine, touch, trainId, user);

        WindowManager::closeAllFloatingWindows();
        for (auto& industry : IndustryManager::industries())
        {
            Windows::Industry::open(industry.id());
            ticks(engine);
            check(WindowManager::find(WindowType::industry)->touchRenderScale == 1.0f && WindowManager::find(WindowType::industry)->width >= 600, "Industry information uses a reflowed Mobile panel");
            screenshot(user / "industry-enlarged.png");
            WindowManager::closeAllFloatingWindows();
            break;
        }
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
        WindowManager::closeAllFloatingWindows();
        bool inspectedStation = false;
        for (auto& station : StationManager::stations())
        {
            Windows::Station::open(station.id());
            ticks(engine);
            check(WindowManager::find(WindowType::station)->touchRenderScale == 1.0f && WindowManager::find(WindowType::station)->width >= 600, "Station information uses a reflowed Mobile panel");
            screenshot(user / "station-enlarged.png");
            for (const auto* tab : { "tab_cargo", "tab_cargo_ratings" })
            {
                tap(engine, touch, WindowType::station, WidgetId(tab));
                screenshot(user / (std::string("station-") + tab + ".png"));
            }
            tap(engine, touch, WindowType::station, WidgetId("close_button"));
            inspectedStation = true;
            break;
        }
        check(inspectedStation, "Inspect an actually built station through its enlarged tabs");
        std::cout << "PASS Mobile settings, persisted profile, select/stats/Buy, track/road/station/signal previews and explicit Build\n";
        // Compare UI input alone, excluding town/AI changes to the road network.
        SceneManager::setPauseFlag(PauseFlags::player);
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
        std::cout << "CHECK profile cleanup tool=" << Input::hasFlag(Input::Flags::toolActive) << " preview=" << Ui::hasTouchBuildPreview() << " transport-before=" << countBeforeProfile << " after=" << transportCount() << '\n';
        check(!Input::hasFlag(Input::Flags::toolActive), "Profile switch cancels the construction tool");
        check(!Ui::hasTouchBuildPreview(), "Profile switch discards the pending construction preview");
        check(transportCount() == countBeforeProfile, "Profile switch never builds or removes track");
        tap(engine, touch, WindowType::options, WidgetId("close_button"));
        check(WindowManager::find(WindowType::topToolbar)->height == 28, "Classic toolbar geometry restored");
        screenshot(user / "classic-restored.png");
        SceneManager::unsetPauseFlag(PauseFlags::player);
        const auto originalFlags = getGameState().flags;
        const auto originalDay = getCurrentDay();
        const auto originalDate = getCurrentDate();
        const auto originalProgress = getDayProgression();
        const auto originalCalendarYear = getGameState().currentYear;
        setYearHeld(true);
        const auto heldYear = getCurrentYear();
        setDayProgression(65535);
        ticks(engine, 4);
        check(getCurrentDay() == originalDay + 1 && getCurrentYear() == heldYear, "Hold year keeps daily simulation and cargo clock running");
        getGameState().currentYear += 2;
        check(getCurrentYear() == heldYear, "Hold year stops technology year progression");
        setYearHeld(false);
        check(getCurrentYear() == heldYear, "Releasing hold resumes from chosen era without a jump");
        getGameState().currentYear++;
        check(getCurrentYear() == heldYear + 1, "Year advances normally after release");
        getGameState().flags = originalFlags;
        setCurrentDay(originalDay);
        setDate(originalDate);
        getGameState().currentYear = originalCalendarYear;
        setDayProgression(originalProgress);
        std::cout << "PASS held era, economic/cargo time and release without date jump\n";
        engine.suspend();
        engine.resume();
        check(engine.running() && SceneManager::getCurrentScene() == SceneManager::SceneId::gameplay, "Suspending and resuming keeps the same gameplay session");
        engine.checkpoint();
        check(S5::readSaveDetails(user / "Recovery" / "session.sv5") != nullptr, "Gameplay recovery checkpoint can be read back");
    }
    catch (...)
    {
        touch.detach();
        throw;
    }
    touch.detach();
}

void runEditorTouchChecks(OpenLoco::App::EngineSession& engine, SDL_Window* window, const fs::path& user)
{
    using namespace OpenLoco;
    using namespace OpenLoco::Ui;
    App::GameTouch touch;
    touch.attach(window);
    Windows::LandscapeGeneration::open();
    ticks(engine);
    auto* landscape = WindowManager::find(WindowType::landscapeGeneration);
    check(landscape != nullptr, "Terrain controls opened");
    const auto originalYear = Scenario::getOptions().scenarioStartYear;
    // Freeze simulation so farm maintenance and seasonal updates cannot be
    // mistaken for an input command changing map data.
    const bool wasPlayerPaused = (SceneManager::getPauseFlags() & PauseFlags::player) != PauseFlags::none;
    SceneManager::setPauseFlag(PauseFlags::player);
    const auto originalTransport = transportCount();
    const auto terrainHash = [] {
        std::vector<std::array<int, 9>> result;
        for (int16_t y = 0; y < World::kMapRows; ++y)
        {
            for (int16_t x = 0; x < World::kMapColumns; ++x)
            {
                for (const auto& element : World::TileManager::get(World::TilePos2{ x, y }))
                {
                    if (element.isGhost())
                    {
                        continue;
                    }
                    std::array<int, 9> record{ x, y, static_cast<int>(element.type()), element.baseZ(), element.clearZ(), element.occupiedQuarter(), 0, 0, 0 };
                    if (const auto* surface = element.as<World::SurfaceElement>())
                    {
                        record[6] = surface->slope();
                        record[7] = surface->water();
                        record[8] = surface->terrain();
                    }
                    result.push_back(record);
                }
            }
        }
        return result;
    };
    const auto originalTerrain = terrainHash();
    const auto traceTerrain = [&](const char* phase) {
        const auto after = terrainHash();
        if (after == originalTerrain)
        {
            return;
        }
        std::cout << "CHECK geometry phase=" << phase << " sizes=" << originalTerrain.size() << ',' << after.size() << '\n';
        for (size_t i = 0, shown = 0; i < std::min(after.size(), originalTerrain.size()) && shown < 5; ++i)
        {
            if (after[i] != originalTerrain[i])
            {
                std::cout << "before";
                for (const auto value : originalTerrain[i])
                {
                    std::cout << ' ' << value;
                }
                std::cout << " after";
                for (const auto value : after[i])
                {
                    std::cout << ' ' << value;
                }
                std::cout << '\n';
                ++shown;
            }
        }
    };
    tap(engine, touch, WindowType::landscapeGeneration, WidgetId("start_year"));
    check(WindowManager::find(WindowType::textInput) != nullptr, "Numeric field opens text input");
    check(SDL_TextInputActive(window), "Numeric field starts the software keyboard");
    auto replaceText = [&](const char* value) {
        for (int i = 0; i < 16; ++i)
        {
            SDL_Event event{};
            event.type = SDL_EVENT_KEY_DOWN;
            event.key.key = SDLK_BACKSPACE;
            Input::processEvent(event);
        }
        SDL_Event event{};
        event.type = SDL_EVENT_TEXT_INPUT;
        event.text.text = value;
        Input::processEvent(event);
        ticks(engine);
    };
    traceTerrain("opened");
    replaceText("1947");
    traceTerrain("typed valid");
    tap(engine, touch, WindowType::textInput, WidgetId("ok"));
    check(!WindowManager::find(WindowType::textInput), "Valid number commits and closes");
    check(Scenario::getOptions().scenarioStartYear == 1947, "Typed year reaches native editor setting");
    traceTerrain("committed valid");
    tap(engine, touch, WindowType::landscapeGeneration, WidgetId("start_year"));
    replaceText("999999");
    tap(engine, touch, WindowType::textInput, WidgetId("ok"));
    check(WindowManager::find(WindowType::textInput) != nullptr, "Out of range year stays editable");
    check(Scenario::getOptions().scenarioStartYear == 1947, "Rejected year restores original value");
    tap(engine, touch, WindowType::textInput, WidgetId("close"));
    check(transportCount() == originalTransport, "Typing cannot change terrain or construction");
    traceTerrain("rejected invalid");
    check(terrainHash() == originalTerrain, "Numeric text entry preserves terrain heights, slopes, water, materials and element placement");
    screenshot(user / "editor-large-controls.png");
    for (const auto* tab : { "tab_land", "tab_water", "tab_forests", "tab_towns", "tab_industries", "tab_options" })
    {
        tap(engine, touch, WindowType::landscapeGeneration, WidgetId(tab));
        landscape = WindowManager::find(WindowType::landscapeGeneration);
        check(landscape->height <= Ui::height() - 64, "Editor panel stays above navigation");
        screenshot(user / (std::string("editor-") + tab + ".png"));
    }
    tap(engine, touch, WindowType::landscapeGeneration, WidgetId("tab_forests"));
    const auto minAltitude = Scenario::getOptions().minAltitudeForTrees;
    const auto maxAltitude = Scenario::getOptions().maxAltitudeForTrees;
    tap(engine, touch, WindowType::landscapeGeneration, WidgetId("min_altitude_for_trees"));
    replaceText("99999");
    tap(engine, touch, WindowType::textInput, WidgetId("ok"));
    check(Scenario::getOptions().minAltitudeForTrees == minAltitude && Scenario::getOptions().maxAltitudeForTrees == maxAltitude, "Rejected numeric input restores linked bounds too");
    tap(engine, touch, WindowType::textInput, WidgetId("close"));
    Scenario::getOptions().scenarioStartYear = originalYear;
    if (!wasPlayerPaused)
    {
        SceneManager::unsetPauseFlag(PauseFlags::player);
    }
    std::cout << "PASS editor numeric keyboard, valid and invalid year, cancel and terrain integrity\n";
    const auto stepBeforeCheckpoint = EditorController::getCurrentStep();
    engine.checkpoint();
    const auto recoveredOptions = S5::readScenarioOptions(user / "Recovery" / "session.sv5");
    check(recoveredOptions && recoveredOptions->editorStep == stepBeforeCheckpoint, "Recovery checkpoint retains editor options and editing step");
    // Saving uses a long writable path, representative of the app's iOS container.
    auto& options = Scenario::getOptions();
    std::snprintf(options.scenarioName, sizeof(options.scenarioName), "%s", "Touch editor save");
    ModalFeed cancelFeed{ &touch, window, false };
    Input::setTouchInputHook(ModalFeed::pump, &cancelFeed);
    check(!Game::saveScenarioOpen(), "Cancel scenario save returns without hanging");
    Input::setTouchInputHook(nullptr, nullptr);
    ModalFeed saveFeed{ &touch, window, true };
    Input::setTouchInputHook(ModalFeed::pump, &saveFeed);
    EditorController::goToNextStep();
    check(EditorController::getCurrentStep() == EditorController::Step::scenarioOptions, "Reach scenario options");
    for (const char* tab : { "tab_challenge", "tab_companies", "tab_finances", "tab_scenario" })
    {
        tap(engine, touch, WindowType::scenarioOptions, WidgetId(tab));
        auto* optionsWindow = WindowManager::find(WindowType::scenarioOptions);
        check(optionsWindow->y + optionsWindow->height < Ui::height() - 60, "Scenario options stay above step navigation");
        check(optionsWindow->touchRenderScale == 1.0f, "Scenario options use individually arranged touch controls");
        for (const auto& control : optionsWindow->widgets)
        {
            if (control.hidden)
            {
                continue;
            }
            if (control.type == WidgetType::button || control.type == WidgetType::textbox || control.type == WidgetType::combobox || control.type == WidgetType::checkbox || control.type == WidgetType::tab)
            {
                check(control.height() >= 44 && control.width() >= 44, "Every scenario option has a full-size touch target");
            }
        }
        if (std::string_view(tab) == "tab_companies")
        {
            const auto forbidden = getGameState().forbiddenVehiclesPlayers;
            tap(engine, touch, WindowType::scenarioOptions, WidgetId("player_forbid_trains"));
            check(getGameState().forbiddenVehiclesPlayers != forbidden, "Touch checkbox changes the selected vehicle permission");
            tap(engine, touch, WindowType::scenarioOptions, WidgetId("player_forbid_trains"));
            check(getGameState().forbiddenVehiclesPlayers == forbidden, "Touch checkbox restores the selected permission");
            const auto intelligence = getGameState().preferredAIIntelligence;
            tap(engine, touch, WindowType::scenarioOptions, WidgetId("preferred_intelligence_btn"));
            check(WindowManager::find(WindowType::dropdown) != nullptr, "Touch company preference opens dropdown");
            queueTap(touch, row(1));
            ticks(engine);
            check(getGameState().preferredAIIntelligence == 1, "Touch company preference accepts a choice");
            getGameState().preferredAIIntelligence = intelligence;
        }
        if (std::string_view(tab) == "tab_finances")
        {
            const auto interest = getGameState().loanInterestRate;
            tap(engine, touch, WindowType::scenarioOptions, WidgetId("loan_interest_rate"));
            check(WindowManager::find(WindowType::textInput) != nullptr, "Touch loan interest accepts typed input");
            replaceText("7");
            tap(engine, touch, WindowType::textInput, WidgetId("ok"));
            check(getGameState().loanInterestRate == 7, "Typed interest reaches scenario setting");
            getGameState().loanInterestRate = interest;
        }
        screenshot(user / (std::string("options-") + tab + ".png"));
    }
    EditorController::goToNextStep();
    Input::setTouchInputHook(nullptr, nullptr);
    ticks(engine, 4);
    check(fs::is_regular_file(user / "Scenarios" / "Touch editor save.SC5"), "Editor exports actual SC5 to user scenarios");
    check(fs::is_regular_file(ScenarioManager::getScenarioPath("custom__Touch editor save.SC5")), "Saved scenario is discoverable");
    check(!WindowManager::find(WindowType::fileBrowserPrompt), "Scenario save closes modal");
    std::cout << "PASS scenario save and cancel through touch, writable SC5 and catalogue resolution\n";
    touch.detach();
}

void runObjectTouchChecks(OpenLoco::App::EngineSession& engine, SDL_Window* window, const fs::path& user)
{
    using namespace OpenLoco;
    using namespace OpenLoco::Ui;
    App::GameTouch touch;
    touch.attach(window);
    tap(engine, touch, WindowType::objectSelection, WidgetId("filterDropdown"));
    queueTap(touch, row(1));
    ticks(engine);
    auto* objectWindow = WindowManager::find(WindowType::objectSelection);
    for (int primary = 0; primary < 12; ++primary)
    {
        objectWindow->callPrepareDraw();
        const auto id = WidgetId("primaryTab1");
        const int index = 4 + primary;
        if (objectWindow->widgets[index].hidden)
        {
            continue;
        }
        objectWindow->callOnMouseUp(index, objectWindow->widgets[index].id);
        objectWindow->callPrepareDraw();
        for (int secondary = 0; secondary < 8; ++secondary)
        {
            const auto& widget = objectWindow->widgets[20 + secondary];
            if (widget.hidden)
            {
                continue;
            }
            const auto subId = widget.id;
            tap(engine, touch, WindowType::objectSelection, subId);
            check(objectWindow->currentSecondaryTab == secondary, "Asset sub-tab responds to raw touch");
        }
    }
    tap(engine, touch, WindowType::objectSelection, WidgetId("primaryTab9"));
    auto* selectionWindow = WindowManager::find(WindowType::objectSelection);
    const auto before = ObjectManager::getCurrentSelectionList().objectFlags;
    auto point = widgetPoint(WindowType::objectSelection, WidgetId("scrollview"));
    for (const auto& widget : selectionWindow->widgets)
    {
        if (widget.id == WidgetId("scrollview"))
        {
            point.y = selectionWindow->y + widget.top + 20;
        }
    }
    const auto firstY = point.y;
    bool optional = false;
    for (int i = 0; i < 10; ++i)
    {
        point.y = firstY + i * 40;
        queueTap(touch, point);
        ticks(engine);
        const auto index = selectionWindow->rowHover;
        if (index >= 0 && (ObjectManager::getCurrentSelectionList().objectFlags[index] & ObjectManager::SelectedObjectsFlags::selected) == ObjectManager::SelectedObjectsFlags::none)
        {
            optional = true;
            break;
        }
    }
    check(optional, "Optional bridge is available for toggle test");
    const auto selected = selectionWindow->rowHover;
    check(selected >= 0, "Touch selects asset info");
    check(ObjectManager::getCurrentSelectionList().objectFlags == before, "Asset selection only previews, never toggles");
    const auto initial = ObjectManager::getCurrentSelectionList().objectFlags[selected];
    screenshot(user / "object-before-toggle.png");
    tap(engine, touch, WindowType::objectSelection, WidgetId("touch_toggle_asset"));
    std::cout << "CHECK asset tab=" << selectionWindow->currentTab << " name=" << ObjectManager::getObjectInIndex(selected)._name << " initial=" << int(initial) << " after=" << int(ObjectManager::getCurrentSelectionList().objectFlags[selected]) << " error=" << GameCommands::getErrorText() << '\n';
    screenshot(user / "object-after-toggle.png");
    check(ObjectManager::getCurrentSelectionList().objectFlags[selected] != initial, "Dedicated button toggles selected asset");
    tap(engine, touch, WindowType::objectSelection, WidgetId("touch_toggle_asset"));
    check(ObjectManager::getCurrentSelectionList().objectFlags == before, "Second toggle restores asset selection");
    finger(touch, SDL_EVENT_FINGER_DOWN, point);
    finger(touch, SDL_EVENT_FINGER_MOTION, { point.x, point.y + 70 });
    finger(touch, SDL_EVENT_FINGER_UP, { point.x, point.y + 70 });
    ticks(engine);
    check(ObjectManager::getCurrentSelectionList().objectFlags == before, "Scrolling cannot change enabled assets");
    const auto offsetBefore = selectionWindow->scrollAreas[0].contentOffsetY;
    finger(touch, SDL_EVENT_FINGER_DOWN, point);
    finger(touch, SDL_EVENT_FINGER_MOTION, { point.x, point.y - 70 });
    finger(touch, SDL_EVENT_FINGER_UP, { point.x, point.y - 70 });
    ticks(engine);
    check(selectionWindow->scrollAreas[0].contentOffsetY - offsetBefore <= 70, "Asset scrolling follows finger distance without scrollbar amplification");
    screenshot(user / "object-preview-toggle.png");
    tap(engine, touch, WindowType::objectSelection, WidgetId("primaryTab1"));
    touch.detach();
    std::cout << "PASS asset preview, explicit toggle and drag scrolling\n";
}

void runCloneTouchChecks(OpenLoco::App::EngineSession& engine, SDL_Window* window, OpenLoco::EntityId trainId, const fs::path& user)
{
    using namespace OpenLoco;
    using namespace OpenLoco::Ui;
    Config::get().uiProfile = Config::UiProfile::mobile;
    App::GameTouch touch;
    touch.attach(window);
    Windows::Vehicle::Details::open(EntityManager::get<Vehicles::VehicleBase>(trainId));
    ticks(engine);
    cloneChecks(engine, touch, trainId, user);
    touch.detach();
    WindowManager::closeAllFloatingWindows();
}

void runDec18TouchChecks(OpenLoco::App::EngineSession& engine, SDL_Window* window, const fs::path& user)
{
    using namespace OpenLoco;
    using namespace OpenLoco::Ui;
    Config::get().uiProfile = Config::UiProfile::mobile;
    App::GameTouch touch;
    touch.attach(window);
    WindowManager::closeAllFloatingWindows();
    Gui::applyUiProfile();
    SceneManager::setPauseFlag(PauseFlags::player);
    GameCommands::setUpdatingCompanyId(CompanyManager::getControllingId());
    const auto create = [](uint16_t model, EntityId head = EntityId::null) {
        GameCommands::VehicleCreateArgs args{};
        args.vehicleId = head;
        args.vehicleType = model;
        const auto result = GameCommands::doCommand(args, GameCommands::Flags::apply | GameCommands::Flags::noErrorWindow);
        check(result != GameCommands::kFailure, "Create replacement fixture");
        return head == EntityId::null ? GameCommands::getLegacyReturnState().lastCreatedVehicleId : head;
    };
    const auto orders = [](EntityId id) {
        std::vector<uint64_t> result;
        for (const auto& order : Vehicles::OrderRingView(EntityManager::get<Vehicles::VehicleHead>(id)->orderTableOffset))
        {
            result.push_back(order.getRaw());
        }
        return result;
    };
    const auto addWaypoint = [](EntityId id) {
        auto* head = EntityManager::get<Vehicles::VehicleHead>(id);
        Vehicles::OrderRouteWaypoint waypoint(World::TilePos2{ 40, 40 }, 0, 0, 0);
        GameCommands::VehicleOrderInsertArgs args{};
        args.head = id;
        args.orderOffset = head->sizeOfOrderTable - 1;
        args.rawOrder = waypoint.getRaw();
        check(GameCommands::doCommand(args, GameCommands::Flags::apply) != GameCommands::kFailure, "Add route for replacement");
    };
    uint16_t engineModel = 0xFFFF;
    for (uint16_t i = 0; i < ObjectManager::getMaxObjects(ObjectType::vehicle); ++i)
    {
        auto* obj = ObjectManager::get<VehicleObject>(i);
        if (obj && obj->type == VehicleType::train && obj->power > 0)
        {
            engineModel = i;
            break;
        }
    }
    check(engineModel != 0xFFFF, "Powered rail vehicle loaded");
    const auto trainId = create(engineModel);
    auto* trainHead = EntityManager::get<Vehicles::VehicleHead>(trainId);
    const auto oldEngine = (*Vehicles::Vehicle(*trainHead).cars.begin()).front->id;
    uint16_t wagonModel = 0xFFFF;
    for (uint16_t i = 0; i < ObjectManager::getMaxObjects(ObjectType::vehicle); ++i)
    {
        auto* obj = ObjectManager::get<VehicleObject>(i);
        if (!obj || obj->type != VehicleType::train || obj->power != 0)
        {
            continue;
        }
        GameCommands::VehicleCreateArgs args{};
        args.vehicleId = trainId;
        args.vehicleType = i;
        if (GameCommands::doCommand(args, GameCommands::Flags::noErrorWindow) != GameCommands::kFailure)
        {
            wagonModel = i;
            break;
        }
    }
    check(wagonModel != 0xFFFF, "Compatible wagon loaded");
    for (int i = 0; i < 3; ++i)
    {
        create(wagonModel, trainId);
    }
    std::vector<EntityId> wagons;
    for (const auto& car : Vehicles::Vehicle(*trainHead).cars)
    {
        if (car.front->id != oldEngine)
        {
            wagons.push_back(car.front->id);
        }
    }
    addWaypoint(trainId);
    const auto originalOrders = orders(trainId);
    Windows::Vehicle::Details::open(trainHead);
    ticks(engine);
    tap(engine, touch, WindowType::vehicle, WidgetId("tabDetails"));
    auto* detail = WindowManager::find(WindowType::vehicle);
    auto componentPoint = widgetPoint(WindowType::vehicle, WidgetId("carList"));
    const auto& list = *std::find_if(detail->widgets.begin(), detail->widgets.end(), [](const auto& w) { return w.id == WidgetId("carList"); });
    componentPoint.y = detail->y + list.top + detail->rowHeight / 2;
    queueTap(touch, componentPoint);
    ticks(engine);
    check(detail->selectedVehicleComponent == oldEngine, "Touch selects only the engine for replacement");
    screenshot(user / "replace-engine-selected.png");
    tap(engine, touch, WindowType::vehicle, WidgetId("replace_vehicle"));
    auto* shop = WindowManager::find(WindowType::buildVehicle);
    check(shop != nullptr, "Replace opens model picker");
    int rowIndex = -1;
    for (int i = 0; i < shop->rowCount; ++i)
    {
        if (shop->rowInfo[i] == engineModel)
        {
            rowIndex = i;
        }
    }
    check(rowIndex >= 0, "Compatible engine offered for replacement");
    auto item = widgetPoint(WindowType::buildVehicle, WidgetId("scrollview_vehicle_selection"));
    const auto& shopList = *std::find_if(shop->widgets.begin(), shop->widgets.end(), [](const auto& w) { return w.id == WidgetId("scrollview_vehicle_selection"); });
    item.y = shop->y + shopList.top + rowIndex * shop->rowHeight + shop->rowHeight / 2;
    queueTap(touch, item);
    ticks(engine);
    check(shop->rowHover == engineModel, "Replacement model selected by touch");
    const Vehicles::ReplacementRequest request{ trainId, oldEngine, engineModel };
    const auto quote = Vehicles::quoteReplacement(request);
    check(quote.has_value(), "Engine replacement can be priced");
    for (const bool accept : { false, true })
    {
        const auto cash = CompanyManager::getPlayerCompany()->cash.asInt64();
        QuoteFeed feed{ &touch, accept, user / (accept ? "replace-confirm.png" : "replace-cancel.png"), cash };
        Input::setTouchInputHook(QuoteFeed::pump, &feed);
        queueTap(touch, widgetPoint(WindowType::buildVehicle, WidgetId("buy_vehicle")));
        ticks(engine);
        Input::setTouchInputHook([](void* context) { static_cast<App::GameTouch*>(context)->process(); }, &touch);
        check(feed.stage >= 2, "Replacement cost confirmation responds to touch");
        check(CompanyManager::getPlayerCompany()->cash.asInt64() == cash - (accept ? quote->net : 0), "Replacement charges exact quote only after acceptance");
        check(trainHead->getCarCount() == 4, "Replacement preserves train length");
        check(orders(trainId) == originalOrders, "Replacement retains route on original head");
        for (auto id : wagons)
        {
            check(EntityManager::get<Vehicles::VehicleBogie>(id)->head == trainId, "Replacement retains each original wagon");
        }
        if (!accept)
        {
            check((*Vehicles::Vehicle(*trainHead).cars.begin()).front->id == oldEngine, "Cancel retains original engine");
        }
    }
    check((*Vehicles::Vehicle(*trainHead).cars.begin()).front->id != oldEngine, "Confirmed replacement swaps only engine");
    screenshot(user / "replace-complete.png");
    std::cout << "PASS touch engine replacement: quote, cancel, exact cost, retained cars and route\n";
    // Aircraft and ships use the same replacement path for the entire unit.
    CompanyManager::getPlayerCompany()->cash = currency48_t(10000000);
    for (const auto type : { VehicleType::aircraft, VehicleType::ship })
    {
        uint16_t model = 0xFFFF;
        for (uint16_t i = 0; i < ObjectManager::getMaxObjects(ObjectType::vehicle); ++i)
        {
            if (auto* obj = ObjectManager::get<VehicleObject>(i); obj && obj->type == type)
            {
                model = i;
                break;
            }
        }
        if (model == 0xFFFF)
        {
            continue;
        }
        WindowManager::closeAllFloatingWindows();
        CompanyManager::getPlayerCompany()->unlockedVehicles.set(model, true);
        const auto original = create(model);
        if (type == VehicleType::ship)
        {
            addWaypoint(original);
        }
        else
        {
            // Aircraft accept only station orders. Use an owned station from the scenario.
            for (auto& station : StationManager::stations())
            {
                if (station.owner != CompanyManager::getControllingId())
                {
                    continue;
                }
                Vehicles::OrderStopAt stop(station.id());
                GameCommands::VehicleOrderInsertArgs args{};
                args.head = original;
                args.orderOffset = 0;
                args.rawOrder = stop.getRaw();
                check(GameCommands::doCommand(args, GameCommands::Flags::apply) != GameCommands::kFailure, "Add aircraft station order");
                break;
            }
        }
        if (orders(original).empty())
        {
            Vehicles::OrderWaitFor wait(0);
            GameCommands::VehicleOrderInsertArgs args{};
            args.head = original;
            args.orderOffset = 0;
            args.rawOrder = wait.getRaw();
            check(GameCommands::doCommand(args, GameCommands::Flags::apply) != GameCommands::kFailure, "Add aircraft cargo order");
        }
        const auto route = orders(original);
        const Vehicles::ReplacementRequest whole{ original, EntityId::null, model };
        const auto cost = Vehicles::quoteReplacement(whole);
        check(cost.has_value(), "Whole vehicle replacement quotes before buying");
        const auto cash = CompanyManager::getPlayerCompany()->cash.asInt64();
        const auto result = Vehicles::replaceVehicle(whole);
        check(result != EntityId::null && result != original, "Replace whole aircraft or ship");
        check(!EntityManager::get<Vehicles::VehicleHead>(original), "Whole replacement retires old unit");
        check(orders(result) == route, "Whole replacement retains route");
        check(CompanyManager::getPlayerCompany()->cash.asInt64() == cash - cost->net, "Whole replacement exact quoted cost");
        check(!Vehicles::quoteReplacement({ result, EntityId::null, 0xFFFF }), "Invalid model rejected without spending");
        std::cout << "PASS whole-vehicle replacement type=" << int(type) << '\n';
    }
    // Stock road engines often prohibit two powered units coupling together.
    for (uint16_t model = 0; model < ObjectManager::getMaxObjects(ObjectType::vehicle); ++model)
    {
        auto* object = ObjectManager::get<VehicleObject>(model);
        if (!object || object->type != VehicleType::truck)
        {
            continue;
        }
        CompanyManager::getPlayerCompany()->unlockedVehicles.set(model, true);
        const auto truck = create(model);
        auto* head = EntityManager::get<Vehicles::VehicleHead>(truck);
        std::vector<EntityId> trailers;
        for (uint16_t i = 0; i < ObjectManager::getMaxObjects(ObjectType::vehicle); ++i)
        {
            auto* trailer = ObjectManager::get<VehicleObject>(i);
            if (!trailer || trailer->type != VehicleType::truck || trailer->power != 0 || i == model)
            {
                continue;
            }
            CompanyManager::getPlayerCompany()->unlockedVehicles.set(i, true);
            GameCommands::VehicleCreateArgs args{};
            args.vehicleId = truck;
            args.vehicleType = i;
            if (GameCommands::doCommand(args, GameCommands::Flags::noErrorWindow) == GameCommands::kFailure)
            {
                continue;
            }
            create(i, truck);
            for (const auto& car : Vehicles::Vehicle(*head).cars)
            {
                if (car.front->objectId == i)
                {
                    trailers.push_back(car.front->id);
                }
            }
            break;
        }
        addWaypoint(truck);
        const auto route = orders(truck);
        const Vehicles::ReplacementRequest roadRequest{ truck, (*Vehicles::Vehicle(*head).cars.begin()).front->id, model };
        const auto roadQuote = Vehicles::quoteReplacement(roadRequest);
        check(roadQuote.has_value(), "Road engine replacement excludes retired unit from coupling and length checks");
        CompanyManager::getPlayerCompany()->cash = currency48_t(roadQuote->net + 1);
        check(Vehicles::quoteReplacement(roadRequest).has_value(), "Trade-in credit counts toward replacement affordability");
        const auto cash = CompanyManager::getPlayerCompany()->cash.asInt64();
        check(Vehicles::replaceVehicle(roadRequest) == truck, "Replace road engine on original vehicle");
        check(orders(truck) == route && head->getCarCount() == trailers.size() + 1, "Road engine replacement preserves route and attached trailers");
        for (auto id : trailers)
        {
            check(EntityManager::get<Vehicles::VehicleBogie>(id)->head == truck, "Original trailer retained");
        }
        check(CompanyManager::getPlayerCompany()->cash.asInt64() == cash - roadQuote->net, "Road replacement exact roadQuoted cost");
        CompanyManager::getPlayerCompany()->cash = currency48_t(10000000);
        std::cout << "PASS road engine replacement trailers=" << trailers.size() << '\n';
        break;
    }
    // Drive the follow exception and route marker through actual finger events.
    WindowManager::closeAllFloatingWindows();
    for (int16_t y = 32; y < 56; ++y)
    {
        for (int16_t x = 32; x < 56; ++x)
        {
            auto tile = World::TileManager::get(World::TilePos2{ x, y });
            check(tile.size() == 1, "Follow fixture uses empty terrain");
            auto* surface = tile.surface();
            surface->setBaseZ(8);
            surface->setClearZ(8);
            surface->setSlope(0);
            surface->setWater(0);
        }
    }
    std::array<World::Pos3, 16> rails;
    auto pos = World::Pos3{ 50 * 32, 44 * 32, 32 };
    const auto trackType = ObjectManager::get<VehicleObject>(engineModel)->trackType;
    for (auto& rail : rails)
    {
        rail = pos;
        GameCommands::TrackPlacementArgs args{};
        args.pos = pos;
        args.trackObjectId = trackType;
        args.bridge = 0xFF;
        check(GameCommands::doCommand(args, GameCommands::Flags::apply) != GameCommands::kFailure, "Build follow and route rail fixture");
        pos += World::TrackData::getUnkTrack(0).pos;
    }
    const auto followId = create(engineModel);
    GameCommands::VehiclePlacementArgs place{};
    place.head = followId;
    place.pos = rails[5];
    place.trackAndDirection = 0;
    place.trackProgress = 0;
    check(GameCommands::doCommand(place, GameCommands::Flags::apply) != GameCommands::kFailure, "Place train for real follow test");
    Windows::Vehicle::Main::open(EntityManager::get<Vehicles::VehicleBase>(followId));
    ticks(engine);
    tap(engine, touch, WindowType::vehicle, WidgetId("centreViewport"));
    queueTap(touch, row(1));
    ticks(engine);
    auto* main = WindowManager::getMainWindow();
    const auto followed = main->viewportConfigurations[0].viewportTargetSprite;
    check(followed != EntityId::null, "Follow action locks camera to placed vehicle");
    tap(engine, touch, WindowType::vehicle, WidgetId("closeButton"));
    check(!WindowManager::find(WindowType::vehicle) && main->viewportConfigurations[0].viewportTargetSprite == followed, "Closing vehicle panel preserves follow");
    screenshot(user / "follow-clear-screen.png");
    finger(touch, SDL_EVENT_FINGER_DOWN, { 800, 400 });
    touch.process();
    check(main->viewportConfigurations[0].viewportTargetSprite == EntityId::null, "Next contact cancels clear-screen follow");
    finger(touch, SDL_EVENT_FINGER_UP, { 800, 400 });
    ticks(engine);
    Windows::Vehicle::Details::open(EntityManager::get<Vehicles::VehicleBase>(followId));
    ticks(engine);
    tap(engine, touch, WindowType::vehicle, WidgetId("tabRoute"));
    main->viewportZoomSet(ZoomLevel::full, false);
    main->viewportCentreOnTile(rails[10]);
    main->flags &= ~WindowFlags::scrollingToLocation;
    main->viewportConfigurations[0].savedViewX -= 270;
    main->viewportsUpdatePosition();
    ticks(engine);
    const auto railPoint = main->viewports[0]->viewportToWindow(World::gameToScreen(rails[10] + World::Pos3{ 16, 16, 0 }, WindowManager::getCurrentRotation()));
    const auto beforeRoute = orders(followId);
    queueTap(touch, { static_cast<float>(railPoint.x), static_cast<float>(railPoint.y + 6) });
    ticks(engine);
    check(World::hasMapSelectionFlag(World::MapSelectionFlags::enable), "Waypoint target has a visible single-tile highlight");
    const auto selection = World::getMapSelectionArea();
    check(selection.first == World::Pos2(rails[10]) && selection.second == selection.first, "Highlight marks exactly the touched rail tile");
    check(orders(followId) == beforeRoute, "Preview does not insert an order before confirmation");
    screenshot(user / "route-target-preview.png");
    tap(engine, touch, WindowType::topToolbar, WidgetId("mobile_build"));
    check(orders(followId).size() == beforeRoute.size() + 1, "Confirm inserts the selected waypoint");
    const Vehicles::OrderRouteWaypoint expectedWaypoint(World::toTileSpace(World::Pos2(rails[10])), 4, 0, 0);
    check(orders(followId).back() == expectedWaypoint.getRaw(), "Confirmed waypoint matches highlighted tile and rail direction");
    WindowManager::closeAllFloatingWindows();
    Windows::Vehicle::Details::open(trainHead);
    ticks(engine);
    tap(engine, touch, WindowType::vehicle, WidgetId("tabCargo"));
    screenshot(user / "vehicle-cargo-totals.png");
    WindowManager::closeAllFloatingWindows();
    setDate(Date{ 1971, MonthId::june, 11 });
    ticks(engine);
    screenshot(user / "hud-full-date.png");
    Windows::Construction::openWithFlags(trackType);
    ticks(engine);
    tap(engine, touch, WindowType::construction, WidgetId("mobile_bridge"));
    screenshot(user / "bridge-max-speeds.png");
    WindowManager::closeAllFloatingWindows();
    for (int16_t y = 33; y < 40; ++y)
    {
        for (int16_t x = 33; x < 54; ++x)
        {
            World::TileManager::get(World::TilePos2{ x, y }).surface()->setWater(8);
        }
    }
    Windows::Construction::openWithFlags(1U << 30);
    ticks(engine);
    main->viewportCentreOnTile({ 46 * 32, 36 * 32, 128 });
    main->flags &= ~WindowFlags::scrollingToLocation;
    main->viewportConfigurations[0].savedViewX -= 270;
    main->viewportsUpdatePosition();
    Gfx::invalidateScreen();
    ticks(engine);
    const auto waterPoint = main->viewports[0]->viewportToWindow(World::gameToScreen({ 46 * 32 + 16, 36 * 32 + 16, 128 }, WindowManager::getCurrentRotation()));
    queueTap(touch, { static_cast<float>(waterPoint.x), static_cast<float>(waterPoint.y) });
    ticks(engine);
    auto& dock = Windows::Construction::getConstructionState();
    check(dock.stationCost != GameCommands::kFailure, "Open-ocean port preview is valid");
    const auto dockAnchor = dock.stationGhostPos;
    const auto dockRotation = dock.stationGhostRotation;
    for (int turn = 1; turn <= 4; ++turn)
    {
        tap(engine, touch, WindowType::construction, WidgetId("rotate"));
        check(dock.stationGhostPos == dockAnchor && dock.stationGhostRotation == ((dockRotation + turn) & 3), "Port preview rotates in place in every open-water orientation");
        check(dock.stationCost != GameCommands::kFailure, "Each open-water orientation remains buildable");
    }
    tap(engine, touch, WindowType::construction, WidgetId("mobile_rotate_back"));
    check(dock.stationGhostRotation == ((dockRotation + 3) & 3), "Port reverse rotate works");
    screenshot(user / "port-open-water-rotation.png");
    tap(engine, touch, WindowType::topToolbar, WidgetId("mobile_build"));
    bool portBuilt = false;
    for (const auto& entry : World::TileManager::get(dockAnchor))
    {
        portBuilt |= entry.type() == World::ElementType::station && !entry.isGhost();
    }
    check(portBuilt, "Confirm builds the previewed open-water port");
    WindowManager::closeAllFloatingWindows();
    for (auto& station : StationManager::stations())
    {
        if (station.owner != CompanyManager::getControllingId())
        {
            continue;
        }
        Windows::Station::open(station.id());
        ticks(engine);
        screenshot(user / "station-overview.png");
        tap(engine, touch, WindowType::station, WidgetId("tab_cargo"));
        screenshot(user / "station-cargo.png");
        tap(engine, touch, WindowType::station, WidgetId("tab_cargo_ratings"));
        screenshot(user / "station-ratings.png");
        WindowManager::closeAllFloatingWindows();
        break;
    }
    std::cout << "PASS clear-screen follow and confirmed route target highlight\n";
    WindowManager::closeAllFloatingWindows();
    for (auto& industry : IndustryManager::industries())
    {
        Windows::Industry::open(industry.id());
        ticks(engine);
        auto* info = WindowManager::find(WindowType::industry);
        for (const char* tab : { "tab_industry", "tab_production", "tab_production_2", "tab_transported" })
        {
            info = WindowManager::find(WindowType::industry);
            info->callPrepareDraw();
            auto it = std::find_if(info->widgets.begin(), info->widgets.end(), [&](const auto& w) { return w.id == WidgetId(tab); });
            if (it == info->widgets.end() || it->hidden)
            {
                continue;
            }
            const auto index = static_cast<WidgetIndex_t>(std::distance(info->widgets.begin(), it));
            if (info->isDisabled(index))
            {
                continue;
            }
            tap(engine, touch, WindowType::industry, WidgetId(tab));
            check(WindowManager::find(WindowType::industry)->currentTab == index - 4, "Industry side tab responds to touch");
            screenshot(user / (std::string("industry-") + tab + ".png"));
        }
        WindowManager::closeAllFloatingWindows();
        break;
    }
    for (const auto& tilePos : World::TilePosRangeView({ 1, 1 }, { 382, 382 }))
    {
        bool found = false;
        for (const auto& entry : World::TileManager::get(tilePos))
        {
            if (const auto* b = entry.as<World::BuildingElement>(); b && !b->isGhost() && b->isConstructed())
            {
                const World::Pos3 buildingPos{ static_cast<int16_t>(tilePos.x * 32 + 16), static_cast<int16_t>(tilePos.y * 32 + 16), b->baseHeight() };
                main->viewportCentreOnTile(buildingPos);
                main->flags &= ~WindowFlags::scrollingToLocation;
                main->viewportsUpdatePosition();
                ticks(engine);
                std::optional<Ios::TouchPoint> buildingPoint;
                for (int z = b->baseHeight(); z <= b->clearHeight(); z += 4)
                {
                    const auto screen = main->viewports[0]->viewportToWindow(World::gameToScreen(buildingPos + World::Pos3{ 0, 0, static_cast<int16_t>(z - b->baseHeight()) }, WindowManager::getCurrentRotation()));
                    const auto hit = ViewportInteraction::getItemLeft(screen.x, screen.y);
                    if (hit.type == ViewportInteraction::InteractionItem::building)
                    {
                        buildingPoint = Ios::TouchPoint{ static_cast<float>(screen.x), static_cast<float>(screen.y) };
                        break;
                    }
                }
                if (!buildingPoint)
                {
                    continue;
                }
                std::cout << "CHECK building contact state=" << int(Input::state()) << " tool=" << Input::hasFlag(Input::Flags::toolActive) << " point=" << buildingPoint->x << ',' << buildingPoint->y << '\n';
                queueTap(touch, *buildingPoint);
                ticks(engine);
                std::cout << "CHECK building result state=" << int(Input::state()) << " tool=" << Input::hasFlag(Input::Flags::toolActive) << '\n';
                screenshot(user / "building-info.png");
                check(WindowManager::find(WindowType::building) != nullptr, "Town building inspection opens");
                tap(engine, touch, WindowType::building, WidgetId("town"));
                check(WindowManager::find(WindowType::town) != nullptr, "Building Town action opens town details");
                found = true;
                break;
            }
        }
        if (found)
        {
            break;
        }
    }
    check(WindowManager::find(WindowType::town) != nullptr, "A map tap opens a building inspector with working Town navigation");
    touch.detach();
    WindowManager::closeAllFloatingWindows();
}

void runGrowthChecks(OpenLoco::App::EngineSession& engine, SDL_Window* window, const fs::path& user)
{
    using namespace OpenLoco;
    using namespace OpenLoco::Ui;
    Config::get().uiProfile = Config::UiProfile::mobile;
    App::GameTouch touch;
    touch.attach(window);
    WindowManager::closeAllFloatingWindows();
    Gui::applyUiProfile();
    SceneManager::setPauseFlag(PauseFlags::player);
    Windows::Options::open();
    ticks(engine);
    tap(engine, touch, WindowType::options, WidgetId("tab_miscellaneous"));
    check(!Config::get().enhancedIndustryGrowth && Config::get().industryGrowthFactor == 11, "Growth is opt-in with an 11x default");
    tap(engine, touch, WindowType::options, WidgetId("enhancedIndustryGrowth"));
    tap(engine, touch, WindowType::options, WidgetId("growthFactorUp"));
    Config::read();
    check(Config::get().enhancedIndustryGrowth && Config::get().industryGrowthFactor == 12, "Growth preference reload");
    tap(engine, touch, WindowType::options, WidgetId("growthFactorDown"));
    check(Config::get().industryGrowthFactor == 11, "Reduce growth limit");
    screenshot(user / "growth.png");
    WindowManager::closeAllFloatingWindows();
    auto* main = WindowManager::getMainWindow();
    main->viewportZoomSet(ZoomLevel::full, false);
    auto* vp = main->viewports[0];
    const Point anchor{ 630, 180 };
    const auto point = vp->windowToViewport(anchor);
    main->viewportZoomContinuous(8.0f, anchor);
    const auto after = vp->windowToViewport(anchor);
    check(vp->smoothScale == 0.25f && after.x == point.x && after.y == point.y, "Pinch reaches 4x at fixed anchor");
    ticks(engine);
    screenshot(user / "close.png");
    main->viewportZoomContinuous(0.01f, anchor);
    check(vp->zoom == ZoomLevel::max && vp->smoothScale == 1.0f, "Zoom-out limit unchanged");
    std::cout << "PASS mobile growth settings and zoom limits\n";

    IndustryManager::setFlags(IndustryManager::getFlags() | IndustryManager::Flags::disallowIndustriesCloseDown);
    for (auto& industry : IndustryManager::industries())
    {
        if (industry.getObject()->requiredCargoType[0] != 0xFF || !industry.getObject()->hasFlags(IndustryObjectFlags::canIncreaseProduction))
        {
            continue;
        }
        industry.under_construction = 0xFF;
        industry.flags = IndustryFlags::none;
        industry.productionRate = 255;

        // Exercise every possible monthly roll, far enough from the cap and
        // floor to observe the exact percentage step without rounding.
        for (const auto [service, up, down] : { std::array{ 95, 15, 0 }, std::array{ 80, 10, 0 }, std::array{ 70, 6, 0 }, std::array{ 60, 3, 1 }, std::array{ 40, 0, 3 }, std::array{ 39, 0, 6 } })
        {
            int increases = 0;
            int decreases = 0;
            for (uint32_t roll = 0; roll < 100; ++roll)
            {
                // The first PRNG output rotates the first word right by three.
                getGameState().rng = Core::Prng(roll << 3, 1234567);
                industry.initialProductionTarget[0] = 50;
                industry.dailyProductionTarget[0] = 100;
                industry.recentService[0] = industry.recentService[1] = 0xFF;
                industry.producedCargoQuantityMonthlyTotal[0] = 100;
                industry.producedCargoQuantityDeliveredMonthlyTotal[0] = static_cast<uint16_t>(service);
                industry.tickMonthly();
                const int step = industry.dailyProductionTarget[0] - 100;
                check(step == 0 || (step >= 5 && step <= 15) || (step <= -5 && step >= -10), "Monthly production step outside configured range");
                increases += step > 0;
                decreases += step < 0;
            }
            check(increases == up && decreases == (industry.getObject()->hasFlags(IndustryObjectFlags::canDecreaseProduction) ? down : 0), "Monthly service probabilities");
        }
        std::cout << "PASS all six service bands and monthly step sizes\n";
        getGameState().rng = Core::Prng(0x1234ABCD, 0x92387);
        industry.initialProductionTarget[0] = industry.dailyProductionTarget[0] = 10;
        industry.recentService[0] = industry.recentService[1] = 0xFF;
        for (int month = 0; month < 600; ++month)
        {
            const auto before = industry.dailyProductionTarget[0];
            industry.producedCargoQuantityMonthlyTotal[0] = 100;
            industry.producedCargoQuantityDeliveredMonthlyTotal[0] = 95;
            industry.tickMonthly();
            check(industry.dailyProductionTarget[0] >= before && industry.dailyProductionTarget[0] <= 100, "Stable service protects output");
            if (before < 100 && industry.dailyProductionTarget[0] == 100)
            {
                std::cout << "CHECK 95% service reached 11x in month " << month + 1 << '\n';
            }
        }
        check(industry.dailyProductionTarget[0] == 100, "Reach 11x cap");
        auto legacy = S5::exportIndustry(industry);
        legacy.growthSignature = 0;
        const auto imported = S5::importIndustry(legacy);
        check(imported.initialProductionTarget[0] == 100 && imported.recentService[0] == 0xFF, "Legacy save uses loaded target as baseline");
        industry = S5::importIndustry(S5::exportIndustry(industry));
        check(industry.initialProductionTarget[0] == 10 && industry.recentService[1] == 95, "Preserve growth baseline and service on reload");
        industry.dailyProduction[0] = 99;
        industry.outputBuffer[0] = 0;
        for (int day = 0; day < 31; ++day)
        {
            industry.tickDaily();
        }
        check(industry.producedCargoQuantityMonthlyTotal[0] == 3069, "31 days at 11x output");
        Config::get().industryGrowthFactor = 2;
        industry.tickMonthly();
        check(industry.dailyProductionTarget[0] == 19, "Lower cap without compounding");
        industry.dailyProductionTarget[0] = 302;
        industry.dailyProduction[0] = 300;
        industry.tickDaily();
        check(industry.producedCargoQuantityMonthlyTotal[0] == 300, "No daily truncation above 255");
        industry.dailyProductionTarget[0] = 19;
        industry.recentService[0] = industry.recentService[1] = 100;
        industry.producedCargoQuantityMonthlyTotal[0] = 100;
        industry.producedCargoQuantityDeliveredMonthlyTotal[0] = 20;
        industry.tickMonthly();
        check(industry.dailyProductionTarget[0] == 19 && industry.recentService[0] == 20 && industry.recentService[1] == 100, "Rolling service protects against a single poor month");
        if (industry.getObject()->hasFlags(IndustryObjectFlags::canDecreaseProduction))
        {
            for (int month = 0; month < 600; ++month)
            {
                industry.producedCargoQuantityMonthlyTotal[0] = 100;
                industry.producedCargoQuantityDeliveredMonthlyTotal[0] = 0;
                industry.tickMonthly();
            }
            check(industry.dailyProductionTarget[0] == 10, "Unserved industry returns to its baseline");
        }
        std::cout << "PASS growth, save round trip and cargo accounting\n";
        return;
    }
    check(false, "Missing growable industry fixture");
}

void runEditingRoundChecks(OpenLoco::App::EngineSession& engine, SDL_Window* window, const fs::path& user)
{
    using namespace OpenLoco;
    using namespace OpenLoco::Ui;
    SceneManager::setPauseFlag(PauseFlags::player);
    GameCommands::setUpdatingCompanyId(CompanyManager::getControllingId());
    App::GameTouch touch;
    touch.attach(window);
    auto restorePump = [&] { Input::setTouchInputHook([](void* context) { static_cast<App::GameTouch*>(context)->process(); }, &touch); };
    auto widget = [](Window& w, WidgetId id) -> Widget& {
        const auto it = std::find_if(w.widgets.begin(), w.widgets.end(), [&](const auto& item) { return item.id == id; });
        check(it != w.widgets.end(), "Find editing control");
        return *it;
    };
    // Exercise actual construction cleanup in both profiles, including manual
    // choices made after a tool has temporarily enabled its own overlays.
    for (auto profile : { Config::UiProfile::mobile, Config::UiProfile::classic })
    {
        WindowManager::closeAllFloatingWindows();
        Config::get().uiProfile = profile;
        Gui::applyUiProfile();
        auto* viewport = WindowManager::getMainWindow()->viewports[0];
        viewport->flags = ViewportFlags::none;
        viewport->temporaryVisibilityFlags = ViewportFlags::none;
        const auto preferences = ViewportFlags::seeThroughTrees | ViewportFlags::seeThroughBuildings | ViewportFlags::seeThroughScenery | ViewportFlags::seeThroughTracks | ViewportFlags::seeThroughRoads | ViewportFlags::seeThroughBridges | ViewportFlags::height_marks_on_land | ViewportFlags::height_marks_on_tracks_roads | ViewportFlags::one_way_direction_arrows | ViewportFlags::underground_view;
        viewport->toggleVisibility(preferences);
        const auto tracks = companyGetAvailableRailTracks(CompanyManager::getControllingId());
        check(!tracks.empty(), "Construction visibility fixture has tracks");
        for (const auto type : tracks)
        {
            Windows::Construction::openWithFlags(type);
            ticks(engine);
            WindowManager::viewportSetVisibility(WindowManager::ViewportVisibility::undergroundView);
            WindowManager::viewportSetVisibility(WindowManager::ViewportVisibility::heightMarksOnTrack);
            Windows::Main::showDirectionArrows();
            WindowManager::viewportSetVisibility(WindowManager::ViewportVisibility::overgroundView);
            WindowManager::close(WindowType::construction);
            ticks(engine);
            check((viewport->flags & preferences) == preferences, "Construction preserves every explicit visibility choice");
        }
        viewport->toggleVisibility(preferences);
        Windows::Construction::openWithFlags(tracks.front());
        WindowManager::viewportSetVisibility(WindowManager::ViewportVisibility::undergroundView);
        WindowManager::viewportSetVisibility(WindowManager::ViewportVisibility::heightMarksOnTrack);
        Windows::Main::showDirectionArrows();
        WindowManager::close(WindowType::construction);
        check((viewport->flags & preferences) == ViewportFlags::none, "Construction still removes its temporary visual aids");
        Windows::Construction::openWithFlags(tracks.front());
        WindowManager::viewportSetVisibility(WindowManager::ViewportVisibility::heightMarksOnTrack);
        viewport->toggleVisibility(ViewportFlags::height_marks_on_tracks_roads);
        viewport->toggleVisibility(ViewportFlags::height_marks_on_tracks_roads);
        viewport->toggleVisibility(ViewportFlags::seeThroughTrees);
        WindowManager::close(WindowType::construction);
        check(viewport->hasFlags(ViewportFlags::height_marks_on_tracks_roads) && viewport->hasFlags(ViewportFlags::seeThroughTrees), "Visibility changes made during construction survive closing it");
        viewport->flags = ViewportFlags::none;
        viewport->temporaryVisibilityFlags = ViewportFlags::none;
    }
    std::cout << "PASS visibility settings survive construction in Classic and Mobile, with temporary aids cleaned up\n";
    Config::get().uiProfile = Config::UiProfile::mobile;
    Gui::applyUiProfile();
    CompanyManager::getPlayerCompany()->cash = currency48_t(10000000);
    uint16_t engineModel = 0xFFFF, wagonModel = 0xFFFF;
    for (uint16_t i = 0; i < ObjectManager::getMaxObjects(ObjectType::vehicle); ++i)
    {
        const auto* obj = ObjectManager::get<VehicleObject>(i);
        if (obj && obj->type == VehicleType::train && CompanyManager::getPlayerCompany()->isVehicleIndexUnlocked(i))
        {
            if (obj->power && engineModel == 0xFFFF)
            {
                engineModel = i;
            }
            if (!obj->power && wagonModel == 0xFFFF)
            {
                wagonModel = i;
            }
        }
    }
    check(engineModel != 0xFFFF && wagonModel != 0xFFFF, "Editing fixture has unlocked engine and wagon");
    GameCommands::VehicleCreateArgs create{};
    create.vehicleId = EntityId::null;
    create.vehicleType = engineModel;
    check(GameCommands::doCommand(create, GameCommands::Flags::apply) != GameCommands::kFailure, "Create existing train fixture");
    const auto id = GameCommands::getLegacyReturnState().lastCreatedVehicleId;
    auto* head = EntityManager::get<Vehicles::VehicleHead>(id);
    auto cars = [&] {
        std::vector<EntityId> result;
        for (const auto& car : Vehicles::Vehicle(*head).cars)
        {
            result.push_back(car.front->id);
        }
        return result;
    };
    Vehicles::OrderRouteWaypoint waypoint(World::TilePos2{ 40, 40 }, 0, 0, 0);
    GameCommands::VehicleOrderInsertArgs addOrder{};
    addOrder.head = id;
    addOrder.orderOffset = head->sizeOfOrderTable - 1;
    addOrder.rawOrder = waypoint.getRaw();
    check(GameCommands::doCommand(addOrder, GameCommands::Flags::apply) != GameCommands::kFailure, "Give the edited train a route");
    const auto orderSize = head->sizeOfOrderTable;
    Windows::Vehicle::Details::open(head);
    ticks(engine);
    tap(engine, touch, WindowType::vehicle, WidgetId("buildNew"));
    auto* shop = WindowManager::find(WindowType::buildVehicle);
    check(shop && shop->mobileLinkedVehicle == enumValue(id) && WindowManager::find(WindowType::vehicle, enumValue(id)), "Opening Add keeps the existing train as its explicit target");
    auto selectModel = [&](uint16_t model) {
        auto* picker = WindowManager::find(WindowType::buildVehicle);
        check(picker != nullptr, "Vehicle picker stays open");
        picker->callPrepareDraw();
        int rowIndex = -1;
        for (int i = 0; i < picker->rowCount; ++i)
        {
            if (picker->rowInfo[i] == model)
            {
                rowIndex = i;
            }
        }
        check(rowIndex >= 0, "Requested compatible model is offered");
        auto& list = widget(*picker, WidgetId("scrollview_vehicle_selection"));
        picker->scrollAreas[0].contentOffsetY = rowIndex * picker->rowHeight;
        queueTap(touch, { float(picker->x + list.left + 30), float(picker->y + list.top + picker->rowHeight / 2) });
        ticks(engine);
        picker = WindowManager::find(WindowType::buildVehicle);
        check(picker && picker->rowHover == model, "Choose model through touch hit testing");
    };
    selectModel(wagonModel);
    for (int i = 0; i < 10; ++i)
    {
        tap(engine, touch, WindowType::buildVehicle, WidgetId("buy_vehicle"));
        check(head->getCarCount() == static_cast<uint32_t>(i + 2) && WindowManager::find(WindowType::buildVehicle), "Repeated purchases append to the same train without closing the picker");
    }
    tap(engine, touch, WindowType::buildVehicle, WidgetId("tab_build_new_trains"));
    selectModel(engineModel);
    tap(engine, touch, WindowType::buildVehicle, WidgetId("buy_vehicle"));
    check(head->getCarCount() == 12, "A second engine appends to the existing train");
    auto selectUnit = [&](int index) {
        auto* details = WindowManager::find(WindowType::vehicle, enumValue(id));
        check(details != nullptr, "Edited train remains visible beside purchase picker");
        details->callPrepareDraw();
        auto& list = widget(*details, WidgetId("carList"));
        check(!list.hidden, "Individual components remain selectable while shopping");
        details->scrollAreas[0].contentOffsetY = index * details->rowHeight;
        queueTap(touch, { float(details->x + list.left + 30), float(details->y + list.top + details->rowHeight / 2) });
        ticks(engine);
        details = WindowManager::find(WindowType::vehicle, enumValue(id));
        check(details->selectedVehicleComponent == cars()[index], "Touch selects the exact engine or wagon row");
    };
    selectUnit(3);
    auto* details = WindowManager::find(WindowType::vehicle, enumValue(id));
    shop = WindowManager::find(WindowType::buildVehicle);
    check(shop->y + shop->height < details->y, "Purchase and train editing panels do not overlap");
    screenshot(user / "train-assembly.png");
    // A replacement may share a model with several other cars: retain the exact
    // unit selection rather than selecting the first matching model afterwards.
    for (const int index : { 3, 0 })
    {
        selectUnit(index);
        const auto before = cars();
        const auto old = before[index];
        const auto model = index == 0 ? engineModel : wagonModel;
        tap(engine, touch, WindowType::vehicle, WidgetId("replace_vehicle"));
        selectModel(model);
        const auto quote = Vehicles::quoteReplacement({ id, old, model });
        check(quote.has_value(), "Quote selected component replacement");
        for (bool accept : { false, true })
        {
            const auto cash = CompanyManager::getPlayerCompany()->cash.asInt64();
            QuoteFeed feed{ &touch, accept, user / (accept ? "unit-replace-confirm.png" : "unit-replace-cancel.png"), cash };
            Input::setTouchInputHook(QuoteFeed::pump, &feed);
            queueTap(touch, widgetPoint(WindowType::buildVehicle, WidgetId("buy_vehicle")));
            ticks(engine);
            restorePump();
            check(feed.stage >= 2, "Replacement confirmation accepts touch");
            check(CompanyManager::getPlayerCompany()->cash.asInt64() == cash - (accept ? quote->net : 0), "Replacement charges only the quoted net cost on acceptance");
            const auto after = cars();
            check(after.size() == before.size() && head->sizeOfOrderTable == orderSize, "Replacement retains consist size and route");
            for (size_t i = 0; i < before.size(); ++i)
            {
                if (!accept || i != size_t(index))
                {
                    check(before[i] == after[i], "Replacement preserves every unselected component");
                }
            }
            if (accept)
            {
                check(after[index] != old, "Replacement occupies the selected unit's position");
                check(WindowManager::find(WindowType::vehicle, enumValue(id))->selectedVehicleComponent == after[index], "Replacement selects the newly installed unit even when models repeat");
            }
        }
    }
    tap(engine, touch, WindowType::vehicle, WidgetId("buildNew"));
    selectModel(wagonModel);
    tap(engine, touch, WindowType::buildVehicle, WidgetId("buy_vehicle"));
    check(head->getCarCount() == 13, "Switch from Replace back to Add without replacing another unit");
    tap(engine, touch, WindowType::vehicle, WidgetId("tabRoute"));
    check(!WindowManager::find(WindowType::buildVehicle), "Route editing closes the purchase panel cleanly");
    tap(engine, touch, WindowType::vehicle, WidgetId("tabDetails"));
    tap(engine, touch, WindowType::vehicle, WidgetId("buildNew"));
    selectUnit(3);
    const auto moved = cars()[3];
    tap(engine, touch, WindowType::vehicle, WidgetId("move_unit_up"));
    check(cars()[2] == moved, "Move selected wagon toward front");
    tap(engine, touch, WindowType::vehicle, WidgetId("move_unit_down"));
    check(cars()[3] == moved, "Move selected wagon toward rear");
    for (const bool whole : { false, true })
    {
        if (whole)
        {
            WindowManager::find(WindowType::vehicle, enumValue(id))->selectedVehicleComponent = EntityId::null;
        }
        const auto before = cars();
        GameCommands::VehicleSellArgs sale{};
        sale.car = whole ? id : moved;
        const auto credit = -static_cast<currency32_t>(GameCommands::doCommand(sale, GameCommands::Flags::noErrorWindow));
        for (bool accept : { false, true })
        {
            const auto cash = CompanyManager::getPlayerCompany()->cash.asInt64();
            QuoteFeed feed{ &touch, accept, user / (whole ? "sell-train.png" : "sell-car.png"), cash };
            Input::setTouchInputHook(QuoteFeed::pump, &feed);
            queueTap(touch, widgetPoint(WindowType::vehicle, WidgetId("remove")));
            ticks(engine);
            restorePump();
            check(feed.stage >= 2, "Selling either one car or the whole train requires confirmation");
            check(CompanyManager::getPlayerCompany()->cash.asInt64() == cash + (accept ? credit : 0), "Sale credits the exact quote only after confirmation");
            if (!accept)
            {
                check(cars() == before, "Cancelling a sale preserves all components");
            }
            else if (!whole)
            {
                check(cars().size() == before.size() - 1 && head->sizeOfOrderTable == orderSize, "Selling one unit preserves remaining train and route");
            }
            else
            {
                check(!EntityManager::get<Vehicles::VehicleHead>(id), "Confirmed whole sale deletes the train");
            }
        }
    }
    std::cout << "PASS existing train: add ten cars and another engine, select/replace engine and middle wagon, reorder, cancel/confirm component and whole sales\n";
    WindowManager::closeAllFloatingWindows();

    struct DeleteFeed
    {
        App::GameTouch* touch;
        fs::path file, evidence;
        bool accept;
        int stage = 0, frames = 0, confirmationFrames = 0;
        bool answered = false;
        static void pump(void* context)
        {
            auto& self = *static_cast<DeleteFeed*>(context);
            check(++self.frames < 240, "Saved game deletion dialog responds");
            if (WindowManager::find(WindowType::confirmationPrompt))
            {
                if (!self.answered && self.confirmationFrames++ == 1)
                {
                    check(fs::exists(self.file), "Save remains on disk until confirmation");
                    screenshot(self.evidence / "save-delete-confirm.png");
                    queueTap(*self.touch, widgetPoint(WindowType::confirmationPrompt, WidgetId(self.accept ? "okButton" : "cancelButton")));
                    self.answered = true;
                }
            }
            else if (auto* browser = WindowManager::find(WindowType::fileBrowserPrompt))
            {
                if (self.stage == 0)
                {
                    const auto& list = *std::find_if(browser->widgets.begin(), browser->widgets.end(), [](const auto& w) { return w.id == WidgetId("scrollview"); });
                    queueTap(*self.touch, { float(browser->x + list.left + 30), float(browser->y + list.top + browser->rowHeight / 2) });
                    self.stage = 1;
                }
                else if (self.stage == 1 && browser->var_85A >= 0)
                {
                    screenshot(self.evidence / "save-selected.png");
                    queueTap(*self.touch, widgetPoint(WindowType::fileBrowserPrompt, WidgetId("delete_button")));
                    self.stage = 2;
                }
                else if (self.stage == 2 && self.answered)
                {
                    check(fs::exists(self.file) != self.accept, "Save deletion honours the confirmation decision");
                    if (self.accept)
                    {
                        check(browser->var_85A == -1, "Deleted save is deselected from the refreshed list");
                    }
                    queueTap(*self.touch, widgetPoint(WindowType::fileBrowserPrompt, WidgetId("close_button")));
                    self.stage = 3;
                }
            }
            self.touch->process();
        }
    };
    const auto directory = user / "delete-test";
    fs::create_directories(directory);
    const auto file = directory / "Touch save.sv5";
    check(S5::exportGameStateToFile(file, S5::SaveFlags::noWindowClose), "Create isolated save deletion fixture");
    for (bool accept : { false, true })
    {
        DeleteFeed feed{ &touch, file, user, accept };
        Input::setTouchInputHook(DeleteFeed::pump, &feed);
        const auto result = Windows::PromptBrowse::open(Windows::PromptBrowse::browse_type::load, file.u8string(), S5::filterSV5, StringIds::title_prompt_load_game);
        restorePump();
        check(!result && feed.stage == 3, "Deletion returns to the browser without loading or leaving a stuck modal");
    }
    check(S5::exportGameStateToFile(file, S5::SaveFlags::noWindowClose), "Recreate isolated save for loading");
    struct LoadFeed
    {
        App::GameTouch* touch;
        int stage = 0, frames = 0;
        static void pump(void* context)
        {
            auto& self = *static_cast<LoadFeed*>(context);
            check(++self.frames < 120, "Touch Load completes");
            if (auto* browser = WindowManager::find(WindowType::fileBrowserPrompt))
            {
                if (self.stage == 0)
                {
                    const auto& list = *std::find_if(browser->widgets.begin(), browser->widgets.end(), [](const auto& w) { return w.id == WidgetId("scrollview"); });
                    queueTap(*self.touch, { float(browser->x + list.left + 30), float(browser->y + list.top + browser->rowHeight / 2) });
                    self.stage = 1;
                }
                else if (self.stage == 1 && browser->var_85A >= 0)
                {
                    queueTap(*self.touch, widgetPoint(WindowType::fileBrowserPrompt, WidgetId("ok_button")));
                    self.stage = 2;
                }
            }
            self.touch->process();
        }
    } load{ &touch };
    Input::setTouchInputHook(LoadFeed::pump, &load);
    const auto loaded = Windows::PromptBrowse::open(Windows::PromptBrowse::browse_type::load, file.u8string(), S5::filterSV5, StringIds::title_prompt_load_game);
    restorePump();
    check(loaded && fs::u8path(*loaded) == file && load.stage == 2, "Explicit Load opens the selected file after adding touch deletion");
    std::cout << "PASS save selection, visible Delete, confirmation cancel/accept, exact lowercase path deletion and refreshed browser\n";
    touch.detach();
    WindowManager::closeAllFloatingWindows();
}
