#include "Audio/Audio.h"
#include "Config.h"
#include "Date.h"
#include "Entities/EntityManager.h"
#include "Game.h"
#include "GameCommands/GameCommands.h"
#include "GameCommands/General/LoadSaveQuit.h"
#include "GameCommands/General/SetGameSpeed.h"
#include "GameCommands/General/TogglePause.h"
#include "GameState.h"
#include "Graphics/Colour.h"
#include "Graphics/DrawingContext.h"
#include "Graphics/Gfx.h"
#include "Graphics/ImageIds.h"
#include "Graphics/TextRenderer.h"
#include "Input.h"
#include "Jukebox.h"
#include "Localisation/StringIds.h"
#include "MultiPlayer.h"
#include "Network/Network.h"
#include "Objects/CompetitorObject.h"
#include "Objects/InterfaceSkinObject.h"
#include "Objects/LandObject.h"
#include "Objects/ObjectManager.h"
#include "Objects/RoadObject.h"
#include "Objects/TrackObject.h"
#include "Objects/WaterObject.h"
#include "S5/S5.h"
#include "Scenario/ScenarioOptions.h"
#include "SceneManager.h"
#include "Tutorial.h"
#include "Ui/Dropdown.h"
#include "Ui/MobileTheme.h"
#include "Ui/Screenshot.h"
#include "Ui/ToolManager.h"
#include "Ui/Widget.h"
#include "Ui/Widgets/ButtonWidget.h"
#include "Ui/Widgets/ImageButtonAltWidget.h"
#include "Ui/WindowManager.h"
#include "Ui/Windows/Construction/Construction.h"
#include "Vehicles/Vehicle.h"
#include "Vehicles/VehicleHead.h"
#include "Vehicles/VehicleManager.h"
#include "World/Company.h"
#include "World/CompanyManager.h"
#include "World/StationManager.h"
#include "World/TownManager.h"

#include <OpenLoco/Utility/LookupTable.hpp>
#include <cstring>

namespace OpenLoco::Ui::Windows::ToolbarTop
{
    static uint8_t _defaultPortObjectId; // 0x009C870D
    static uint8_t _defaultTownObjectId; // 0x009C870C
    static uint32_t _zoomTicks;          // 0x009C86F8

    // Temporary storage for road menu dropdown (populated in mouseDown, consumed in dropdown callback)
    static AvailableTracksAndRoads _roadMenuObjects;

    // Temporary storage for railroad menu dropdown (populated in mouseDown, consumed in dropdown callback)
    static AvailableTracksAndRoads _railroadMenuObjects;

    enum widx
    {
        loadsave_menu,
        audio_menu,
        cheats_menu,
        map_generation_menu,

        zoom_menu,
        rotate_menu,
        view_menu,

        terraform_menu,
        railroad_menu,
        road_menu,
        port_menu,
        build_vehicles_menu,

        vehicles_menu,
        stations_menu,
        towns_menu,
        mobile_settings,
        mobile_companies,
        mobile_messages,
        mobile_pause,
        mobile_build,
        mobile_cancel,
        mobile_status,
        mobile_speed,
        mobile_map,
        mobile_rotate_left,
        mobile_charts,
        mobile_profile,
        mobile_balance,
        mobile_date,
        mobile_terrain_clear,
        mobile_terrain_land,
        mobile_terrain_water,
        mobile_terrain_trees,
        mobile_remove,
        mobile_raise,
        mobile_lower,
        mobile_area_less,
        mobile_area_more,
        mobile_corner_top,
        mobile_corner_right,
        mobile_corner_bottom,
        mobile_corner_left,
        mobile_corner_all,
        mobile_airports,
        mobile_ports,
        mobile_industries,
    };

    namespace Widx
    {
        constexpr WidgetId kLoadsaveMenu{ "loadsave_menu" };
        constexpr WidgetId kAudioMenu{ "audio_menu" };
        constexpr WidgetId kCheatsMenu{ "cheats_menu" };
        constexpr WidgetId kMapGenerationMenu{ "map_generation_menu" };

        constexpr WidgetId kZoomMenu{ "zoom_menu" };
        constexpr WidgetId kRotateMenu{ "rotate_menu" };
        constexpr WidgetId kViewMenu{ "view_menu" };
        constexpr WidgetId kTerraformMenu{ "terraform_menu" };
        constexpr WidgetId kRailroadMenu{ "railroad_menu" };
        constexpr WidgetId kRoadMenu{ "road_menu" };
        constexpr WidgetId kPortMenu{ "port_menu" };
        constexpr WidgetId kBuildVehiclesMenu{ "build_vehicles_menu" };

        constexpr WidgetId kVehiclesMenu{ "vehicles_menu" };
        constexpr WidgetId kStationsMenu{ "stations_menu" };
        constexpr WidgetId kTownsMenu{ "towns_menu" };
    }

    static constexpr auto _widgets = makeWidgets(
        // Left-hand side
        Widgets::ImageButtonAlt(Widx::kLoadsaveMenu, { 0, 0 }, { 30, 28 }, WindowColour::primary),
        Widgets::ImageButtonAlt(Widx::kAudioMenu, { 30, 0 }, { 30, 28 }, WindowColour::primary),
        Widgets::ImageButtonAlt(Widx::kCheatsMenu, { 60, 0 }, { 30, 28 }, WindowColour::primary),
        Widgets::ImageButtonAlt(Widx::kMapGenerationMenu, { 60, 0 }, { 30, 28 }, WindowColour::primary),

        Widgets::ImageButtonAlt(Widx::kZoomMenu, { 104, 0 }, { 30, 28 }, WindowColour::secondary),
        Widgets::ImageButtonAlt(Widx::kRotateMenu, { 134, 0 }, { 30, 28 }, WindowColour::secondary),
        Widgets::ImageButtonAlt(Widx::kViewMenu, { 164, 0 }, { 30, 28 }, WindowColour::secondary),

        // Right-hand side
        Widgets::ImageButtonAlt(Widx::kTerraformMenu, { 267, 0 }, { 30, 28 }, WindowColour::tertiary),
        Widgets::ImageButtonAlt(Widx::kRailroadMenu, { 387, 0 }, { 30, 28 }, WindowColour::tertiary),
        Widgets::ImageButtonAlt(Widx::kRoadMenu, { 357, 0 }, { 30, 28 }, WindowColour::tertiary),
        Widgets::ImageButtonAlt(Widx::kPortMenu, { 417, 0 }, { 30, 28 }, WindowColour::tertiary),
        Widgets::ImageButtonAlt(Widx::kBuildVehiclesMenu, { 417, 0 }, { 30, 28 }, WindowColour::tertiary),

        Widgets::ImageButtonAlt(Widx::kVehiclesMenu, { 490, 0 }, { 30, 28 }, WindowColour::quaternary),
        Widgets::ImageButtonAlt(Widx::kStationsMenu, { 520, 0 }, { 30, 28 }, WindowColour::quaternary),
        Widgets::ImageButtonAlt(Widx::kTownsMenu, { 460, 0 }, { 30, 28 }, WindowColour::quaternary),
        Widgets::Button(WidgetId{ "mobile_settings" }, { 0, 0 }, { 80, 56 }, WindowColour::primary, StringIds::empty),
        Widgets::Button(WidgetId{ "mobile_companies" }, { 0, 0 }, { 80, 56 }, WindowColour::primary, StringIds::empty),
        Widgets::Button(WidgetId{ "mobile_messages" }, { 0, 0 }, { 80, 56 }, WindowColour::primary, StringIds::empty),
        Widgets::Button(WidgetId{ "mobile_pause" }, { 0, 0 }, { 80, 56 }, WindowColour::primary, StringIds::empty),
        Widgets::Button(WidgetId{ "mobile_build" }, { 0, 0 }, { 80, 56 }, WindowColour::primary, StringIds::empty),
        Widgets::Button(WidgetId{ "mobile_cancel" }, { 0, 0 }, { 80, 56 }, WindowColour::primary, StringIds::empty),
        Widgets::Button(WidgetId{ "mobile_status" }, { 0, 0 }, { 80, 56 }, WindowColour::primary, StringIds::empty),
        Widgets::Button(WidgetId{ "mobile_speed" }, { 0, 0 }, { 80, 44 }, WindowColour::primary, StringIds::empty, StringIds::tooltip_speed_fast_forward),
        Widgets::Button(WidgetId{ "mobile_map" }, { 0, 0 }, { 64, 64 }, WindowColour::primary, StringIds::empty, StringIds::menu_map),
        Widgets::Button(WidgetId{ "mobile_rotate_left" }, { 0, 0 }, { 44, 64 }, WindowColour::primary, StringIds::empty, StringIds::menu_rotate_anti_clockwise),
        Widgets::Button(WidgetId{ "mobile_charts" }, { 0, 0 }, { 64, 64 }, WindowColour::primary, StringIds::empty, StringIds::tab_company_performance),
        Widgets::Button(WidgetId{ "mobile_profile" }, { 0, 0 }, { 60, 60 }, WindowColour::primary, StringIds::empty, StringIds::mobile_companies),
        Widgets::Button(WidgetId{ "mobile_balance" }, { 0, 0 }, { 130, 44 }, WindowColour::primary, StringIds::empty),
        Widgets::Button(WidgetId{ "mobile_date" }, { 0, 0 }, { 132, 44 }, WindowColour::primary, StringIds::empty),
        Widgets::Button(WidgetId{ "mobile_terrain_clear" }, { 0, 0 }, { 60, 60 }, WindowColour::primary, StringIds::empty),
        Widgets::Button(WidgetId{ "mobile_terrain_land" }, { 0, 0 }, { 60, 60 }, WindowColour::primary, StringIds::empty),
        Widgets::Button(WidgetId{ "mobile_terrain_water" }, { 0, 0 }, { 60, 60 }, WindowColour::primary, StringIds::empty),
        Widgets::Button(WidgetId{ "mobile_terrain_trees" }, { 0, 0 }, { 60, 60 }, WindowColour::primary, StringIds::empty),
        Widgets::Button(WidgetId{ "mobile_remove" }, { 0, 0 }, { 60, 60 }, WindowColour::primary, StringIds::empty),
        Widgets::Button(WidgetId{ "mobile_raise" }, { 0, 0 }, { 60, 60 }, WindowColour::primary, StringIds::empty),
        Widgets::Button(WidgetId{ "mobile_lower" }, { 0, 0 }, { 60, 60 }, WindowColour::primary, StringIds::empty),
        Widgets::Button(WidgetId{ "mobile_area_less" }, { 0, 0 }, { 60, 60 }, WindowColour::primary, StringIds::empty),
        Widgets::Button(WidgetId{ "mobile_area_more" }, { 0, 0 }, { 60, 60 }, WindowColour::primary, StringIds::empty),
        Widgets::Button(WidgetId{ "mobile_corner_top" }, { 0, 0 }, { 60, 60 }, WindowColour::primary, StringIds::empty),
        Widgets::Button(WidgetId{ "mobile_corner_right" }, { 0, 0 }, { 60, 60 }, WindowColour::primary, StringIds::empty),
        Widgets::Button(WidgetId{ "mobile_corner_bottom" }, { 0, 0 }, { 60, 60 }, WindowColour::primary, StringIds::empty),
        Widgets::Button(WidgetId{ "mobile_corner_left" }, { 0, 0 }, { 60, 60 }, WindowColour::primary, StringIds::empty),
        Widgets::Button(WidgetId{ "mobile_corner_all" }, { 0, 0 }, { 60, 60 }, WindowColour::primary, StringIds::empty),
        Widgets::Button(WidgetId{ "mobile_airports" }, { 0, 0 }, { 60, 60 }, WindowColour::primary, StringIds::empty),
        Widgets::Button(WidgetId{ "mobile_ports" }, { 0, 0 }, { 60, 60 }, WindowColour::primary, StringIds::empty),
        Widgets::Button(WidgetId{ "mobile_industries" }, { 0, 0 }, { 60, 60 }, WindowColour::primary, StringIds::empty)

    );

    static const WindowEventList& getEvents();

    // 0x00438B26
    void open()
    {
        auto* window = WindowManager::createWindow(
            WindowType::topToolbar,
            { 0, 0 },
            { Ui::width(), 28 },
            WindowFlags::stickToFront | WindowFlags::transparent | WindowFlags::noBackground,
            getEvents());

        window->setWidgets(_widgets);
        window->initScrollWidgets();

        _defaultPortObjectId = 0;
        _defaultTownObjectId = 0;
        _zoomTicks = 0;

        auto* skin = ObjectManager::get<InterfaceSkinObject>();
        if (skin != nullptr)
        {
            window->setColour(WindowColour::primary, skin->topToolbarPrimaryColour);
            window->setColour(WindowColour::secondary, skin->topToolbarSecondaryColour);
            window->setColour(WindowColour::tertiary, skin->topToolbarTertiaryColour);
            window->setColour(WindowColour::quaternary, skin->topToolbarQuaternaryColour);
        }
    }

    enum class LoadSaveDropdownId
    {
        loadGame,
        saveGame,
        loadLandscape,
        saveLandscape,
        about,
        options,
        screenshot,
        giantScreenshot,
        server,
        quitToMenu,
        quitToDesktop
    };

