#include "EngineSession.h"
#include "IosEventBridge.h"
#include "IosModData.h"
#include <OpenLoco/Config.h>
#include <OpenLoco/EditorController.h>
#include <OpenLoco/Entities/EntityManager.h>
#include <OpenLoco/Game.h>
#include <OpenLoco/GameCommands/General/LoadSaveQuit.h>
#include <OpenLoco/GameCommands/Vehicles/CreateVehicle.h>
#include <OpenLoco/Graphics/Gfx.h>
#include <OpenLoco/Graphics/RenderTarget.h>
#include <OpenLoco/Graphics/SoftwareDrawingEngine.h>
#include <OpenLoco/Input.h>
#include <OpenLoco/Objects/ObjectIndex.h>
#include <OpenLoco/Objects/ObjectManager.h>
#include <OpenLoco/Objects/VehicleObject.h>
#include <OpenLoco/Platform/Platform.h>
#include <OpenLoco/S5/S5.h>
#include <OpenLoco/Scenario/Scenario.h>
#include <OpenLoco/Scenario/ScenarioManager.h>
#include <OpenLoco/SceneManager.h>
#include <OpenLoco/Ui/Window.h>
#include <OpenLoco/Ui/WindowManager.h>
#include <OpenLoco/Vehicles/VehicleHead.h>
#include <OpenLoco/World/CompanyManager.h>
#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>
#include <algorithm>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <set>
#include <stdexcept>

static void require(bool condition, const char* message)
{
    if (!condition)
    {
        throw std::runtime_error(message);
    }
}

void runTouchChecks(OpenLoco::App::EngineSession& engine, SDL_Window* window, const fs::path& user);

void runCloneTouchChecks(OpenLoco::App::EngineSession& engine, SDL_Window* window, OpenLoco::EntityId trainId, const fs::path& user);
void runObjectTouchChecks(OpenLoco::App::EngineSession& engine, SDL_Window* window, const fs::path& user);
void runEditorTouchChecks(OpenLoco::App::EngineSession& engine, SDL_Window* window, const fs::path& user);

static void frames(OpenLoco::App::EngineSession& engine, int count)
{
    for (int i = 0; i < count; ++i)
    {
        SDL_PumpEvents();
        OpenLoco::Ios::dispatchQueuedEvents([](SDL_Event& event) {
            require(OpenLoco::Input::processEvent(event), "Deliver callback events");
        });
        require(engine.tick(), "Engine session ended");
        SDL_Delay(26);
    }
}

static void screenshot(const fs::path& output)
{
    const auto& image = OpenLoco::Gfx::getDrawingEngine().getScreenRT();
    SDL_Surface* indexed = SDL_CreateSurfaceFrom(image.width, image.height, SDL_PIXELFORMAT_INDEX8, image.bits, image.width + image.pitch);
    require(indexed != nullptr, "Read real engine frame");
    require(SDL_SetSurfacePalette(indexed, OpenLoco::Gfx::getDrawingEngine().getPalette()), "Apply engine palette");
    require(SDL_SavePNG(indexed, output.string().c_str()), "Save engine frame evidence");
    SDL_DestroySurface(indexed);
}

