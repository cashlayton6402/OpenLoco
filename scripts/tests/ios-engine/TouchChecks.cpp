#include "EngineSession.h"
#include "GameTouch.h"
#include <OpenLoco/Config.h>
#include <OpenLoco/Game.h>
#include <OpenLoco/GameCommands/GameCommands.h>
#include <OpenLoco/Input.h>
#include <OpenLoco/Map/TileManager.h>
#include <OpenLoco/Objects/ObjectManager.h>
#include <OpenLoco/Objects/RoadObject.h>
#include <OpenLoco/Objects/TrackObject.h>
#include <OpenLoco/SceneManager.h>
#include <OpenLoco/Ui.h>
#include <OpenLoco/Ui/Dropdown.h>
#include <OpenLoco/Ui/ToolManager.h>
#include <OpenLoco/Ui/WindowManager.h>
#include <OpenLoco/Ui/Windows/Construction/Construction.h>
#include <OpenLoco/World/Company.h>
#include <OpenLoco/World/CompanyManager.h>
#include <SDL3/SDL.h>
#include <iostream>
#include <stdexcept>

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
    Ios::TouchPoint widgetPoint(WindowType type, WidgetId id)
    {
        auto* window = WindowManager::find(type);
        check(window != nullptr, "Touch regression window exists");
        for (const auto& widget : window->widgets)
        {
            if (widget.id == id && widget.type != WidgetType::empty)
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
    void construction(App::EngineSession& engine, App::GameTouch& touch, bool road)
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
        check(transportCount() > before, "Tap the same preview to place actual track/road");
        check(CompanyManager::getPlayerCompany()->cash.asInt64() < cash, "Confirmed placement pays actual construction cost");
        tap(engine, touch, WindowType::construction, WidgetId("close_button"));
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
        finger(touch, SDL_EVENT_FINGER_DOWN, { 400, 400 }, 10);
        finger(touch, SDL_EVENT_FINGER_DOWN, { 500, 400 }, 11);
        finger(touch, SDL_EVENT_FINGER_MOTION, { 550, 400 }, 11);
        finger(touch, SDL_EVENT_FINGER_UP, { 550, 400 }, 11);
        finger(touch, SDL_EVENT_FINGER_UP, { 400, 400 }, 10);
        ticks(engine);
        check(main->viewports[0]->zoom < zoom, "Pinch out zooms in");
        std::cout << "PASS raw-touch viewport drag and two-finger zoom\n";
        SceneManager::setPauseFlag(PauseFlags::player);
        construction(engine, touch, false);
        construction(engine, touch, true);
        SceneManager::unsetPauseFlag(PauseFlags::player);
    }
    catch (...)
    {
        touch.detach();
        throw;
    }
    touch.detach();
}