    // 0x0043B0F7
    static void loadsaveMenuMouseDown(Window& self, WidgetIndex_t widgetIndex)
    {
        auto d = Dropdown::create()
                     .below(self, widgetIndex);

        if (SceneManager::isEditorMode())
        {
            d.item(LoadSaveDropdownId::loadLandscape, StringIds::load_landscape);
            d.item(LoadSaveDropdownId::saveLandscape, StringIds::save_landscape);
        }
        else
        {
            d.item(LoadSaveDropdownId::loadGame, StringIds::menu_load_game);
            d.item(LoadSaveDropdownId::saveGame, StringIds::menu_save_game);
        }

        d.separator()
            .item(LoadSaveDropdownId::about, StringIds::menu_about)
            .item(LoadSaveDropdownId::options, StringIds::options)
            .item(LoadSaveDropdownId::screenshot, StringIds::menu_screenshot);

        // TODO: REMOVE WHEN REWORKING TUTORIALS (the if statement - keep the item) (and tutorial.h include above)
        if (OpenLoco::Tutorial::state() == OpenLoco::Tutorial::State::none)
        {
            d.item(LoadSaveDropdownId::giantScreenshot, StringIds::menu_giant_screenshot);
        }

        auto& newConfig = Config::get();
        if (newConfig.network.enabled)
        {
            d.separator();
            if (SceneManager::isNetworked())
            {
                if (SceneManager::isNetworkHost())
                {
                    d.item(LoadSaveDropdownId::server, StringIds::closeServer);
                }
                else
                {
                    d.item(LoadSaveDropdownId::server, StringIds::disconnect);
                }
            }
            else
            {
                d.item(LoadSaveDropdownId::server, StringIds::startServer);
            }
        }

        d.separator()
            .item(LoadSaveDropdownId::quitToMenu, StringIds::menu_quit_to_menu)
            .item(LoadSaveDropdownId::quitToDesktop, StringIds::menu_exit_openloco)
            .highlight(LoadSaveDropdownId::saveGame)
            .show();
    }

    // 0x0043B1C4
    static void prepareSaveGame()
    {
        ToolManager::toolCancel();

        if (SceneManager::isNetworked())
        {
            if (GameCommands::getUpdatingCompanyId() == CompanyManager::getControllingId())
            {
                GameCommands::do_72();
                MultiPlayer::setFlag(MultiPlayer::flags::flag_2);
            }
            return;
        }

        auto res = OpenLoco::Game::saveSaveGameOpen();
        if (!res)
        {
            // Cancelled by user
            Gfx::invalidateScreen();
            return;
        }

        auto path = fs::u8path(*res).replace_extension(S5::extensionSV5);
        OpenLoco::Game::setActiveSavePath(path.u8string());

        S5::SaveFlags flags = S5::SaveFlags::none;
        if (Config::get().exportObjectsWithSaves)
        {
            flags = S5::SaveFlags::packCustomObjects;
        }

        if (!S5::exportGameStateToFile(path, flags))
        {
            Error::open(StringIds::error_game_save_failed, StringIds::null);
        }
    }

    static void startOrCloseServer()
    {
        if (SceneManager::isNetworked())
        {
            Network::close();
        }
        else
        {
            Network::openServer();
        }
    }

    // 0x0043B154
    static void loadsaveMenuDropdown([[maybe_unused]] Window& self, [[maybe_unused]] WidgetIndex_t widgetIndex, int16_t itemIndex)
    {
        auto id = Dropdown::getSelectedItem<LoadSaveDropdownId>(itemIndex);
        if (!id)
        {
            return;
        }

        switch (*id)
        {
            case LoadSaveDropdownId::loadGame:
                // Load game
                {
                    GameCommands::LoadSaveQuitGameArgs loadGameArgs{};
                    loadGameArgs.loadQuitMode = LoadOrQuitMode::loadGamePrompt;
                    loadGameArgs.saveMode = GameCommands::LoadSaveQuitGameArgs::SaveMode::promptSave;
                    GameCommands::doCommand(loadGameArgs, GameCommands::Flags::apply);
                }
                break;

            case LoadSaveDropdownId::saveGame:
                // Save game
                prepareSaveGame();
                break;

            case LoadSaveDropdownId::loadLandscape:
            {
                GameCommands::LoadSaveQuitGameArgs args{};
                args.loadQuitMode = LoadOrQuitMode::loadGamePrompt;
                args.saveMode = GameCommands::LoadSaveQuitGameArgs::SaveMode::promptSave;
                GameCommands::doCommand(args, GameCommands::Flags::apply);
            }
            break;

            case LoadSaveDropdownId::saveLandscape:
            {
                if (Scenario::getOptions().editorStep == EditorController::Step::objectSelection)
                {
                    if (!ObjectSelectionWindow::tryCloseWindow())
                    {
                        // Try close has failed so do not open save window!
                        return;
                    }
                }
                WindowManager::closeAllFloatingWindows();
                ToolManager::toolCancel();

                // Save Landscape
                if (auto res = OpenLoco::Game::saveLandscapeOpen())
                {
                    OpenLoco::Game::saveLandscape(*res);
                    Gfx::invalidateScreen();
                }
                break;
            }

            case LoadSaveDropdownId::about:
                About::open();
                break;

            case LoadSaveDropdownId::options:
                Options::open();
                break;

            case LoadSaveDropdownId::screenshot:
                triggerScreenshotCountdown(10, ScreenshotType::regular);
                break;

            case LoadSaveDropdownId::giantScreenshot:
                triggerScreenshotCountdown(10, ScreenshotType::giant);
                break;

            case LoadSaveDropdownId::server:
                startOrCloseServer();
                break;

            case LoadSaveDropdownId::quitToMenu:
                // Return to title screen
                {
                    GameCommands::LoadSaveQuitGameArgs quitToMenuArgs{};
                    quitToMenuArgs.loadQuitMode = LoadOrQuitMode::returnToTitlePrompt;
                    quitToMenuArgs.saveMode = GameCommands::LoadSaveQuitGameArgs::SaveMode::promptSave;
                    GameCommands::doCommand(quitToMenuArgs, GameCommands::Flags::apply);
                }
                break;

            case LoadSaveDropdownId::quitToDesktop:
                // Exit to desktop
                {
                    GameCommands::LoadSaveQuitGameArgs quitToDesktopArgs{};
                    quitToDesktopArgs.loadQuitMode = LoadOrQuitMode::quitGamePrompt;
                    quitToDesktopArgs.saveMode = GameCommands::LoadSaveQuitGameArgs::SaveMode::promptSave;
                    GameCommands::doCommand(quitToDesktopArgs, GameCommands::Flags::apply);
                }
                break;
        }
    }

    // 0x0043B04B
    static void audioMenuMouseDown(Window& self, WidgetIndex_t widgetIndex)
    {
        Dropdown::add(0, StringIds::dropdown_without_checkmark, StringIds::menu_mute);
        Dropdown::add(1, StringIds::dropdown_without_checkmark, StringIds::menu_play_music);
        Dropdown::add(2, 0);
        Dropdown::add(3, StringIds::menu_open_audio_options);
        Dropdown::add(4, StringIds::menu_open_jukebox);
        Dropdown::showBelow(&self, widgetIndex, 5, 0);

        if (!Audio::isAudioEnabled())
        {
            Dropdown::setItemSelected(0);
        }

        if (Config::get().audio.playJukeboxMusic)
        {
            Dropdown::setItemSelected(1);
        }

        if (SceneManager::isEditorMode())
        {
            Dropdown::setItemDisabled(1);
            Dropdown::setItemDisabled(4);
        }

        Dropdown::setHighlightedItem(0);
    }

    // 0x0043B0B8
    static void audioMenuDropdown([[maybe_unused]] Window& self, [[maybe_unused]] WidgetIndex_t widgetIndex, int16_t itemIndex)
    {
        if (itemIndex == -1)
        {
            itemIndex = Dropdown::getHighlightedItem();
        }

        switch (itemIndex)
        {
            case 0: // "Mute"
                Audio::toggleSound();
                break;

            case 1: // "Play Music"
            {
                auto& config = Config::get().audio;
                if (config.playJukeboxMusic)
                {
                    Jukebox::disableMusic();
                }
                else
                {
                    Jukebox::enableMusic();
                }

                WindowManager::invalidate(WindowType::musicJukebox);
                break;
            }

            case 3:
                Options::openAudioSettings();
                break;

            case 4:
                MusicJukebox::open();
                break;
        }
    }

    static void cheatsMenuMouseDown(Window& self, WidgetIndex_t widgetIndex)
    {
        Dropdown::add(0, StringIds::cheats);
        Dropdown::add(1, StringIds::tile_inspector);
        Dropdown::add(2, StringIds::open_scenario_options);
        Dropdown::add(3, StringIds::open_object_selection);
        Dropdown::add(4, 0);
        Dropdown::add(5, StringIds::dropdown_without_checkmark, StringIds::cheat_enable_sandbox_mode);
        Dropdown::add(6, StringIds::dropdown_without_checkmark, StringIds::cheat_allow_building_while_paused);
        Dropdown::add(7, StringIds::dropdown_without_checkmark, StringIds::cheat_allow_manual_driving);
        Dropdown::showBelow(&self, widgetIndex, 8, 0);

        if (SceneManager::isSandboxMode())
        {
            Dropdown::setItemSelected(5);
        }

        if (SceneManager::isPauseOverrideEnabled())
        {
            Dropdown::setItemSelected(6);
        }

        if (SceneManager::isDriverCheatEnabled())
        {
            Dropdown::setItemSelected(7);
        }
    }

    static void cheatsMenuDropdown([[maybe_unused]] Window& self, [[maybe_unused]] WidgetIndex_t widgetIndex, int16_t itemIndex)
    {
        if (itemIndex == -1)
        {
            itemIndex = 0;
        }

        switch (itemIndex)
        {
            case 0:
                Cheats::open();
                break;

            case 1:
                TileInspector::open();
                break;

            case 2:
                ScenarioOptions::open();
                break;

            case 3:
                ObjectSelectionWindow::open();
                break;

            case 5:
                if (!SceneManager::isSandboxMode())
                {
                    SceneManager::addSceneFlags(SceneManager::Flags::sandboxMode);
                }
                else
                {
                    SceneManager::removeSceneFlags(SceneManager::Flags::sandboxMode);
                }
                break;

            case 6:
                if (!SceneManager::isPauseOverrideEnabled())
                {
                    SceneManager::addSceneFlags(SceneManager::Flags::pauseOverrideEnabled);
                }
                else
                {
                    SceneManager::removeSceneFlags(SceneManager::Flags::pauseOverrideEnabled);
                }
                break;

            case 7:
                if (!SceneManager::isDriverCheatEnabled())
                {
                    SceneManager::addSceneFlags(SceneManager::Flags::driverCheatEnabled);
                }
                else
                {
                    SceneManager::removeSceneFlags(SceneManager::Flags::driverCheatEnabled);
                }
                break;
        }
    }

    // 0x004402BC
    static void mapGenerationMenuMouseDown(Window& self, WidgetIndex_t widgetIndex)
    {
        Dropdown::add(0, StringIds::landscape_generation_options);
        auto numItems = 1;

        if (Config::get().cheatsMenuEnabled)
        {
            Dropdown::add(1, StringIds::tile_inspector);
            numItems += 1;
        }

        Dropdown::showBelow(&self, widgetIndex, numItems, 0);
        Dropdown::setHighlightedItem(0);
    }

    // 0x004402DA
    static void mapGenerationMenuDropdown([[maybe_unused]] Window& self, [[maybe_unused]] WidgetIndex_t widgetIndex, int16_t itemIndex)
    {
        if (itemIndex == -1)
        {
            itemIndex = Dropdown::getHighlightedItem();
        }

        switch (itemIndex)
        {
            case 0:
                Windows::LandscapeGeneration::open();
                break;

            case 1:
                TileInspector::open();
                break;
        }
    }

    // 0x0043A78E
    static void zoomMenuMouseDown(Window& self, WidgetIndex_t widgetIndex)
    {
        auto interface = ObjectManager::get<InterfaceSkinObject>();

        Dropdown::add(0, StringIds::menu_sprite_stringid, { interface->img + InterfaceSkin::ImageIds::toolbar_menu_zoom_in, StringIds::menu_zoom_in });
        Dropdown::add(1, StringIds::menu_sprite_stringid, { interface->img + InterfaceSkin::ImageIds::toolbar_menu_zoom_out, StringIds::menu_zoom_out });

        static constexpr uint32_t kMapSpritesByRotation[] = {
            InterfaceSkin::ImageIds::toolbar_menu_map_north,
            InterfaceSkin::ImageIds::toolbar_menu_map_west,
            InterfaceSkin::ImageIds::toolbar_menu_map_south,
            InterfaceSkin::ImageIds::toolbar_menu_map_east,
        };

        uint32_t mapSprite = kMapSpritesByRotation[WindowManager::getCurrentRotation()];

        Dropdown::add(2, StringIds::menu_sprite_stringid, { interface->img + mapSprite, StringIds::menu_map });
        Dropdown::showBelow(&self, widgetIndex, 3, 25, (1 << 6));
        Dropdown::setHighlightedItem(0);

        auto mainWindow = WindowManager::getMainWindow();
        if (mainWindow->viewports[0]->zoom == ZoomLevel::min)
        {
            Dropdown::setItemDisabled(0);
            Dropdown::setHighlightedItem(1);
        }

        if (mainWindow->viewports[0]->zoom == ZoomLevel::max)
        {
            Dropdown::setItemDisabled(1);
            _zoomTicks = 1000;
        }

        if (mainWindow->viewports[0]->zoom != ZoomLevel::max && _zoomTicks <= 32)
        {
            Dropdown::setHighlightedItem(1);
        }
    }

    // 0x0043A86D
    static void zoomMenuDropdown([[maybe_unused]] Window& self, [[maybe_unused]] WidgetIndex_t widgetIndex, int16_t itemIndex)
    {
        if (itemIndex == -1)
        {
            itemIndex = Dropdown::getHighlightedItem();
        }

        auto* mainWindow = WindowManager::getMainWindow();

        if (itemIndex == 0)
        {
            mainWindow->viewportZoomIn(false);
            TownManager::updateLabels();
            StationManager::updateLabels();
        }
        else if (itemIndex == 1)
        {
            _zoomTicks = 0;
            mainWindow->viewportZoomOut(false);
            TownManager::updateLabels();
            StationManager::updateLabels();
        }
        else if (itemIndex == 2)
        {
            MapWindow::open();
        }
    }