int main(int argc, char** argv)
{
    if (argc < 3 || argc > 4)
    {
        return 2;
    }
    require(_putenv_s("OPENLOCO_ENGINE_PROBE_USER_DIR", argv[1]) == 0, "Set isolated probe storage");
    SDL_SetMainReady();
    if (!SDL_Init(SDL_INIT_VIDEO))
    {
        return 3;
    }
    SDL_Window* window = SDL_CreateWindow("OpenLoco engine probe", 1024, 768, SDL_WINDOW_HIDDEN);
    OpenLoco::App::EngineSession engine;
    std::cout << std::unitbuf;
    try
    {
        OpenLoco::Platform::initialise();
        for (const auto type : { SDL_EVENT_LOW_MEMORY, SDL_EVENT_WILL_ENTER_BACKGROUND, SDL_EVENT_DID_ENTER_FOREGROUND, SDL_EVENT_USER })
        {
            SDL_Event event{};
            event.type = type;
            require(SDL_PushEvent(&event), "Queue event bridge fixture");
        }
        unsigned lifecycle = 0, ordinary = 0;
        OpenLoco::Ios::dispatchQueuedEvents([&](SDL_Event& event) {
            lifecycle += event.type == SDL_EVENT_LOW_MEMORY || event.type == SDL_EVENT_WILL_ENTER_BACKGROUND || event.type == SDL_EVENT_DID_ENTER_FOREGROUND;
            ordinary += event.type == SDL_EVENT_USER;
        });
        require(lifecycle == 0 && ordinary == 1, "Drain ordinary input without duplicating immediate lifecycle events");
        std::cout << "PASS modal event bridge lifecycle filtering\n";
        const auto installation = fs::u8path(argv[2]);
        namespace Mods = OpenLoco::Ios::Mods;
        const auto storage = OpenLoco::Platform::getUserDirectory();
        fs::create_directories(storage);
        auto bridge = Mods::readFile(installation / "ObjData" / "BRDGBRCK.DAT");
        const auto body = Mods::decode(std::span<const unsigned char>(bridge).subspan(21), bridge[16]);
        const std::string fixtureName = "TESTBRDG";
        std::copy(fixtureName.begin(), fixtureName.end(), bridge.begin() + 4);
        uint32_t checksum = std::rotl(0xF369A75BU ^ bridge[0], 11);
        for (size_t i = 4; i < 12; ++i)
        {
            checksum = std::rotl(checksum ^ bridge[i], 11);
        }
        for (auto value : body)
        {
            checksum = std::rotl(checksum ^ value, 11);
        }
        for (size_t i = 0; i < 4; ++i)
        {
            bridge[12 + i] = static_cast<unsigned char>(checksum >> (8 * i));
        }
        const auto fixture = storage / "test-bridge.dat";
        {
            std::ofstream out(fixture, std::ios::binary);
            out.write(reinterpret_cast<const char*>(bridge.data()), static_cast<std::streamsize>(bridge.size()));
        }
        std::atomic_bool cancelled{ false };
        require(Mods::install(fixture, storage, cancelled).objects == 1, "Import a private real-format bridge fixture");
        require(Mods::install(installation / "Scenarios" / "Boulder Breakers.SC5", storage, cancelled).scenarios == 1, "Import a real-format scenario fixture");
        fs::path modScenario;
        for (const auto& pack : fs::directory_iterator(storage / "Mods"))
        {
            for (const auto& file : fs::directory_iterator(pack.path()))
            {
                if (file.path().extension() == ".sc5")
                {
                    modScenario = pack.path().filename().u8string() + "__" + file.path().filename().u8string();
                }
            }
        }
        engine.start(window, installation);
        frames(engine, 4);
        const auto bridges = OpenLoco::ObjectManager::getAvailableObjects(OpenLoco::ObjectType::bridge);
        require(std::any_of(bridges.begin(), bridges.end(), [](const auto& entry) { return entry.object._header.getName() == "TESTBRDG"; }), "Imported bridge is discovered by the native object index");
        require(fs::is_regular_file(OpenLoco::ScenarioManager::getScenarioPath(modScenario)), "Imported scenario key resolves to its installed pack");
        std::cout << "PASS mod object indexing and scenario resolution\n";
        require(OpenLoco::SceneManager::getCurrentScene() == OpenLoco::SceneManager::SceneId::title, "Reach the real title scene");
        const auto& image = OpenLoco::Gfx::getDrawingEngine().getScreenRT();
        std::set<uint8_t> colours;
        for (int y = 0; y < image.height; ++y)
        {
            for (int x = 0; x < image.width; ++x)
            {
                colours.insert(image.bits[y * (image.width + image.pitch) + x]);
            }
        }
        require(colours.size() > 8, "Title frame contains actual rendered graphics");
        std::cout << "PASS title rendering, palette colours=" << colours.size() << '\n';
        screenshot(fs::u8path(argv[1]) / "title.png");
        auto* menu = OpenLoco::Ui::WindowManager::find(OpenLoco::Ui::WindowType::titleMenu);
        require(menu != nullptr, "Find title menu");
        for (const auto type : { SDL_EVENT_MOUSE_BUTTON_DOWN, SDL_EVENT_MOUSE_BUTTON_UP })
        {
            SDL_Event event{};
            event.type = type;
            event.button.button = SDL_BUTTON_LEFT;
            event.button.x = menu->x + 37;
            event.button.y = menu->y + 37;
            require(SDL_PushEvent(&event), "Queue title button contact for the dialog bridge");
            frames(engine, 2);
        }
        require(OpenLoco::Ui::WindowManager::find(OpenLoco::Ui::WindowType::scenarioSelect) != nullptr, "Open scenario selection through callback input");
        screenshot(fs::u8path(argv[1]) / "scenarios.png");
        std::cout << "PASS scenario selection through callback input\n";
        require(OpenLoco::Scenario::loadAndStart(modScenario), "Load a real scenario");
        frames(engine, 8);
        require(OpenLoco::SceneManager::getCurrentScene() == OpenLoco::SceneManager::SceneId::gameplay, "Enter gameplay scene");
        const auto before = OpenLoco::ScenarioManager::getScenarioTicks();
        frames(engine, 80);
        require(OpenLoco::ScenarioManager::getScenarioTicks() > before, "Advance the actual world simulation");
        std::cout << "PASS real scenario gameplay, simulation ticks=" << OpenLoco::ScenarioManager::getScenarioTicks() << '\n';
        screenshot(fs::u8path(argv[1]) / "gameplay.png");
        if (argc == 3)
        {
            runTouchChecks(engine, window, fs::u8path(argv[1]));
        }
        OpenLoco::GameCommands::setUpdatingCompanyId(OpenLoco::CompanyManager::getControllingId());
        auto purchased = OpenLoco::EntityId::null;
        for (uint16_t index = 0; index < OpenLoco::ObjectManager::getMaxObjects(OpenLoco::ObjectType::vehicle); ++index)
        {
            if (OpenLoco::ObjectManager::get<OpenLoco::VehicleObject>(index) == nullptr)
            {
                continue;
            }
            OpenLoco::GameCommands::VehicleCreateArgs args{};
            args.vehicleId = OpenLoco::EntityId::null;
            args.vehicleType = index;
            if (OpenLoco::GameCommands::doCommand(args, OpenLoco::GameCommands::Flags::noErrorWindow) == OpenLoco::GameCommands::kFailure)
            {
                continue;
            }
            require(OpenLoco::GameCommands::doCommand(args, OpenLoco::GameCommands::Flags::apply) != OpenLoco::GameCommands::kFailure, "Purchase an available vehicle");
            purchased = OpenLoco::GameCommands::getLegacyReturnState().lastCreatedVehicleId;
            break;
        }
        require(purchased != OpenLoco::EntityId::null && OpenLoco::EntityManager::get<OpenLoco::Vehicles::VehicleHead>(purchased) != nullptr, "Create an actual playable vehicle");
        std::cout << "PASS vehicle purchase through gameplay command\n";
        if (argc == 4 && std::string_view(argv[3]) == "clone")
        {
            runCloneTouchChecks(engine, window, purchased, fs::u8path(argv[1]));
        }
        const auto suspendedTicks = OpenLoco::ScenarioManager::getScenarioTicks();
        engine.suspend();
        SDL_Delay(600);
        engine.resume();
        engine.tick();
        require(OpenLoco::ScenarioManager::getScenarioTicks() == suspendedTicks, "Resume without background catch-up");
        require(SDL_SetWindowSize(window, 768, 1024), "Resize attached game window");
        frames(engine, 4);
        const auto& resized = OpenLoco::Gfx::getDrawingEngine().getScreenRT();
        require(resized.width == 768 && resized.height == 1024, "Follow portrait window dimensions");
        require(SDL_SetWindowSize(window, 1024, 768), "Restore landscape game window");
        frames(engine, 4);
        std::cout << "PASS resume clock and attached-window resizing\n";
        const auto savedTicks = OpenLoco::ScenarioManager::getScenarioTicks();
        const auto save = fs::u8path(argv[1]) / "probe-game.SV5";
        require(OpenLoco::S5::exportGameStateToFile(save, OpenLoco::S5::SaveFlags::none), "Save gameplay in isolated storage");
        frames(engine, 24);
        OpenLoco::SceneManager::setPauseFlag(OpenLoco::PauseFlags::player);
        OpenLoco::SceneManager::requestSceneLoad(OpenLoco::SceneManager::SceneId::gameplay, save, OpenLoco::S5::LoadFlags::none);
        frames(engine, 4);
        require(OpenLoco::SceneManager::getCurrentScene() == OpenLoco::SceneManager::SceneId::gameplay, "Reload saved game");
        require(OpenLoco::ScenarioManager::getScenarioTicks() == savedTicks, "Restore saved simulation time while paused");
        require(OpenLoco::EntityManager::get<OpenLoco::Vehicles::VehicleHead>(purchased) != nullptr, "Restore purchased vehicle from save");
        OpenLoco::SceneManager::unsetPauseFlag(OpenLoco::PauseFlags::player);
        std::cout << "PASS save and reload through the core engine\n";
        // Windows retains its process-wide single-instance mutex. iPadOS has no
        // such lock; permit this diagnostic process to start a second session.
        OpenLoco::Config::get().allowMultipleInstances = true;
        OpenLoco::Config::write();
        OpenLoco::Config::get().scaleFactor = 1.25f;
        OpenLoco::Config::write();
        engine.stop();
        engine.start(window, installation);
        require(OpenLoco::Config::get().scaleFactor == 1.25f, "UI scale survives callback restart");
        OpenLoco::Config::get().scaleFactor = 1.0f;
        OpenLoco::Ui::triggerResize();
        frames(engine, 4);
        require(OpenLoco::SceneManager::getCurrentScene() == OpenLoco::SceneManager::SceneId::title, "Restart engine after shutdown");
        std::cout << "PASS callback session restart\n";
        OpenLoco::Config::get().uiProfile = OpenLoco::Config::UiProfile::mobile;
        OpenLoco::EditorController::init();
        frames(engine, 4);
        require(OpenLoco::SceneManager::isEditorMode(), "Enter actual scenario editor");
        const auto regions = OpenLoco::ObjectManager::getAvailableObjects(OpenLoco::ObjectType::region);
        const auto region = std::find_if(regions.begin(), regions.end(), [](const auto& entry) { return entry.object._header.getName().starts_with("REGUS"); });
        require(region != regions.end(), "North American region fixture exists");
        auto& selection = OpenLoco::ObjectManager::getCurrentSelectionList();
        const auto activeRegion = OpenLoco::ObjectManager::getActiveObject(OpenLoco::ObjectType::region, selection.objectFlags);
        if (activeRegion.index != region->index)
        {
            if (activeRegion.index != OpenLoco::ObjectManager::kNullObjectIndex)
            {
                selection.selectObject(OpenLoco::ObjectManager::SelectObjectModes::defaultDeselect, activeRegion.object._header);
            }
            require(selection.selectObject(OpenLoco::ObjectManager::SelectObjectModes::defaultSelect, region->object._header), "Select North American editor objects and dependents");
        }
        runObjectTouchChecks(engine, window, fs::u8path(argv[1]));
        std::cout << "CHECK editor region=" << region->object._name << '\n';
        OpenLoco::EditorController::goToNextStep();
        frames(engine, 4);
        require(OpenLoco::EditorController::getCurrentStep() == OpenLoco::EditorController::Step::landscapeEditor, "Reach terrain-generation editor step");
        runEditorTouchChecks(engine, window, fs::u8path(argv[1]));
        OpenLoco::EditorController::init();
        frames(engine, 4);
        OpenLoco::GameCommands::LoadSaveQuitGameArgs quitArgs{};
        quitArgs.loadQuitMode = OpenLoco::LoadOrQuitMode::returnToTitlePrompt;
        quitArgs.saveMode = OpenLoco::GameCommands::LoadSaveQuitGameArgs::SaveMode::promptSave;
        OpenLoco::GameCommands::doCommand(quitArgs, OpenLoco::GameCommands::Flags::apply);
        require(OpenLoco::SceneManager::isEditorMode(), "Editor flags remain valid while scene transition is deferred");
        frames(engine, 4);
        require(OpenLoco::SceneManager::getCurrentScene() == OpenLoco::SceneManager::SceneId::title, "Return safely from terrain editor to title");
        std::cout << "PASS terrain-editor return-to-title regression\n";
        std::cout << "PASS COMPLETE engine integration probe\n";
    }
    catch (const std::exception& error)
    {
        std::cerr << "FAIL " << error.what() << '\n';
        engine.stop();
        SDL_DestroyWindow(window);
        SDL_Quit();
        return 1;
    }
    engine.stop();
    SDL_DestroyWindow(window);
    SDL_Quit();
}