    // 0x0043A5C5
    static void rotateMenuMouseDown(Window& self, WidgetIndex_t widgetIndex)
    {
        auto interface = ObjectManager::get<InterfaceSkinObject>();

        Dropdown::add(0, StringIds::menu_sprite_stringid, { interface->img + InterfaceSkin::ImageIds::toolbar_menu_rotate_clockwise, StringIds::menu_rotate_clockwise });
        Dropdown::add(1, StringIds::menu_sprite_stringid, { interface->img + InterfaceSkin::ImageIds::toolbar_menu_rotate_anti_clockwise, StringIds::menu_rotate_anti_clockwise });
        Dropdown::showBelow(&self, widgetIndex, 2, 25, (1 << 6));
        Dropdown::setHighlightedItem(0);
    }

    // 0x0043A624
    static void rotateMenuDropdown([[maybe_unused]] Window& self, [[maybe_unused]] WidgetIndex_t widgetIndex, int16_t itemIndex)
    {
        if (itemIndex == -1)
        {
            itemIndex = Dropdown::getHighlightedItem();
        }

        auto mouseButtonUsed = Input::getLastKnownButtonState();
        auto* mainWindow = WindowManager::getMainWindow();

        if (itemIndex == 1 || mouseButtonUsed == Input::MouseButton::rightPressed)
        {
            mainWindow->viewportRotateLeft();
            TownManager::updateLabels();
            StationManager::updateLabels();
            MapWindow::centerOnViewPoint();
        }
        else if (itemIndex == 0)
        {
            mainWindow->viewportRotateRight();
            TownManager::updateLabels();
            StationManager::updateLabels();
            MapWindow::centerOnViewPoint();
        }
    }

    // 0x0043ADF6
    static void viewMenuMouseDown(Window& self, WidgetIndex_t widgetIndex)
    {
        Dropdown::add(0, StringIds::dropdown_without_checkmark, StringIds::menu_underground_view);
        Dropdown::add(1, StringIds::dropdown_without_checkmark, StringIds::menuSeeThroughTracks);
        Dropdown::add(2, StringIds::dropdown_without_checkmark, StringIds::menuSeeThroughRoads);
        Dropdown::add(3, StringIds::dropdown_without_checkmark, StringIds::menuSeeThroughTrees);
        Dropdown::add(4, StringIds::dropdown_without_checkmark, StringIds::menuSeeThroughBuildings);
        Dropdown::add(5, StringIds::dropdown_without_checkmark, StringIds::menuSeeThroughScenery);
        Dropdown::add(6, StringIds::dropdown_without_checkmark, StringIds::menuSeeThroughBridges);
        Dropdown::add(7, 0);
        Dropdown::add(8, StringIds::dropdown_without_checkmark, StringIds::menu_height_marks_on_land);
        Dropdown::add(9, StringIds::dropdown_without_checkmark, StringIds::menu_height_marks_on_tracks_roads);
        Dropdown::add(10, StringIds::dropdown_without_checkmark, StringIds::menu_one_way_direction_arrows);
        Dropdown::add(11, 0);
        Dropdown::add(12, StringIds::dropdown_without_checkmark, StringIds::menu_town_names_displayed);
        Dropdown::add(13, StringIds::dropdown_without_checkmark, StringIds::menu_station_names_displayed);
        Dropdown::showBelow(&self, widgetIndex, 14, 0);

        ViewportFlags current_viewport_flags = WindowManager::getMainWindow()->viewports[0]->flags;

        if ((current_viewport_flags & ViewportFlags::underground_view) != ViewportFlags::none)
        {
            Dropdown::setItemSelected(0);
        }

        if ((current_viewport_flags & ViewportFlags::seeThroughTracks) != ViewportFlags::none)
        {
            Dropdown::setItemSelected(1);
        }

        if ((current_viewport_flags & ViewportFlags::seeThroughRoads) != ViewportFlags::none)
        {
            Dropdown::setItemSelected(2);
        }

        if ((current_viewport_flags & ViewportFlags::seeThroughTrees) != ViewportFlags::none)
        {
            Dropdown::setItemSelected(3);
        }

        if ((current_viewport_flags & ViewportFlags::seeThroughBuildings) != ViewportFlags::none)
        {
            Dropdown::setItemSelected(4);
        }

        if ((current_viewport_flags & ViewportFlags::seeThroughScenery) != ViewportFlags::none)
        {
            Dropdown::setItemSelected(5);
        }

        if ((current_viewport_flags & ViewportFlags::seeThroughBridges) != ViewportFlags::none)
        {
            Dropdown::setItemSelected(6);
        }

        if ((current_viewport_flags & ViewportFlags::height_marks_on_land) != ViewportFlags::none)
        {
            Dropdown::setItemSelected(8);
        }

        if ((current_viewport_flags & ViewportFlags::height_marks_on_tracks_roads) != ViewportFlags::none)
        {
            Dropdown::setItemSelected(9);
        }

        if ((current_viewport_flags & ViewportFlags::one_way_direction_arrows) != ViewportFlags::none)
        {
            Dropdown::setItemSelected(10);
        }

        if ((current_viewport_flags & ViewportFlags::hideTownNames) == ViewportFlags::none)
        {
            Dropdown::setItemSelected(12);
        }

        if ((current_viewport_flags & ViewportFlags::hideStationNames) == ViewportFlags::none)
        {
            Dropdown::setItemSelected(13);
        }

        Dropdown::setHighlightedItem(0);
    }

    // 0x0043AF37
    static void viewMenuDropdown([[maybe_unused]] Window& self, [[maybe_unused]] WidgetIndex_t widgetIndex, int16_t itemIndex)
    {
        if (itemIndex == -1)
        {
            itemIndex = Dropdown::getHighlightedItem();
        }

        auto* mainWindow = WindowManager::getMainWindow();
        auto* viewport = mainWindow->viewports[0];

        if (itemIndex == 0)
        {
            viewport->toggleVisibility(ViewportFlags::underground_view);
        }
        else if (itemIndex == 1)
        {
            viewport->toggleVisibility(ViewportFlags::seeThroughTracks);
        }
        else if (itemIndex == 2)
        {
            viewport->toggleVisibility(ViewportFlags::seeThroughRoads);
        }
        else if (itemIndex == 3)
        {
            viewport->toggleVisibility(ViewportFlags::seeThroughTrees);
        }
        else if (itemIndex == 4)
        {
            viewport->toggleVisibility(ViewportFlags::seeThroughBuildings);
        }
        else if (itemIndex == 5)
        {
            viewport->toggleVisibility(ViewportFlags::seeThroughScenery);
        }
        else if (itemIndex == 6)
        {
            viewport->toggleVisibility(ViewportFlags::seeThroughBridges);
        }
        else if (itemIndex == 8)
        {
            viewport->toggleVisibility(ViewportFlags::height_marks_on_land);
        }
        else if (itemIndex == 9)
        {
            viewport->toggleVisibility(ViewportFlags::height_marks_on_tracks_roads);
        }
        else if (itemIndex == 10)
        {
            viewport->toggleVisibility(ViewportFlags::one_way_direction_arrows);
        }
        else if (itemIndex == 12)
        {
            viewport->toggleVisibility(ViewportFlags::hideTownNames);
        }
        else if (itemIndex == 13)
        {
            viewport->toggleVisibility(ViewportFlags::hideStationNames);
        }

        mainWindow->invalidate();
    }

    // 0x0043A3C3
    static void terraformMenuMouseDown(Window& self, WidgetIndex_t widgetIndex)
    {
        auto interface = ObjectManager::get<InterfaceSkinObject>();
        auto land = ObjectManager::get<LandObject>(getGameState().defaultLandObjectId);
        auto water = ObjectManager::get<WaterObject>();

        Dropdown::add(0, StringIds::menu_sprite_stringid, { interface->img + InterfaceSkin::ImageIds::toolbar_menu_bulldozer, StringIds::menu_clear_area });
        Dropdown::add(1, StringIds::menu_sprite_stringid, { land->mapPixelImage + Land::ImageIds::toolbar_terraform_land, StringIds::menu_adjust_land });
        Dropdown::add(2, StringIds::menu_sprite_stringid, { water->image + Water::ImageIds::kToolbarTerraformWater, StringIds::menu_adjust_water });
        Dropdown::add(3, StringIds::menu_sprite_stringid, { interface->img + InterfaceSkin::ImageIds::toolbar_menu_plant_trees, StringIds::menu_plant_trees });
        Dropdown::add(4, StringIds::menu_sprite_stringid, { interface->img + InterfaceSkin::ImageIds::toolbar_menu_build_walls, StringIds::menu_build_walls });
        Dropdown::showBelow(&self, widgetIndex, 5, 25, (1 << 6));
        Dropdown::setHighlightedItem(0);
    }

    // 0x0043A4A8
    static void terraformMenuDropdown([[maybe_unused]] Window& self, [[maybe_unused]] WidgetIndex_t widgetIndex, int16_t itemIndex)
    {
        if (itemIndex == -1)
        {
            itemIndex = Dropdown::getHighlightedItem();
        }

        switch (itemIndex)
        {
            case 0:
                Terraform::openClearArea();
                break;

            case 1:
                Terraform::openAdjustLand();
                break;

            case 2:
                Terraform::openAdjustWater();
                break;

            case 3:
                Terraform::openPlantTrees();
                break;

            case 4:
                Terraform::openBuildWalls();
                break;
        }
    }

    // 0x0043A2B0
    static void railroadMenuMouseDown(Window& self, WidgetIndex_t widgetIndex)
    {
        // Load dropdown objects removing any that are not unlocked.
        // Note: This is not using player company id! This looks odd.
        _railroadMenuObjects = companyGetAvailableRailTracks(GameCommands::getUpdatingCompanyId());

        if (_railroadMenuObjects.empty())
        {
            return;
        }

        auto companyColour = CompanyManager::getPlayerCompanyColour();

        // Add available objects to Dropdown.
        uint16_t highlightedItem = 0;

        for (auto i = 0u; i < _railroadMenuObjects.size(); i++)
        {
            uint32_t objImage;
            StringId objStringId;

            auto objIndex = _railroadMenuObjects[i];
            if ((objIndex & (1 << 7)) != 0)
            {
                auto road = ObjectManager::get<RoadObject>(objIndex & 0x7F);
                objStringId = road->name;
                objImage = Gfx::recolour(road->image, companyColour);
            }
            else
            {
                auto track = ObjectManager::get<TrackObject>(objIndex);
                objStringId = track->name;
                objImage = Gfx::recolour(track->image + TrackObj::ImageIds::kUiPreviewImage0, companyColour);
            }

            Dropdown::add(i, StringIds::menu_sprite_stringid_construction, { objImage, objStringId });

            if (objIndex == getGameState().defaultRailroadObjectId)
            {
                highlightedItem = i;
            }
        }

        Dropdown::showBelow(&self, widgetIndex, _railroadMenuObjects.size(), 25, (1 << 6));
        Dropdown::setHighlightedItem(highlightedItem);
    }

    // 0x0043A39F
    static void railroadMenuDropdown([[maybe_unused]] Window& self, [[maybe_unused]] WidgetIndex_t widgetIndex, int16_t itemIndex)
    {
        if (itemIndex == -1)
        {
            itemIndex = Dropdown::getHighlightedItem();
        }

        if (itemIndex == -1)
        {
            return;
        }

        uint8_t objIndex = _railroadMenuObjects[itemIndex];
        Construction::openWithFlags(objIndex);
    }

    // 0x0043A19F
    static void roadMenuMouseDown(Window& self, WidgetIndex_t widgetIndex)
    {
        _roadMenuObjects = companyGetAvailableRoads(CompanyManager::getControllingId());

        // Sanity check: any objects available?
        if (_roadMenuObjects.empty())
        {
            return;
        }

        auto companyColour = CompanyManager::getPlayerCompanyColour();

        // Add available objects to Dropdown.
        uint16_t highlightedItem = 0;
        for (auto i = 0U; i < _roadMenuObjects.size(); i++)
        {
            uint32_t objImage;
            StringId objStringId;

            auto objIndex = _roadMenuObjects[i];
            if ((objIndex & (1 << 7)) != 0)
            {
                auto road = ObjectManager::get<RoadObject>(objIndex & 0x7F);
                objStringId = road->name;
                objImage = Gfx::recolour(road->image, companyColour);
            }
            else
            {
                auto track = ObjectManager::get<TrackObject>(objIndex);
                objStringId = track->name;
                objImage = Gfx::recolour(track->image + TrackObj::ImageIds::kUiPreviewImage0, companyColour);
            }

            Dropdown::add(i, StringIds::menu_sprite_stringid_construction, { objImage, objStringId });

            if (objIndex == getGameState().defaultRoadObjectId)
            {
                highlightedItem = i;
            }
        }

        Dropdown::showBelow(&self, widgetIndex, _roadMenuObjects.size(), 25, (1 << 6));
        Dropdown::setHighlightedItem(highlightedItem);
    }

    // 0x0043A28C
    static void roadMenuDropdown([[maybe_unused]] Window& self, [[maybe_unused]] WidgetIndex_t widgetIndex, int16_t itemIndex)
    {
        if (itemIndex == -1)
        {
            itemIndex = Dropdown::getHighlightedItem();
        }

        if (itemIndex == -1)
        {
            return;
        }

        uint8_t objIndex = _roadMenuObjects[itemIndex];
        Construction::openWithFlags(objIndex);
    }

    // 0x0043A965
    static void portMenuMouseDown(Window& self, WidgetIndex_t widgetIndex)
    {
        uint8_t ddIndex = 0;
        auto interface = ObjectManager::get<InterfaceSkinObject>();
        if (getGameState().lastAirport != 0xFF)
        {
            Dropdown::add(ddIndex, StringIds::menu_sprite_stringid_construction, { interface->img + InterfaceSkin::ImageIds::toolbar_menu_airport, StringIds::menu_airport });
            Dropdown::setMenuOption(ddIndex, 0);
            ddIndex++;
        }

        if (getGameState().lastShipPort != 0xFF)
        {
            Dropdown::add(ddIndex, StringIds::menu_sprite_stringid_construction, { interface->img + InterfaceSkin::ImageIds::toolbar_menu_ship_port, StringIds::menu_ship_port });
            Dropdown::setMenuOption(ddIndex, 1);
            ddIndex++;
        }

        if (Ui::isMobileUi())
        {
            Dropdown::add(ddIndex, StringIds::menu_sprite_stringid_construction, { interface->img + InterfaceSkin::ImageIds::toolbar_menu_industries, StringIds::menu_industries });
            Dropdown::setMenuOption(ddIndex++, 2);
        }

        if (ddIndex == 0)
        {
            return;
        }

        Dropdown::showBelow(&self, widgetIndex, ddIndex, 25, (1 << 6));

        ddIndex = 0;
        if (_defaultPortObjectId != Dropdown::getMenuOption(0))
        {
            ddIndex++;
        }

        Dropdown::setHighlightedItem(ddIndex);
    }

    // 0x0043AA0A
    static void portMenuDropdown([[maybe_unused]] Window& self, [[maybe_unused]] WidgetIndex_t widgetIndex, int16_t itemIndex)
    {
        if (itemIndex == -1)
        {
            itemIndex = Dropdown::getHighlightedItem();
        }

        _defaultPortObjectId = Dropdown::getMenuOption(itemIndex);

        if (_defaultPortObjectId == 0)
        {
            Construction::openWithFlags(1U << 31);
        }
        else if (_defaultPortObjectId == 1)
        {
            Construction::openWithFlags(1U << 30);
        }
        else if (_defaultPortObjectId == 2 && Ui::isMobileUi())
        {
            auto* window = IndustryList::open();
            for (size_t i = 0; i < window->widgets.size(); ++i)
            {
                if (window->widgets[i].id == WidgetId{ "tab_new_industry" })
                {
                    window->callOnMouseUp(static_cast<WidgetIndex_t>(i), window->widgets[i].id);
                    break;
                }
            }
        }
    }

    struct VehicleTypeInterfaceParam
    {
        uint32_t image;
        uint32_t buildImage;
        StringId buildString;
        StringId numSingular;
        StringId numPlural;
    };

    // clang-format off
    static constexpr auto kVehicleTypeInterfaceParameters = Utility::buildLookupTable<VehicleType, VehicleTypeInterfaceParam>({
        { VehicleType::bus,      { InterfaceSkin::ImageIds::vehicle_buses_frame_0,      InterfaceSkin::ImageIds::build_vehicle_bus_frame_0,      StringIds::build_buses,    StringIds::num_buses_singular,     StringIds::num_buses_plural } },
        { VehicleType::aircraft, { InterfaceSkin::ImageIds::vehicle_aircraft_frame_0, InterfaceSkin::ImageIds::build_vehicle_aircraft_frame_0, StringIds::build_aircraft, StringIds::num_aircrafts_singular, StringIds::num_aircrafts_plural } },
        { VehicleType::ship,     { InterfaceSkin::ImageIds::vehicle_ships_frame_0,     InterfaceSkin::ImageIds::build_vehicle_ship_frame_0,     StringIds::build_ships,    StringIds::num_ships_singular,     StringIds::num_ships_plural } },
        { VehicleType::train,    { InterfaceSkin::ImageIds::vehicle_train_frame_0,    InterfaceSkin::ImageIds::build_vehicle_train_frame_0,    StringIds::build_trains,   StringIds::num_trains_singular,    StringIds::num_trains_plural } },
        { VehicleType::tram,     { InterfaceSkin::ImageIds::vehicle_trams_frame_0,     InterfaceSkin::ImageIds::build_vehicle_tram_frame_0,     StringIds::build_trams,    StringIds::num_trams_singular,     StringIds::num_trams_plural } },
        { VehicleType::truck,    { InterfaceSkin::ImageIds::vehicle_trucks_frame_0,    InterfaceSkin::ImageIds::build_vehicle_truck_frame_0,    StringIds::build_trucks,   StringIds::num_trucks_singular,    StringIds::num_trucks_plural } },
    });
    // clang-format on

    // 0x0043AD1F
    static void buildVehiclesMenuMouseDown(Window& self, WidgetIndex_t widgetIndex)
    {
        auto company = CompanyManager::get(CompanyManager::getControllingId());
        uint16_t availableVehicles = company->availableVehicles;

        auto companyColour = CompanyManager::getPlayerCompanyColour();
        auto interface = ObjectManager::get<InterfaceSkinObject>();

        uint8_t ddIndex = 0;
        for (uint8_t vehicleType = 0; vehicleType < vehicleTypeCount; vehicleType++)
        {
            if ((availableVehicles & (1 << vehicleType)) == 0)
            {
                continue;
            }

            auto& interface_param = kVehicleTypeInterfaceParameters.at(static_cast<VehicleType>(vehicleType));

            uint32_t vehicle_image = Gfx::recolour(interface_param.buildImage, companyColour);

            Dropdown::add(ddIndex, StringIds::menu_sprite_stringid, { interface->img + vehicle_image, interface_param.buildString });
            Dropdown::setMenuOption(ddIndex, vehicleType);

            ddIndex++;
        }

        Dropdown::showBelow(&self, widgetIndex, ddIndex, 25, (1 << 6));
        Dropdown::setHighlightedItem(enumValue(getGameState().defaultBuildVehicleType));
    }

    // 0x0043ADC7
    static void buildVehiclesMenuDropdown([[maybe_unused]] Window& self, [[maybe_unused]] WidgetIndex_t widgetIndex, int16_t itemIndex)
    {
        if (itemIndex == -1)
        {
            itemIndex = Dropdown::getHighlightedItem();
        }

        if (itemIndex == -1)
        {
            return;
        }

        itemIndex = Dropdown::getMenuOption(itemIndex);
        const auto vehicleType = static_cast<VehicleType>(itemIndex);
        getGameState().defaultBuildVehicleType = vehicleType;

        BuildVehicle::openByType(vehicleType);
    }

    // 0x0043ABCB
    static void vehiclesMenuMouseDown(Window& self, WidgetIndex_t widgetIndex)
    {
        auto player_company_id = CompanyManager::getControllingId();
        auto company = CompanyManager::get(player_company_id);
        uint16_t availableVehicles = company->availableVehicles;

        auto companyColour = CompanyManager::getPlayerCompanyColour();
        auto interface = ObjectManager::get<InterfaceSkinObject>();

        uint16_t vehicle_counts[vehicleTypeCount]{ 0 };
        for (auto* v : VehicleManager::VehicleList())
        {
            if (v->owner != player_company_id)
            {
                continue;
            }

            if (v->has38Flags(Vehicles::Flags38::isGhost))
            {
                continue;
            }

            vehicle_counts[static_cast<uint8_t>(v->vehicleType)]++;
        }

        uint8_t ddIndex = 0;
        for (uint16_t vehicleType = 0; vehicleType < vehicleTypeCount; vehicleType++)
        {
            if ((availableVehicles & (1 << vehicleType)) == 0)
            {
                continue;
            }

            auto& interfaceParam = kVehicleTypeInterfaceParameters.at(static_cast<VehicleType>(vehicleType));

            uint32_t vehicleImage = Gfx::recolour(interfaceParam.image, companyColour);
            uint16_t vehicle_count = vehicle_counts[vehicleType];

            // TODO: replace with locale-based plurals.
            StringId vehicleStringId;
            if (vehicle_count == 1)
            {
                vehicleStringId = interfaceParam.numSingular;
            }
            else
            {
                vehicleStringId = interfaceParam.numPlural;
            }

            Dropdown::add(ddIndex, StringIds::menu_sprite_stringid, { interface->img + vehicleImage, vehicleStringId, vehicle_count });
            Dropdown::setMenuOption(ddIndex, vehicleType);

            ddIndex++;
        }

        Dropdown::showBelow(&self, widgetIndex, ddIndex, 25, (1 << 6));
        Dropdown::setHighlightedItem(static_cast<uint8_t>(getGameState().lastVehicleType));
    }

    // 0x0043ACEF
    static void vehiclesMenuDropdown([[maybe_unused]] Window& self, [[maybe_unused]] WidgetIndex_t widgetIndex, int16_t itemIndex)
    {
        if (itemIndex == -1)
        {
            itemIndex = Dropdown::getHighlightedItem();
        }

        if (itemIndex == -1)
        {
            return;
        }

        auto vehicleType = VehicleType(Dropdown::getMenuOption(itemIndex));
        getGameState().lastVehicleType = vehicleType;

        VehicleList::open(CompanyManager::getControllingId(), vehicleType);
    }

    // 0x0043A4E9
    static void stationsMenuMouseDown(Window& self, WidgetIndex_t widgetIndex)
    {
        auto interface = ObjectManager::get<InterfaceSkinObject>();
        uint32_t sprite_base = interface->img;

        // Apply company colour.
        const auto companyColour = CompanyManager::getPlayerCompanyColour();
        sprite_base = Gfx::recolour(sprite_base, companyColour);

        Dropdown::add(0, StringIds::menu_sprite_stringid, { sprite_base + InterfaceSkin::ImageIds::all_stations, StringIds::all_stations });
        Dropdown::add(1, StringIds::menu_sprite_stringid, { sprite_base + InterfaceSkin::ImageIds::rail_stations, StringIds::rail_stations });
        Dropdown::add(2, StringIds::menu_sprite_stringid, { sprite_base + InterfaceSkin::ImageIds::road_stations, StringIds::road_stations });
        Dropdown::add(3, StringIds::menu_sprite_stringid, { sprite_base + InterfaceSkin::ImageIds::airports, StringIds::airports });
        Dropdown::add(4, StringIds::menu_sprite_stringid, { sprite_base + InterfaceSkin::ImageIds::ship_ports, StringIds::ship_ports });
        Dropdown::showBelow(&self, widgetIndex, 5, 25, (1 << 6));
        Dropdown::setHighlightedItem(0);
    }

    // 0x0043A596
    static void stationsMenuDropdown([[maybe_unused]] Window& self, [[maybe_unused]] WidgetIndex_t widgetIndex, int16_t itemIndex)
    {
        if (itemIndex == -1)
        {
            itemIndex = Dropdown::getHighlightedItem();
        }

        if (itemIndex > 4)
        {
            return;
        }

        StationList::open(CompanyManager::getControllingId(), itemIndex);
    }

    // 0x0043A8CE
    static void townsMenuMouseDown(Window& self, WidgetIndex_t widgetIndex)
    {
        auto interface = ObjectManager::get<InterfaceSkinObject>();
        Dropdown::add(0, StringIds::menu_sprite_stringid, { interface->img + InterfaceSkin::ImageIds::toolbar_menu_towns, StringIds::menu_towns });
        Dropdown::add(1, StringIds::menu_sprite_stringid, { interface->img + InterfaceSkin::ImageIds::toolbar_menu_industries, StringIds::menu_industries });
        Dropdown::showBelow(&self, widgetIndex, 2, 25, (1 << 6));
        Dropdown::setHighlightedItem(_defaultTownObjectId);
    }

    // 0x0043A932
    static void townsMenuDropdown([[maybe_unused]] Window& self, [[maybe_unused]] WidgetIndex_t widgetIndex, int16_t itemIndex)
    {
        if (itemIndex == -1)
        {
            itemIndex = Dropdown::getHighlightedItem();
        }

        if (itemIndex == 0)
        {
            TownList::open();
            _defaultTownObjectId = 0;
        }
        else if (itemIndex == 1)
        {
            IndustryList::open();
            _defaultTownObjectId = 1;
        }
    }

    // 0x0043A071
    static bool hasFloatingPanel()
    {
        for (size_t i = 0; i < WindowManager::count(); ++i)
        {
            const auto* window = WindowManager::get(i);
            if (!window->hasFlags(WindowFlags::stickToBack) && !window->hasFlags(WindowFlags::stickToFront))
            {
                return true;
            }
        }
        return false;
    }

    static void onMouseUp([[maybe_unused]] Window& self, WidgetIndex_t widgetIndex, [[maybe_unused]] const WidgetId id)
    {
        if (Ui::isMobileUi() && widgetIndex >= widx::mobile_settings)
        {
            WindowType page = WindowType::undefined;
            switch (widgetIndex)
            {
                case widx::mobile_settings: page = WindowType::options; break;
                case widx::mobile_companies:
                case widx::mobile_charts: page = WindowType::companyList; break;
                case widx::mobile_messages: page = WindowType::messages; break;
                case widx::mobile_map: page = WindowType::map; break;
                case widx::mobile_profile:
                case widx::mobile_balance:
                case widx::mobile_date:
                case widx::mobile_status: page = WindowType::company; break;
            }
            if (page != WindowType::undefined)
            {
                WindowManager::closeMobilePagesExcept(page);
                self.mobilePage = 0;
            }

            if (widgetIndex >= widx::mobile_terrain_clear && widgetIndex <= widx::mobile_terrain_trees)
            {
                if (auto* terrain = WindowManager::find(WindowType::terraform))
                {
                    const auto tab = static_cast<WidgetIndex_t>(4 + widgetIndex - widx::mobile_terrain_clear);
                    terrain->callOnMouseUp(tab, terrain->widgets[tab].id);
                    terrain = WindowManager::find(WindowType::terraform);
                    if (terrain)
                    {
                        terrain->x = 132;
                        terrain->y = 52;
                    }
                }
                return;
            }
            switch (widgetIndex)
            {
                case widx::mobile_airports:
                case widx::mobile_ports:
                    WindowManager::close(WindowType::industryList);
                    Construction::openWithFlags(widgetIndex == widx::mobile_airports ? 1U << 31 : 1U << 30);
                    break;
                case widx::mobile_industries:
                {
                    ToolManager::toolCancel();
                    WindowManager::close(WindowType::construction);
                    auto* industry = IndustryList::open();
                    for (size_t i = 0; i < industry->widgets.size(); ++i)
                    {
                        if (industry->widgets[i].id == WidgetId("tab_new_industry"))
                        {
                            industry->callOnMouseUp(static_cast<WidgetIndex_t>(i), industry->widgets[i].id);
                            break;
                        }
                    }
                    break;
                }
                case widx::mobile_settings: Options::open(); break;
                case widx::mobile_companies:
                    if (const auto* window = WindowManager::find(WindowType::companyList); window && window->currentTab == 0)
                    {
                        WindowManager::close(WindowType::companyList);
                    }
                    else
                    {
                        CompanyList::open();
                    }
                    break;
                case widx::mobile_messages:
                    if (WindowManager::find(WindowType::messages))
                    {
                        WindowManager::close(WindowType::messages);
                    }
                    else
                    {
                        MessageWindow::open();
                    }
                    break;
                case widx::mobile_map:
                    if (WindowManager::find(WindowType::map))
                    {
                        WindowManager::close(WindowType::map);
                    }
                    else
                    {
                        MapWindow::open();
                    }
                    break;
                case widx::mobile_rotate_left:
                    if (auto* main = WindowManager::getMainWindow())
                    {
                        main->viewportRotateLeft();
                    }
                    break;
                case widx::mobile_charts:
                    if (const auto* window = WindowManager::find(WindowType::companyList); window && window->currentTab != 0)
                    {
                        WindowManager::close(WindowType::companyList);
                    }
                    else
                    {
                        CompanyList::openPerformanceIndexes();
                    }
                    break;
                case widx::mobile_profile:
                    if (WindowManager::find(WindowType::company, enumValue(CompanyManager::getControllingId())))
                    {
                        WindowManager::close(WindowType::company, enumValue(CompanyManager::getControllingId()));
                    }
                    else
                    {
                        CompanyWindow::open(CompanyManager::getControllingId());
                    }
                    break;
                case widx::mobile_balance: CompanyWindow::openFinances(CompanyManager::getControllingId()); break;
                case widx::mobile_date: CompanyWindow::openChallenge(CompanyManager::getControllingId()); break;
                case widx::mobile_pause: GameCommands::doCommand(GameCommands::PauseGameArgs{}, GameCommands::Flags::apply); break;
                case widx::mobile_speed:
                {
                    const auto current = SceneManager::getGameSpeed();
                    const auto next = current == GameSpeed::Normal ? GameSpeed::FastForward : current == GameSpeed::FastForward ? GameSpeed::ExtraFastForward
                                                                                                                                : GameSpeed::Normal;
                    GameCommands::doCommand(GameCommands::SetGameSpeedArgs{ next }, GameCommands::Flags::apply);
                    break;
                }
                case widx::mobile_build:
                    if (const auto* terrain = WindowManager::find(WindowType::terraform); terrain && terrain->currentTab == 0 && ToolManager::isToolActive(WindowType::terraform))
                    {
                        Terraform::mobileAdjust(true);
                        break;
                    }
                    if (Ui::hasTouchBuildPreview())
                    {
                        Ui::requestTouchBuild();
                    }
                    else if (auto* construction = WindowManager::find(WindowType::construction))
                    {
                        if (construction->currentTab == 0 && !Input::hasFlag(Input::Flags::toolActive))
                        {
                            Construction::Construction::buildAtCurrentPos(*construction);
                        }
                    }
                    break;
                case widx::mobile_cancel:
                    if (WindowManager::find(WindowType::construction))
                    {
                        ToolManager::toolCancel();
                        WindowManager::close(WindowType::construction);
                    }
                    else if (!hasFloatingPanel() && SceneManager::isPaused())
                    {
                        GameCommands::doCommand(GameCommands::PauseGameArgs{}, GameCommands::Flags::apply);
                    }
                    else
                    {
                        WindowManager::closeTopmost();
                    }
                    break;
                case widx::mobile_status: CompanyWindow::open(CompanyManager::getControllingId()); break;
                case widx::mobile_remove:
                    if (auto* window = WindowManager::find(WindowType::construction); window && window->currentTab == 2)
                    {
                        Construction::Signal::removeAtPreview();
                        break;
                    }
                    if (auto* window = WindowManager::find(WindowType::construction); window && window->currentTab <= 1)
                    {
                        Construction::Construction::removeAtCurrentPos(*window);
                    }
                    break;
                case widx::mobile_raise: Terraform::mobileAdjust(true); break;
                case widx::mobile_lower: Terraform::mobileAdjust(false); break;
                case widx::mobile_area_less: Terraform::mobileResizeArea(-1); break;
                case widx::mobile_area_more: Terraform::mobileResizeArea(1); break;
                case widx::mobile_corner_top: Terraform::mobileSetCorner(0); break;
                case widx::mobile_corner_right: Terraform::mobileSetCorner(1); break;
                case widx::mobile_corner_bottom: Terraform::mobileSetCorner(2); break;
                case widx::mobile_corner_left: Terraform::mobileSetCorner(3); break;
                case widx::mobile_corner_all: Terraform::mobileSetCorner(-1); break;
            }
            return;
        }
    }

    static void onMouseDown(Window& self, WidgetIndex_t widgetIndex, const WidgetId id)
    {
        if (Ui::isMobileUi())
        {
            const bool dock = widgetIndex == widx::build_vehicles_menu || widgetIndex == widx::road_menu
                || widgetIndex == widx::railroad_menu || widgetIndex == widx::port_menu || widgetIndex == widx::terraform_menu;
            if (dock)
            {
                const auto* construction = WindowManager::find(WindowType::construction);
                const auto& state = Construction::getConstructionState();
                const bool road = construction && (state.byte_1136063 & 0xC0) == 0 && (state.trackType & 0x80) != 0;
                const bool rail = construction && (state.byte_1136063 & 0xC0) == 0 && (state.trackType & 0x80) == 0;
                const bool same = widgetIndex == widx::build_vehicles_menu ? WindowManager::find(WindowType::buildVehicle) != nullptr
                    : widgetIndex == widx::road_menu                       ? road
                    : widgetIndex == widx::railroad_menu                   ? rail
                    : widgetIndex == widx::terraform_menu                  ? WindowManager::find(WindowType::terraform) != nullptr
                                                                           : self.mobilePage == 1 || (construction && (state.byte_1136063 & 0xC0) != 0)
                        || (WindowManager::find(WindowType::industryList) && WindowManager::find(WindowType::industryList)->currentTab == 1);
                ToolManager::toolCancel();
                WindowManager::closeMobilePagesExcept(WindowType::undefined);
                self.mobilePage = 0;
                if (same)
                {
                    return;
                }
            }
            if (widgetIndex == widx::port_menu)
            {
                self.mobilePage ^= 1;
                ToolManager::toolCancel();
                WindowManager::close(WindowType::construction);
                WindowManager::close(WindowType::terraform);
                if (const auto* industry = WindowManager::find(WindowType::industryList); industry && industry->currentTab == 1)
                {
                    WindowManager::close(WindowType::industryList);
                }
                return;
            }
            if (widgetIndex == widx::road_menu || widgetIndex == widx::railroad_menu || widgetIndex == widx::terraform_menu)
            {
                self.mobilePage = 0;
                if (widgetIndex != widx::terraform_menu)
                {
                    WindowManager::close(WindowType::terraform);
                }
                if (const auto* industry = WindowManager::find(WindowType::industryList); industry && industry->currentTab == 1)
                {
                    WindowManager::close(WindowType::industryList);
                }
                if (widgetIndex == widx::terraform_menu)
                {
                    WindowManager::close(WindowType::construction);
                }
                if (widgetIndex == widx::road_menu || widgetIndex == widx::railroad_menu)
                {
                    if (auto* toolbar = WindowManager::find(WindowType::topToolbar))
                    {
                        if (widgetIndex == widx::road_menu)
                        {
                            Construction::openWithFlags(getGameState().defaultRoadObjectId);
                        }
                        else
                        {
                            const auto tracks = companyGetAvailableRailTracks(CompanyManager::getControllingId());
                            auto choice = std::find_if(tracks.begin(), tracks.end(), [](auto id) { return (id & 0x80) == 0; });
                            for (auto it = tracks.begin(); it != tracks.end(); ++it)
                            {
                                if ((*it & 0x80) == 0 && ObjectManager::getHeader({ ObjectType::track, *it }).getName() == "TRACKST ")
                                {
                                    choice = it;
                                    break;
                                }
                            }
                            if (choice != tracks.end())
                            {
                                Construction::openWithFlags(*choice);
                            }
                        }
                    }
                    return;
                }
            }
            switch (widgetIndex)
            {
                case widx::vehicles_menu:
                    WindowManager::closeMobilePagesExcept(WindowType::vehicleList);
                    self.mobilePage = 0;
                    if (WindowManager::find(WindowType::vehicleList))
                    {
                        WindowManager::close(WindowType::vehicleList);
                    }
                    else
                    {
                        VehicleList::open(CompanyManager::getControllingId(), getGameState().lastVehicleType);
                    }
                    return;
                case widx::stations_menu:
                    WindowManager::closeMobilePagesExcept(WindowType::stationList);
                    self.mobilePage = 0;
                    if (WindowManager::find(WindowType::stationList))
                    {
                        WindowManager::close(WindowType::stationList);
                    }
                    else
                    {
                        StationList::open(CompanyManager::getControllingId(), 0);
                    }
                    return;
                case widx::build_vehicles_menu: BuildVehicle::openByType(getGameState().defaultBuildVehicleType); return;
                case widx::terraform_menu:
                    if (WindowManager::find(WindowType::terraform))
                    {
                        ToolManager::toolCancel();
                        WindowManager::close(WindowType::terraform);
                        return;
                    }
                    Terraform::openClearArea();
                    if (auto* terrain = WindowManager::find(WindowType::terraform))
                    {
                        terrain->x = 132;
                        terrain->y = 52;
                    }
                    return;
                case widx::rotate_menu:
                    if (auto* main = WindowManager::getMainWindow())
                    {
                        main->viewportRotateRight();
                    }
                    return;
            }
        }
        if (widgetIndex >= widx::mobile_settings)
        {
            return;
        }
        switch (id)
        {
            case Widx::kLoadsaveMenu:
                loadsaveMenuMouseDown(self, widgetIndex);
                break;

            case Widx::kAudioMenu:
                audioMenuMouseDown(self, widgetIndex);
                break;

            case Widx::kCheatsMenu:
                cheatsMenuMouseDown(self, widgetIndex);
                break;

            case Widx::kMapGenerationMenu:
                mapGenerationMenuMouseDown(self, widgetIndex);
                break;

            case Widx::kZoomMenu:
                zoomMenuMouseDown(self, widgetIndex);
                break;

            case Widx::kRotateMenu:
                rotateMenuMouseDown(self, widgetIndex);
                break;

            case Widx::kViewMenu:
                viewMenuMouseDown(self, widgetIndex);
                break;

            case Widx::kTerraformMenu:
                terraformMenuMouseDown(self, widgetIndex);
                break;

            case Widx::kRoadMenu:
                roadMenuMouseDown(self, widgetIndex);
                break;

            case Widx::kRailroadMenu:
                railroadMenuMouseDown(self, widgetIndex);
                break;

            case Widx::kPortMenu:
                portMenuMouseDown(self, widgetIndex);
                break;

            case Widx::kBuildVehiclesMenu:
                buildVehiclesMenuMouseDown(self, widgetIndex);
                break;

            case Widx::kVehiclesMenu:
                vehiclesMenuMouseDown(self, widgetIndex);
                break;

            case Widx::kStationsMenu:
                stationsMenuMouseDown(self, widgetIndex);
                break;

            case Widx::kTownsMenu:
                townsMenuMouseDown(self, widgetIndex);
                break;
        }
    }

    static void onMouseHover(Window& self, WidgetIndex_t widgetIndex, const WidgetId id)
    {
        if (Ui::isMobileUi())
        {
            return;
        }
        if (Config::get().toolbarAutoMenu)
        {
            onMouseDown(self, widgetIndex, id);
        }
    }

    static void onDropdown(Window& self, WidgetIndex_t widgetIndex, const WidgetId id, int16_t itemIndex)
    {
        switch (id)
        {
            case Widx::kLoadsaveMenu:
                loadsaveMenuDropdown(self, widgetIndex, itemIndex);
                break;

            case Widx::kAudioMenu:
                audioMenuDropdown(self, widgetIndex, itemIndex);
                break;

            case Widx::kCheatsMenu:
                cheatsMenuDropdown(self, widgetIndex, itemIndex);
                break;

            case Widx::kMapGenerationMenu:
                mapGenerationMenuDropdown(self, widgetIndex, itemIndex);
                break;

            case Widx::kZoomMenu:
                zoomMenuDropdown(self, widgetIndex, itemIndex);
                break;

            case Widx::kRotateMenu:
                rotateMenuDropdown(self, widgetIndex, itemIndex);
                break;

            case Widx::kViewMenu:
                viewMenuDropdown(self, widgetIndex, itemIndex);
                break;

            case Widx::kTerraformMenu:
                terraformMenuDropdown(self, widgetIndex, itemIndex);
                break;

            case Widx::kRailroadMenu:
                railroadMenuDropdown(self, widgetIndex, itemIndex);
                break;

            case Widx::kRoadMenu:
                roadMenuDropdown(self, widgetIndex, itemIndex);
                break;

            case Widx::kPortMenu:
                portMenuDropdown(self, widgetIndex, itemIndex);
                break;

            case Widx::kBuildVehiclesMenu:
                buildVehiclesMenuDropdown(self, widgetIndex, itemIndex);
                break;

            case Widx::kVehiclesMenu:
                vehiclesMenuDropdown(self, widgetIndex, itemIndex);
                break;

            case Widx::kStationsMenu:
                stationsMenuDropdown(self, widgetIndex, itemIndex);
                break;

            case Widx::kTownsMenu:
                townsMenuDropdown(self, widgetIndex, itemIndex);
                break;
        }
    }

    // 0x00439DE4
    static void drawTabs(Window& self, Gfx::DrawingContext& drawingCtx)
    {
        const auto companyColour = CompanyManager::getPlayerCompanyColour();

        if (!self.widgets[widx::railroad_menu].hidden)
        {
            uint32_t x = self.widgets[widx::railroad_menu].left;
            uint32_t y = self.widgets[widx::railroad_menu].top;
            uint32_t fg_image = 0;

            // Figure out what icon to show on the button face.
            uint8_t ebx = getGameState().defaultRailroadObjectId;
            if ((ebx & (1 << 7)) != 0)
            {
                ebx = ebx & ~(1 << 7);
                auto obj = ObjectManager::get<RoadObject>(ebx);
                fg_image = Gfx::recolour(obj->image, companyColour);
            }
            else
            {
                auto obj = ObjectManager::get<TrackObject>(ebx);
                fg_image = Gfx::recolour(obj->image + TrackObj::ImageIds::kUiPreviewImage0, companyColour);
            }

            auto interface = ObjectManager::get<InterfaceSkinObject>();
            uint32_t bg_image = Gfx::recolour(interface->img + InterfaceSkin::ImageIds::toolbar_empty_transparent, self.getColour(WindowColour::tertiary).c());

            y--;
            if (Input::isDropdownActive(Ui::WindowType::topToolbar, self.number, widx::railroad_menu))
            {
                y++;
                bg_image++;
            }

            drawingCtx.drawImage(ZoomLevel::full, x, y, fg_image);

            y = self.widgets[widx::railroad_menu].top;
            drawingCtx.drawImage(ZoomLevel::full, x, y, bg_image);
        }

        if (!self.widgets[widx::vehicles_menu].hidden)
        {
            uint32_t x = self.widgets[widx::vehicles_menu].left;
            uint32_t y = self.widgets[widx::vehicles_menu].top;

            static constexpr uint32_t button_face_image_ids[] = {
                InterfaceSkin::ImageIds::vehicle_train_frame_0,
                InterfaceSkin::ImageIds::vehicle_buses_frame_0,
                InterfaceSkin::ImageIds::vehicle_trucks_frame_0,
                InterfaceSkin::ImageIds::vehicle_trams_frame_0,
                InterfaceSkin::ImageIds::vehicle_aircraft_frame_0,
                InterfaceSkin::ImageIds::vehicle_ships_frame_0,
            };

            auto interface = ObjectManager::get<InterfaceSkinObject>();
            uint32_t fg_image = Gfx::recolour(interface->img + button_face_image_ids[static_cast<uint8_t>(getGameState().lastVehicleType)], companyColour);
            uint32_t bg_image = Gfx::recolour(interface->img + InterfaceSkin::ImageIds::toolbar_empty_transparent, self.getColour(WindowColour::quaternary).c());

            y--;
            if (Input::isDropdownActive(Ui::WindowType::topToolbar, self.number, widx::vehicles_menu))
            {
                y++;
                bg_image++;
            }

            drawingCtx.drawImage(ZoomLevel::full, x, y, fg_image);

            y = self.widgets[widx::vehicles_menu].top;
            drawingCtx.drawImage(ZoomLevel::full, x, y, bg_image);
        }

        if (!self.widgets[widx::build_vehicles_menu].hidden)
        {
            uint32_t x = self.widgets[widx::build_vehicles_menu].left;
            uint32_t y = self.widgets[widx::build_vehicles_menu].top;

            static constexpr uint32_t kBuildVehicleImages[] = {
                InterfaceSkin::ImageIds::toolbar_build_vehicle_train,
                InterfaceSkin::ImageIds::toolbar_build_vehicle_bus,
                InterfaceSkin::ImageIds::toolbar_build_vehicle_truck,
                InterfaceSkin::ImageIds::toolbar_build_vehicle_tram,
                InterfaceSkin::ImageIds::toolbar_build_vehicle_airplane,
                InterfaceSkin::ImageIds::toolbar_build_vehicle_boat,
            };

            // Figure out what icon to show on the button face.
            auto interface = ObjectManager::get<InterfaceSkinObject>();
            uint32_t fg_image = Gfx::recolour(interface->img + kBuildVehicleImages[enumValue(getGameState().defaultBuildVehicleType)], companyColour);

            if (Input::isDropdownActive(Ui::WindowType::topToolbar, self.number, widx::build_vehicles_menu))
            {
                fg_image++;
            }

            drawingCtx.drawImage(ZoomLevel::full, x, y, fg_image);
        }
    }

    static void drawMobileHud(Window& self, Gfx::DrawingContext& ctx)
    {
        auto tr = Gfx::TextRenderer(ctx);
        tr.setCurrentFont(Gfx::Font::large);
        const auto* skin = ObjectManager::get<InterfaceSkinObject>();
        const auto* company = CompanyManager::get(CompanyManager::getControllingId());
        const auto companyColour = CompanyManager::getPlayerCompanyColour();
        const auto* constructionPanel = WindowManager::find(WindowType::construction);
        const auto* terrainPanel = WindowManager::find(WindowType::terraform);
        const auto* companiesPanel = WindowManager::find(WindowType::companyList);
        const auto* industryPanel = WindowManager::find(WindowType::industryList);
        int category = -1;
        if (constructionPanel)
        {
            const auto& state = Construction::getConstructionState();
            category = (state.byte_1136063 & 0xC0) != 0 ? widx::port_menu : (state.trackType & 0x80) != 0 ? widx::road_menu
                                                                                                          : widx::railroad_menu;
        }
        if (terrainPanel)
        {
            category = widx::terraform_menu;
        }
        if (industryPanel && industryPanel->currentTab == 1 || self.mobilePage == 1)
        {
            category = widx::port_menu;
        }
        if (WindowManager::find(WindowType::buildVehicle))
        {
            category = widx::build_vehicles_menu;
        }
        auto icon = [&](int index, uint32_t image) {
            const auto& widget = self.widgets[index];
            if (widget.hidden)
            {
                return;
            }
            MobileTheme::sprite(ctx, { widget.midX(), widget.midY() }, image, widget.width() - 6, widget.height() - 6, index == widx::cheats_menu || index == widx::stations_menu || index == widx::port_menu || index == widx::terraform_menu || index == widx::mobile_terrain_land);
        };
        for (size_t i = 0; i < self.widgets.size(); ++i)
        {
            const auto& widget = self.widgets[i];
            if (widget.hidden)
            {
                continue;
            }
            const bool disabled = (self.disabledWidgets & (1ULL << i)) != 0;
            auto colour = disabled ? Colour::grey : i == widx::mobile_build ? Colour::darkYellow
                                                                            : Colour::grey;
            if (i == widx::mobile_status || i == widx::mobile_balance || i == widx::mobile_date)
            {
                colour = Colour::black;
            }
            if (i == widx::mobile_status || i == widx::mobile_balance || i == widx::mobile_date)
            {
                ctx.fillRectInset(widget.left, widget.top, widget.right, widget.bottom, colour, Gfx::RectInsetFlags::none);
            }
            else
            {
                const bool selected = static_cast<int>(i) == category
                    || i == widx::vehicles_menu && WindowManager::find(WindowType::vehicleList)
                    || i == widx::stations_menu && WindowManager::find(WindowType::stationList)
                    || i == widx::mobile_messages && WindowManager::find(WindowType::messages)
                    || i == widx::mobile_companies && companiesPanel && companiesPanel->currentTab == 0
                    || i == widx::mobile_charts && companiesPanel && companiesPanel->currentTab != 0
                    || terrainPanel && i >= widx::mobile_terrain_clear && i <= widx::mobile_terrain_trees && i - widx::mobile_terrain_clear == terrainPanel->currentTab;
                MobileTheme::button(ctx, widget, selected, disabled);
            }
        }
        if (category >= 0)
        {
            const auto label = category == widx::railroad_menu ? StringIds::mobile_track_building : category == widx::road_menu ? StringIds::mobile_road_building
                : category == widx::terraform_menu                                                                              ? StringIds::mobile_terraform_title
                : category == widx::port_menu                                                                                   ? StringIds::mobile_construction_title
                                                                                                                                : StringIds::mobile_purchase_title;
            MobileTheme::panel(ctx, 32, self.height - 100, 268, 36, label);
        }

        const auto& profile = self.widgets[widx::mobile_profile];
        const auto* competitor = ObjectManager::get<CompetitorObject>(company->competitorId);
        MobileTheme::sprite(ctx, { profile.midX(), profile.midY() }, Gfx::recolour(competitor->images[enumValue(company->ownerEmotion)] + 1, companyColour));

        const auto& status = self.widgets[widx::mobile_status];
        const int nameWidth = status.width() * 44 / 100;
        const int performanceWidth = status.width() * 22 / 100;
        FormatArguments name{};
        name.push(company->name);
        MobileTheme::hudText(ctx, { status.left + 5, 12 }, nameWidth - 8, company->name);
        auto performanceString = StringIds::player_info_performance;
        if ((company->challengeFlags & CompanyFlags::increasedPerformance) != CompanyFlags::none)
        {
            MobileTheme::sprite(ctx, { status.left + nameWidth + performanceWidth - 12, 22 }, ImageIds::inline_green_up_arrow, 18, 18);
        }
        else if ((company->challengeFlags & CompanyFlags::decreasedPerformance) != CompanyFlags::none)
        {
            MobileTheme::sprite(ctx, { status.left + nameWidth + performanceWidth - 12, 22 }, ImageIds::inline_red_down_arrow, 18, 18);
        }
        FormatArguments performance{};
        performance.push(company->performanceIndex);
        MobileTheme::hudText(ctx, { status.left + nameWidth, 12 }, performanceWidth, performanceString, performance, Colour::yellow);
        const auto rating = getCorporateRatingAsStringId(static_cast<CorporateRating>(std::clamp<int>(company->performanceIndex / 100, 0, 9)));
        MobileTheme::hudText(ctx, { status.left + nameWidth + performanceWidth, 12 }, status.width() - nameWidth - performanceWidth - 5, rating);

        const auto& balance = self.widgets[widx::mobile_balance];
        FormatArguments cash{};
        cash.push(company->cash.var_00);
        cash.push(company->cash.var_04);
        MobileTheme::hudText(ctx, { balance.left + 6, 12 }, balance.width() - 12, StringIds::player_info_company_value, cash, Colour::yellow);
        const auto& dateWidget = self.widgets[widx::mobile_date];
        FormatArguments date{};
        const auto today = getCurrentDate();
        date.push<uint16_t>(today.day);
        date.push<StringId>(StringIds::month_short_january + enumValue(today.month));
        date.push<uint16_t>(today.year);
        MobileTheme::hudText(ctx, { dateWidget.left + 6, 12 }, dateWidget.width() - 12, StringIds::mobile_short_date, date);
        icon(widx::mobile_pause, SceneManager::isPaused() ? ImageIds::speed_normal : ImageIds::speed_pause);
        const char* speeds[] = { "1x", "2x", "3x" };
        auto* speedText = StringManager::getBufferString(StringIds::buffer_2039);
        std::strcpy(speedText, speeds[std::clamp<int>(static_cast<int>(SceneManager::getGameSpeed()), 0, 2)]);
        const auto& speed = self.widgets[widx::mobile_speed];
        tr.drawStringCentred({ speed.midX(), 16 }, Colour::yellow, StringIds::buffer_2039);

        icon(widx::cheats_menu, skin->img + InterfaceSkin::ImageIds::toolbar_cogwheels);
        icon(widx::mobile_airports, skin->img + InterfaceSkin::ImageIds::toolbar_menu_airport);
        icon(widx::mobile_ports, skin->img + InterfaceSkin::ImageIds::toolbar_menu_ship_port);
        icon(widx::mobile_industries, skin->img + InterfaceSkin::ImageIds::toolbar_menu_industries);
        icon(widx::mobile_map, ImageIds::tab_globe_0 + WindowManager::getCurrentRotation() * 8);
        icon(widx::mobile_rotate_left, skin->img + InterfaceSkin::ImageIds::toolbar_menu_rotate_anti_clockwise);
        icon(widx::rotate_menu, skin->img + InterfaceSkin::ImageIds::toolbar_menu_rotate_clockwise);
        icon(widx::vehicles_menu, Gfx::recolour(skin->img + InterfaceSkin::ImageIds::vehicle_trucks_frame_0, companyColour));
        icon(widx::stations_menu, skin->img + InterfaceSkin::ImageIds::toolbar_stations);
        icon(widx::mobile_companies, skin->img + InterfaceSkin::ImageIds::tab_companies);
        icon(widx::mobile_messages, skin->img + InterfaceSkin::ImageIds::tab_messages);
        const auto& charts = self.widgets[widx::mobile_charts];
        const int chartX = charts.midX() - 20, chartY = charts.midY() - 15;
        ctx.drawLine({ chartX, chartY }, { chartX, chartY + 30 }, Colours::getShade(Colour::black, 7));
        ctx.drawLine({ chartX, chartY + 30 }, { chartX + 40, chartY + 30 }, Colours::getShade(Colour::black, 7));
        ctx.drawLine({ chartX, chartY + 25 }, { chartX + 18, chartY + 5 }, Colours::getShade(Colour::green, 7));
        ctx.drawLine({ chartX + 18, chartY + 5 }, { chartX + 40, chartY + 12 }, Colours::getShade(Colour::green, 7));
        ctx.drawLine({ chartX, chartY + 10 }, { chartX + 18, chartY + 22 }, Colours::getShade(Colour::red, 7));
        ctx.drawLine({ chartX + 18, chartY + 22 }, { chartX + 40, chartY + 2 }, Colours::getShade(Colour::red, 7));
        icon(widx::build_vehicles_menu, Gfx::recolour(skin->img + InterfaceSkin::ImageIds::toolbar_build_vehicle_truck, companyColour));
        icon(widx::port_menu, skin->img + InterfaceSkin::ImageIds::toolbar_industries);
        icon(widx::terraform_menu, skin->img + InterfaceSkin::ImageIds::toolbar_terraform);
        if (WindowManager::find(WindowType::terraform))
        {
            icon(widx::mobile_terrain_clear, skin->img + InterfaceSkin::ImageIds::toolbar_menu_bulldozer);
            icon(widx::mobile_terrain_land, skin->img + InterfaceSkin::ImageIds::toolbar_terraform);
            const auto* water = ObjectManager::get<WaterObject>();
            icon(widx::mobile_terrain_water, water->image + Water::ImageIds::kToolbarTerraformWater);
            icon(widx::mobile_terrain_trees, skin->img + InterfaceSkin::ImageIds::toolbar_menu_plant_trees);
        }
        const auto trackIcon = [&](int widgetIndex, uint8_t object) {
            if (self.widgets[widgetIndex].hidden || object == 0xFF)
            {
                return;
            }
            if (object & 0x80)
            {
                const auto* obj = ObjectManager::get<RoadObject>(object & 0x7F);
                if (obj)
                {
                    icon(widgetIndex, Gfx::recolour(obj->image, companyColour));
                }
            }
            else
            {
                const auto* obj = ObjectManager::get<TrackObject>(object);
                if (obj)
                {
                    icon(widgetIndex, Gfx::recolour(obj->image + TrackObj::ImageIds::kUiPreviewImage0, companyColour));
                }
            }
        };
        trackIcon(widx::road_menu, getGameState().defaultRoadObjectId);
        trackIcon(widx::railroad_menu, getGameState().defaultRailroadObjectId);
        for (const auto index : { widx::mobile_settings, widx::loadsave_menu, widx::audio_menu, widx::view_menu, widx::mobile_cancel, widx::mobile_build })
        {
            const auto& widget = self.widgets[index];
            if (widget.hidden)
            {
                continue;
            }
            if (index == widx::mobile_build)
            {
                continue;
            }
            const auto label = index == widx::mobile_settings ? StringIds::mobile_settings : index == widx::loadsave_menu ? StringIds::mobile_menu
                : index == widx::audio_menu                                                                               ? StringIds::mobile_audio
                : index == widx::view_menu                                                                                ? StringIds::mobile_view
                : index == widx::mobile_build                                                                             ? StringIds::mobile_build
                                                                                                                          : StringIds::label_button_cancel;
            tr.drawStringCentredClipped({ widget.midX(), widget.midY() - 5 }, widget.width() - 4, Colour::white, label);
        }
        for (const auto index : { widx::mobile_build, widx::mobile_remove, widx::mobile_raise, widx::mobile_lower, widx::mobile_area_less, widx::mobile_area_more, widx::mobile_corner_top, widx::mobile_corner_right, widx::mobile_corner_bottom, widx::mobile_corner_left, widx::mobile_corner_all })
        {
            const auto& widget = self.widgets[index];
            if (widget.hidden)
            {
                continue;
            }
            if (index >= widx::mobile_corner_top && index <= widx::mobile_corner_all)
            {
                const int corner = index == widx::mobile_corner_all ? -1 : index - widx::mobile_corner_top;
                MobileTheme::diamond(ctx, { widget.midX(), widget.midY() }, 20, Colour::grey);
                MobileTheme::diamond(ctx, { widget.midX(), widget.midY() }, 13, Terraform::mobileCorner() == corner ? Colour::white : Colour::yellow);
                continue;
            }
            if (index == widx::mobile_build)
            {
                if (const auto* tool = ToolManager::toolGetActiveWindow(); tool && tool->type == WindowType::vehicle && tool->currentTab != 4)
                {
                    if (const auto* head = EntityManager::get<Vehicles::VehicleHead>(EntityId(tool->number)))
                    {
                        constexpr uint32_t icons[] = { InterfaceSkin::ImageIds::vehicle_train_frame_0, InterfaceSkin::ImageIds::vehicle_buses_frame_0, InterfaceSkin::ImageIds::vehicle_trucks_frame_0, InterfaceSkin::ImageIds::vehicle_trams_frame_0, InterfaceSkin::ImageIds::vehicle_aircraft_frame_0, InterfaceSkin::ImageIds::vehicle_ships_frame_0 };
                        MobileTheme::sprite(ctx, { widget.midX(), widget.midY() }, skin->img + icons[enumValue(head->vehicleType)], 48, 48);
                        continue;
                    }
                }
            }
            if (index == widx::mobile_raise || index == widx::mobile_lower)
            {
                MobileTheme::verticalArrow(ctx, { widget.midX(), widget.midY() }, index == widx::mobile_raise, Colour::yellow);
                continue;
            }
            MobileTheme::plusMinus(ctx, { widget.midX(), widget.midY() }, index == widx::mobile_build || index == widx::mobile_area_more, !self.isDisabled(index));
        }
        if (const auto* terrain = WindowManager::find(WindowType::terraform); terrain && terrain->currentTab <= 2)
        {
            FormatArguments size{};
            size.push<uint16_t>(Terraform::mobileAreaSize());
            MobileTheme::hudText(ctx, { self.width - 142, self.height - (terrain->currentTab == 1 ? 236 : 172) }, 60, StringIds::uint16_raw, size, Colour::yellow);
        }
        if (const auto* construction = WindowManager::find(WindowType::construction))
        {
            if (construction->currentTab == 2)
            {
                if (const auto signal = Construction::Signal::selectedSignalName())
                {
                    FormatArguments selected{};
                    selected.push(*signal);
                    MobileTheme::hudText(ctx, { self.width - 360, self.height - 176 }, 348, StringIds::touch_selected_signal, selected, Colour::yellow);
                }
            }
            const auto& state = Construction::getConstructionState();
            const auto cost = construction->currentTab == 1 ? state.stationCost : construction->currentTab == 2 ? state.signalCost
                : construction->currentTab == 3                                                                 ? state.modCost
                                                                                                                : state.trackCost;

            if (cost != GameCommands::kFailure)
            {
                FormatArguments args{};
                args.push(cost);
                if (construction->currentTab == 0)
                {
                    MobileTheme::hudText(ctx, { self.width - 180, self.height - 172 }, 84, StringIds::company_current_loan_value, args, Colour::yellow);
                }
            }
        }
    }

    // 0x00439DE4
    static void draw(Window& self, Gfx::DrawingContext& drawingCtx)
    {
        if (Ui::isMobileUi() && SceneManager::isPlayMode())
        {
            drawMobileHud(self, drawingCtx);
            return;
        }
        // Draw widgets.
        self.draw(drawingCtx);

        drawTabs(self, drawingCtx);

        const auto companyColour = CompanyManager::getPlayerCompanyColour();
        const auto defaultRoadObjectId = getGameState().defaultRoadObjectId;

        if (!self.widgets[widx::road_menu].hidden && defaultRoadObjectId != 0xFF)
        {
            uint32_t x = self.widgets[widx::road_menu].left;
            uint32_t y = self.widgets[widx::road_menu].top;
            uint32_t fgImage = 0;

            // Figure out what icon to show on the button face.
            bool isRoad = defaultRoadObjectId & (1 << 7);
            if (isRoad)
            {
                auto obj = ObjectManager::get<RoadObject>(defaultRoadObjectId & ~(1 << 7));
                fgImage = Gfx::recolour(obj->image, companyColour);
            }
            else
            {
                auto obj = ObjectManager::get<TrackObject>(defaultRoadObjectId);
                fgImage = Gfx::recolour(obj->image + TrackObj::ImageIds::kUiPreviewImage0, companyColour);
            }

            y--;
            auto interface = ObjectManager::get<InterfaceSkinObject>();
            uint32_t bgImage = Gfx::recolour(interface->img + InterfaceSkin::ImageIds::toolbar_empty_transparent, self.getColour(WindowColour::tertiary).c());

            if (Input::isDropdownActive(Ui::WindowType::topToolbar, self.number, widx::road_menu))
            {
                y++;
                bgImage++;
            }

            drawingCtx.drawImage(ZoomLevel::full, x, y, fgImage);

            y = self.widgets[widx::road_menu].top;
            drawingCtx.drawImage(ZoomLevel::full, x, y, bgImage);
        }
    }

    static void onTick([[maybe_unused]] Window& self)
    {
        _zoomTicks++;
        if (Ui::isMobileUi())
        {
            // The mobile toolbar spans the screen. Only its visible controls
            // change on a tick; invalidating the whole window repaints the map.
            for (size_t i = 0; i < self.widgets.size(); ++i)
            {
                if (!self.widgets[i].hidden)
                {
                    WindowManager::invalidateWidget(self.type, self.number, static_cast<WidgetIndex_t>(i));
                }
            }
        }
    }

    // 0x0043A17E
    static void onResize(Window& self)
    {
        auto main = WindowManager::getMainWindow();
        if (main == nullptr)
        {
            self.setDisabledWidgetsAndInvalidate(widx::zoom_menu | widx::rotate_menu);
        }
        else
        {
            self.setDisabledWidgetsAndInvalidate(0);
        }
    }

    [[nodiscard]] static uint32_t leftAlignButtons(Window& self, uint32_t x, const std::initializer_list<uint32_t> widxs)
    {
        for (const auto& widx : widxs)
        {
            auto& widget = self.widgets[widx];
            if (widget.hidden)
            {
                continue;
            }

            widget.left = x;
            widget.right = x + 29;
            x += 30;
        }
        return x;
    }

    [[nodiscard]] static uint32_t rightAlignButtons(Window& self, uint32_t x, const std::initializer_list<uint32_t> widxs)
    {
        for (const auto& widx : widxs)
        {
            auto& widget = self.widgets[widx];
            if (widget.hidden)
            {
                continue;
            }

            widget.right = x;
            widget.left = x - 29;
            x -= 30;
        }
        return x;
    }

    static void centreToolbar(Window& self)
    {
        auto numVisibleWidgets = 0;
        for (auto& widget : self.widgets)
        {
            if (!widget.hidden)
            {
                numVisibleWidgets++;
            }
        }

        auto totalWidth = numVisibleWidgets * 30 + (3 * 11);

        // Left-hand side
        int32_t x = std::max(0, (Ui::width() - totalWidth) / 2);
        if (self.x != x)
        {
            self.invalidate();
            self.x = x;
            self.width = totalWidth;
            self.invalidate();
        }

        x = 0;
        x = leftAlignButtons(self, x, { widx::loadsave_menu, widx::audio_menu, widx::cheats_menu, widx::map_generation_menu });
        x += 11;
        x = leftAlignButtons(self, x, { widx::zoom_menu, widx::rotate_menu, widx::view_menu });

        // Right-hand side
        x += 11;
        x = leftAlignButtons(self, x, { widx::terraform_menu, widx::railroad_menu, widx::road_menu, widx::port_menu, widx::build_vehicles_menu });
        x += 11;
        x = leftAlignButtons(self, x, { widx::vehicles_menu, widx::stations_menu, widx::towns_menu });
    }

    static void justifyToolbar(Window& self)
    {
        // Left-hand side
        int32_t x = 0;
        if (self.x != x)
        {
            self.invalidate();
            self.width = Ui::width();
            self.x = x;
            self.invalidate();
        }

        x = leftAlignButtons(self, x, { widx::loadsave_menu, widx::audio_menu, widx::cheats_menu, widx::map_generation_menu });
        x += 11;
        x = leftAlignButtons(self, x, { widx::zoom_menu, widx::rotate_menu, widx::view_menu });

        // Right-hand side
        x = std::max(640, Ui::width()) - 1;
        x = rightAlignButtons(self, x, { widx::towns_menu, widx::stations_menu, widx::vehicles_menu });
        x -= 11;
        x = rightAlignButtons(self, x, { widx::build_vehicles_menu, widx::port_menu, widx::road_menu, widx::railroad_menu, widx::terraform_menu });
    }

    // 0x00439BCB
    static void prepareDraw(Window& self)
    {
        // Restore Classic geometry before applying either profile. This keeps
        // the existing toolbar independent of Mobile's full-screen hit regions.
        for (size_t i = 0; i < _widgets.size(); ++i)
        {
            self.widgets[i].left = _widgets[i].left;
            self.widgets[i].right = _widgets[i].right;
            self.widgets[i].top = _widgets[i].top;
            self.widgets[i].bottom = _widgets[i].bottom;
            if (i >= widx::mobile_settings)
            {
                self.widgets[i].hidden = true;
            }
        }
        self.height = 28;
        // Hide buttons while in editor
        const bool isEditor = SceneManager::isEditorMode();
        const bool isLandscapeEditor = EditorController::getCurrentStep() == EditorController::Step::landscapeEditor;

        // Left-hand side
        self.widgets[widx::cheats_menu].hidden = isEditor || !Config::get().cheatsMenuEnabled;
        self.widgets[widx::map_generation_menu].hidden = !isEditor || !isLandscapeEditor;
        self.widgets[widx::zoom_menu].hidden = isEditor && !isLandscapeEditor;
        self.widgets[widx::rotate_menu].hidden = isEditor && !isLandscapeEditor;
        self.widgets[widx::view_menu].hidden = isEditor && !isLandscapeEditor;

        // Right-hand side
        self.widgets[widx::terraform_menu].hidden = isEditor && !isLandscapeEditor;
        self.widgets[widx::railroad_menu].hidden = isEditor || getGameState().defaultRailroadObjectId == 0xFF;
        self.widgets[widx::road_menu].hidden = (isEditor && !isLandscapeEditor) || getGameState().defaultRoadObjectId == 0xFF;
        self.widgets[widx::port_menu].hidden = isEditor || (getGameState().lastAirport == 0xFF && getGameState().lastShipPort == 0xFF);
        self.widgets[widx::build_vehicles_menu].hidden = isEditor;

        self.widgets[widx::vehicles_menu].hidden = isEditor;
        self.widgets[widx::stations_menu].hidden = isEditor;
        self.widgets[widx::towns_menu].hidden = isEditor && !isLandscapeEditor;

        const auto* interface = ObjectManager::get<InterfaceSkinObject>();
        if (!Audio::isAudioEnabled())
        {
            self.activatedWidgets |= (1 << widx::audio_menu);
            self.widgets[widx::audio_menu].image = Gfx::recolour(interface->img + InterfaceSkin::ImageIds::toolbar_audio_inactive, self.getColour(WindowColour::primary).c());
        }
        else
        {
            self.activatedWidgets &= ~(1 << widx::audio_menu);
            self.widgets[widx::audio_menu].image = Gfx::recolour(interface->img + InterfaceSkin::ImageIds::toolbar_audio_active, self.getColour(WindowColour::primary).c());
        }

        const bool cheatsOn = Config::get().cheatsMenuEnabled;
        const auto& refWidget = self.widgets[cheatsOn ? enumValue(widx::cheats_menu) : enumValue(widx::audio_menu)];
        const auto offsetWidget = [&self, refWidget](uint8_t widgetIndex, uint8_t index) {
            auto& widget = self.widgets[widgetIndex];
            widget.left = refWidget.left + 14 + (refWidget.width() * index);
            widget.right = widget.left + refWidget.width() - 1;
        };

        offsetWidget(widx::zoom_menu, 1);
        offsetWidget(widx::rotate_menu, 2);
        offsetWidget(widx::view_menu, 3);

        if (_defaultPortObjectId == 0
            && getGameState().lastAirport == 0xFF
            && getGameState().lastShipPort != 0xFF)
        {
            _defaultPortObjectId = 1;
        }

        self.widgets[widx::loadsave_menu].image = Gfx::recolour(interface->img + InterfaceSkin::ImageIds::toolbar_loadsave);
        self.widgets[widx::cheats_menu].image = Gfx::recolour(interface->img + InterfaceSkin::ImageIds::toolbar_cogwheels);
        self.widgets[widx::map_generation_menu].image = Gfx::recolour(interface->img + InterfaceSkin::ImageIds::toolbar_cogwheels);
        self.widgets[widx::zoom_menu].image = Gfx::recolour(interface->img + InterfaceSkin::ImageIds::toolbar_zoom);
        self.widgets[widx::rotate_menu].image = Gfx::recolour(interface->img + InterfaceSkin::ImageIds::toolbar_rotate);
        self.widgets[widx::view_menu].image = Gfx::recolour(interface->img + InterfaceSkin::ImageIds::toolbar_view);

        self.widgets[widx::terraform_menu].image = Gfx::recolour(interface->img + InterfaceSkin::ImageIds::toolbar_terraform);
        self.widgets[widx::railroad_menu].image = Gfx::recolour(interface->img + InterfaceSkin::ImageIds::toolbar_empty_opaque);
        self.widgets[widx::road_menu].image = Gfx::recolour(interface->img + InterfaceSkin::ImageIds::toolbar_empty_opaque);
        self.widgets[widx::port_menu].image = Gfx::recolour(interface->img + InterfaceSkin::ImageIds::toolbar_empty_opaque);
        self.widgets[widx::build_vehicles_menu].image = Gfx::recolour(interface->img + InterfaceSkin::ImageIds::toolbar_empty_opaque);

        self.widgets[widx::vehicles_menu].image = Gfx::recolour(interface->img + InterfaceSkin::ImageIds::toolbar_empty_opaque);
        self.widgets[widx::stations_menu].image = Gfx::recolour(interface->img + InterfaceSkin::ImageIds::toolbar_stations);

        if (_defaultTownObjectId == 0)
        {
            self.widgets[widx::towns_menu].image = Gfx::recolour(interface->img + InterfaceSkin::ImageIds::toolbar_towns);
        }
        else
        {
            self.widgets[widx::towns_menu].image = Gfx::recolour(interface->img + InterfaceSkin::ImageIds::toolbar_industries);
        }

        if (_defaultPortObjectId == 0)
        {
            self.widgets[widx::port_menu].image = Gfx::recolour(interface->img + InterfaceSkin::ImageIds::toolbar_airports);
        }
        else
        {
            self.widgets[widx::port_menu].image = Gfx::recolour(interface->img + InterfaceSkin::ImageIds::toolbar_ports);
        }

        if (Config::get().toolbarButtonsCentred)
        {
            centreToolbar(self);
        }
        else
        {
            justifyToolbar(self);
        }
        if (Ui::isMobileUi() && SceneManager::isPlayMode())
        {
            self.width = Ui::width();
            self.height = Ui::height();
            auto place = [&](int index, int x, int y, int width = 80, int height = 56) {
                auto& widget = self.widgets[index];
                widget.left = x;
                widget.right = x + width - 1;
                widget.top = y;
                widget.bottom = y + height - 1;
                widget.hidden = false;
            };
            for (auto& widget : self.widgets)
            {
                widget.hidden = true;
            }
            place(widx::mobile_profile, 0, 0, 60, 60);
            place(widx::mobile_status, 60, 0, self.width - 528, 44);
            place(widx::mobile_balance, self.width - 468, 0, 180, 44);
            place(widx::mobile_pause, self.width - 288, 0, 44, 44);
            place(widx::mobile_date, self.width - 244, 0, 196, 44);
            place(widx::mobile_speed, self.width - 48, 0, 48, 44);
            place(widx::mobile_map, self.width - 112, 52, 64, 64);
            place(widx::mobile_rotate_left, self.width - 160, 62, 44, 44);
            place(widx::rotate_menu, self.width - 44, 62, 44, 44);
            int y = 64;
            for (auto index : { widx::vehicles_menu, widx::stations_menu, widx::mobile_companies, widx::mobile_messages, widx::mobile_charts })
            {
                place(index, 0, y, 60, 60);
                y += 64;
            }
            int x = 0;
            for (auto index : { widx::build_vehicles_menu, widx::road_menu, widx::railroad_menu, widx::port_menu, widx::terraform_menu })
            {
                const bool available = index != widx::road_menu && index != widx::railroad_menu
                    || (index == widx::road_menu ? getGameState().defaultRoadObjectId : getGameState().defaultRailroadObjectId) != 0xFF;
                if (available)
                {
                    place(index, x, self.height - 60, 64, 60);
                }
                x += 68;
            }
            if (SceneManager::isPaused() && !hasFloatingPanel())
            {
                int menuY = self.height - 380;
                for (auto index : { widx::cheats_menu, widx::view_menu, widx::audio_menu, widx::mobile_settings, widx::loadsave_menu })
                {
                    place(index, self.width - 80, menuY, 80, 56);
                    menuY += 60;
                }
            }
            if (self.mobilePage == 1)
            {
                for (int i = 0; i < 3; ++i)
                {
                    place(widx::mobile_airports + i, 4, self.height - 320 + i * 64, 60, 60);
                }
                self.widgets[widx::mobile_airports].hidden = getGameState().lastAirport == 0xFF;
                self.widgets[widx::mobile_ports].hidden = getGameState().lastShipPort == 0xFF;
            }
            if (WindowManager::find(WindowType::terraform))
            {
                for (int i = 0; i < 4; ++i)
                {
                    place(widx::mobile_terrain_clear + i, 4, self.height - 392 + i * 64, 60, 60);
                }
            }
            if (WindowManager::find(WindowType::construction) || WindowManager::find(WindowType::terraform))
            {
                for (const int index : { widx::mobile_companies, widx::mobile_messages, widx::mobile_charts })
                {
                    self.widgets[index].hidden = true;
                }
            }
            // A wide native panel must own its own close button. Hide the
            // compass while such a panel occupies that corner, rather than
            // letting a close tap rotate the map behind it.
            for (size_t i = 0; i < WindowManager::count(); ++i)
            {
                const auto* panel = WindowManager::get(i);
                if (!panel->hasFlags(WindowFlags::stickToBack) && !panel->hasFlags(WindowFlags::stickToFront)
                    && panel->type != WindowType::construction && panel->type != WindowType::terraform
                    && panel->x + panel->width > self.width - 160 && panel->y < 120)
                {
                    for (const int index : { widx::mobile_map, widx::mobile_rotate_left, widx::rotate_menu })
                    {
                        self.widgets[index].hidden = true;
                    }
                    break;
                }
            }
            if (WindowManager::find(WindowType::construction) != nullptr)
            {
                place(widx::mobile_build, self.width - 170, self.height - 62);
                place(widx::mobile_cancel, self.width - 86, self.height - 62);
                const auto* construction = WindowManager::find(WindowType::construction);
                self.disabledWidgets &= ~(1ULL << widx::mobile_remove);
                if ((construction->currentTab == 1 || (construction->currentTab == 0 && ToolManager::isToolActive(WindowType::construction)))
                    && !Construction::Construction::hasTouchRemovalTarget())
                {
                    self.disabledWidgets |= 1ULL << widx::mobile_remove;
                }
                const bool connectedTrack = construction->currentTab == 0 && !Input::hasFlag(Input::Flags::toolActive)
                    && Construction::getConstructionState().trackCost != GameCommands::kFailure;
                self.disabledWidgets &= ~(1ULL << widx::mobile_build);
                if (!Ui::hasTouchBuildPreview() && !connectedTrack)
                {
                    self.disabledWidgets |= 1ULL << widx::mobile_build;
                }
                if (construction->currentTab == 1 || construction->currentTab == 2)
                {
                    place(widx::mobile_remove, self.width - 236, self.height - 126, 60, 60);
                }
                if (construction->currentTab == 0)
                {
                    const int extraRows = std::max(0, construction->rowHeight - 1) * 64;
                    place(widx::mobile_remove, self.width - 244, self.height - 194 - extraRows, 60, 60);
                    place(widx::mobile_build, self.width - 92, self.height - 194 - extraRows, 60, 60);
                    place(widx::mobile_cancel, self.width - 86, 124, 72, 56);
                }
            }
            else if (hasFloatingPanel() || SceneManager::isPaused())
            {
                place(widx::mobile_cancel, self.width - 86, self.height - 62);
            }
            const auto* activeTool = ToolManager::toolGetActiveWindow();
            if (activeTool && (activeTool->type == WindowType::terraform || activeTool->type == WindowType::industryList || activeTool->type == WindowType::company || activeTool->type == WindowType::vehicle))
            {
                self.widgets[widx::mobile_cancel].hidden = true;
                place(widx::mobile_build, self.width - 80, self.height - 60, 72, 56);
                self.disabledWidgets &= ~(1ULL << widx::mobile_build);
                if (!Ui::hasTouchBuildPreview())
                {
                    self.disabledWidgets |= 1ULL << widx::mobile_build;
                }
                if (activeTool->type == WindowType::terraform && activeTool->currentTab <= 2)
                {
                    place(widx::mobile_area_less, self.width - 212, self.height - 188, 60, 56);
                    place(widx::mobile_area_more, self.width - 80, self.height - 188, 60, 56);
                    const bool paint = activeTool->currentTab == 1 && activeTool->widgets[ToolManager::getToolWidgetIndex()].id == WidgetId("paint_mode");
                    if (activeTool->currentTab != 0 && !paint)
                    {
                        self.widgets[widx::mobile_build].hidden = true;
                        place(widx::mobile_raise, self.width - 80, self.height - 124, 60, 56);
                        place(widx::mobile_lower, self.width - 80, self.height - 60, 60, 56);
                    }
                    if (activeTool->currentTab == 1 && !paint)
                    {
                        place(widx::mobile_corner_top, self.width - 144, self.height - 188, 56, 56);
                        place(widx::mobile_corner_right, self.width - 80, self.height - 124, 56, 56);
                        place(widx::mobile_corner_bottom, self.width - 144, self.height - 60, 56, 56);
                        place(widx::mobile_corner_left, self.width - 208, self.height - 124, 56, 56);
                        place(widx::mobile_corner_all, self.width - 144, self.height - 124, 56, 56);
                        place(widx::mobile_raise, self.width - 80, self.height - 188, 56, 56);
                        place(widx::mobile_lower, self.width - 80, self.height - 60, 56, 56);
                        place(widx::mobile_area_less, self.width - 208, self.height - 252, 56, 56);
                        place(widx::mobile_area_more, self.width - 80, self.height - 252, 56, 56);
                    }
                }
            }
        }
    }

    static constexpr WindowEventList kEvents = {
        .onMouseUp = onMouseUp,
        .onResize = onResize,
        .onMouseHover = onMouseHover,
        .onMouseDown = onMouseDown,
        .onDropdown = onDropdown,
        .onTick = onTick,
        .prepareDraw = prepareDraw,
        .draw = draw,
    };

    static const WindowEventList& getEvents()
    {
        return kEvents;
    }
}
