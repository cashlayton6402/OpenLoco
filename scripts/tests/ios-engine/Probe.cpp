#include "EngineSession.h"
#include "IosEventBridge.h"
#include "IosModData.h"
#include <OpenLoco/Config.h>
#include <OpenLoco/EditorController.h>
#include <OpenLoco/Entities/EntityManager.h>
#include <OpenLoco/Game.h>
#include <OpenLoco/GameCommands/General/LoadSaveQuit.h>
#include <OpenLoco/GameCommands/Vehicles/CreateVehicle.h>
#include <OpenLoco/GameState.h>
#include <OpenLoco/Graphics/Gfx.h>
#include <OpenLoco/Graphics/RenderTarget.h>
#include <OpenLoco/Graphics/SoftwareDrawingEngine.h>
#include <OpenLoco/Gui.h>
#include <OpenLoco/Input.h>
#include <OpenLoco/Objects/ObjectIndex.h>
#include <OpenLoco/Objects/ObjectManager.h>
#include <OpenLoco/Objects/VehicleObject.h>
#include <OpenLoco/Platform/Platform.h>
#include <OpenLoco/S5/S5.h>
#include <OpenLoco/S5/S5Industry.h>
#include <OpenLoco/Scenario/Scenario.h>
#include <OpenLoco/Scenario/ScenarioManager.h>
#include <OpenLoco/SceneManager.h>
#include <OpenLoco/Ui.h>
#include <OpenLoco/Ui/Window.h>
#include <OpenLoco/Ui/WindowManager.h>
#include <OpenLoco/Vehicles/VehicleHead.h>
#include <OpenLoco/World/CompanyManager.h>
#include <OpenLoco/World/IndustryManager.h>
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

void runGameplayInputChecks(OpenLoco::App::EngineSession& engine, SDL_Window* window);
void runMainMenuInputChecks(OpenLoco::App::EngineSession& engine, SDL_Window* window);

void runTouchChecks(OpenLoco::App::EngineSession& engine, SDL_Window* window, const fs::path& user);
void runRemovalTouchChecks(OpenLoco::App::EngineSession& engine, SDL_Window* window, const fs::path& user);
void runGrowthChecks(OpenLoco::App::EngineSession& engine, SDL_Window* window, const fs::path& user);
void runEditingRoundChecks(OpenLoco::App::EngineSession& engine, SDL_Window* window, const fs::path& user);
void runDec18TouchChecks(OpenLoco::App::EngineSession& engine, SDL_Window* window, const fs::path& user);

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

static void runFreshLaunchChecks(OpenLoco::App::EngineSession& engine, SDL_Window* window, const fs::path& installation, const fs::path& user, const fs::path& scenario)
{
    using namespace OpenLoco;
    Config::get().allowMultipleInstances = true;
    const auto recovery = user / "Recovery";
    const auto marker = recovery / "session.txt";
    const auto snapshot = recovery / "session.sv5";
    const auto restart = [&] {
        Config::write();
        engine.stop();
        engine.start(window, installation);
        frames(engine, 8);
    };
    for (const auto profile : { Config::UiProfile::mobile, Config::UiProfile::classic })
    {
        if (!SceneManager::isPlayMode())
        {
            require(Scenario::loadAndStart(scenario), "Start the active-session fixture");
            frames(engine, 4);
        }
        Config::get().uiProfile = profile;
        Gui::applyUiProfile();
        Ui::WindowManager::closeAllFloatingWindows();
        const auto currentScene = SceneManager::getCurrentScene();
        engine.suspend();
        engine.resume();
        frames(engine, 2);
        require(SceneManager::getCurrentScene() == currentScene && SceneManager::isPlayMode(), "Returning to a running app retains the active game");
        runGameplayInputChecks(engine, window);
        engine.checkpoint();
        require(fs::is_regular_file(marker), "Background recovery metadata is retained");
        const auto checkpointTime = fs::last_write_time(snapshot);
        restart();
        std::cout << "CHECK fresh launch profile=" << static_cast<int>(profile) << " scene=" << static_cast<int>(SceneManager::getCurrentScene()) << " flags=" << static_cast<int>(SceneManager::getSceneFlags()) << " menu=" << (Ui::WindowManager::find(Ui::WindowType::titleMenu) != nullptr) << '\n';
        require(SceneManager::isTitleMode() && Ui::WindowManager::find(Ui::WindowType::titleMenu), "Fresh launch opens the main menu despite a valid recovery snapshot");
        require(fs::is_regular_file(marker) && fs::last_write_time(snapshot) == checkpointTime, "Fresh launch preserves recovery metadata and snapshot");
        require(S5::readSaveDetails(snapshot) != nullptr, "Preserved recovery snapshot remains readable");
        screenshot(user / (profile == Config::UiProfile::mobile ? "fresh-menu-mobile.png" : "fresh-menu-classic.png"));
        runMainMenuInputChecks(engine, window);
        std::cout << "PASS fresh main menu and active-session resume for " << (profile == Config::UiProfile::mobile ? "Mobile" : "Classic") << '\n';
    }
    engine.stop();
    {
        std::ofstream bad(snapshot, std::ios::binary);
        bad << "invalid recovery fixture";
        std::ofstream state(marker);
        state << -1;
    }
    engine.start(window, installation);
    engine.checkpoint();
    frames(engine, 8);
    require(SceneManager::isTitleMode() && Ui::WindowManager::find(Ui::WindowType::titleMenu), "Damaged recovery cannot block the main menu");
    require(fs::is_regular_file(marker) && fs::file_size(snapshot) == 24, "Startup never overwrites or removes a damaged checkpoint");
    restart();
    require(SceneManager::isTitleMode(), "Repeated launches stay on the main menu");
    runMainMenuInputChecks(engine, window);
    std::cout << "PASS damaged recovery is retained and cannot trap fresh launches\n";
    Config::get().uiProfile = Config::UiProfile::mobile;
    EditorController::init();
    frames(engine, 4);
    EditorController::goToNextStep();
    frames(engine, 4);
    engine.checkpoint();
    require(fs::is_regular_file(marker), "Editor checkpoint is retained");
    restart();
    require(SceneManager::isTitleMode() && !SceneManager::isEditorMode() && Ui::WindowManager::find(Ui::WindowType::titleMenu), "Editor checkpoints also launch at the main menu");
    runMainMenuInputChecks(engine, window);
    screenshot(user / "fresh-menu-editor-checkpoint.png");
    std::cout << "PASS editor recovery never bypasses the main menu\n";
}

// Exercise every producing industry type in the loaded object set, including
// types without a placed instance. Original scenario and DAT files stay intact.
static void checkSustainedIndustryGrowth()
{
    using namespace OpenLoco;
    Config::get().enhancedIndustryGrowth = true;
    IndustryManager::setFlags(IndustryManager::getFlags() | IndustryManager::Flags::disallowIndustriesCloseDown);
    auto industries = IndustryManager::industries();
    require(industries.begin() != industries.end(), "An industry fixture is available");
    auto& industry = *industries.begin();
    const auto original = industry;
    int producers = 0, processors = 0;
    for (uint8_t objectId = 0; objectId < ObjectManager::getMaxObjects(ObjectType::industry); ++objectId)
    {
        const auto* object = ObjectManager::get<IndustryObject>(objectId);
        if (!object || !object->producesCargo())
        {
            continue;
        }
        const auto& header = ObjectManager::getHeader({ ObjectType::industry, objectId });
        industry = original;
        industry.objectId = objectId;
        industry.under_construction = 0xFF;
        industry.flags = IndustryFlags::none;
        industry.productionRate = 255;
        industry.recentService[0] = industry.recentService[1] = 0xFF;
        bool independent = false;
        for (size_t i = 0; i < 2; ++i)
        {
            const auto& range = object->initialProductionRate[i];
            const auto target = static_cast<uint16_t>(object->producedCargoType[i] == 0xFF ? 0 : (range.min + range.max) / 2);
            industry.initialProductionTarget[i] = industry.dailyProductionTarget[i] = target;
            industry.dailyProduction[i] = target * 255 / 256;
            industry.outputBuffer[i] = industry.producedCargoQuantityMonthlyTotal[i] = industry.producedCargoQuantityDeliveredMonthlyTotal[i] = 0;
            std::fill(std::begin(industry.producedCargoStatsStation[i]), std::end(industry.producedCargoStatsStation[i]), StationId::null);
            independent |= target != 0;
        }
        std::fill(std::begin(industry.receivedCargoQuantityDailyTotal), std::end(industry.receivedCargoQuantityDailyTotal), 0);
        const auto baseline = industry;
        Config::get().industryGrowthFactor = 11;
        int changes = 0;
        for (int month = 0; month < 26 * 12; ++month)
        {
            // Exercise real daily output and low winter efficiency, without
            // resetting the random stream or forcing a successful monthly roll.
            industry.productionRate = object->farmNumFields && !object->hasFlags(IndustryObjectFlags::farmProductionIgnoresSnow) && month % 12 < 3 ? 128 : 255;
            for (int day = 0; day < 30; ++day)
            {
                industry.tickDaily();
            }
            for (size_t i = 0; i < 2; ++i)
            {
                industry.producedCargoQuantityDeliveredMonthlyTotal[i] = industry.producedCargoQuantityMonthlyTotal[i] * 75 / 100;
            }
            const auto before0 = industry.dailyProductionTarget[0];
            const auto before1 = industry.dailyProductionTarget[1];
            industry.tickMonthly();
            changes += before0 != industry.dailyProductionTarget[0] || before1 != industry.dailyProductionTarget[1];
            if (month == 26 * 6 - 1)
            {
                industry = S5::importIndustry(S5::exportIndustry(industry));
            }
        }
        std::cout << "CHECK sustained " << header.getName() << " baseline=" << baseline.dailyProductionTarget[0] << ',' << baseline.dailyProductionTarget[1]
                  << " final=" << industry.dailyProductionTarget[0] << ',' << industry.dailyProductionTarget[1] << " changes=" << changes << '\n';
        if (!independent)
        {
            require(changes == 0 && industry.dailyProductionTarget[0] == 0 && industry.dailyProductionTarget[1] == 0, "Processing industries keep their input requirements");
            int inputs = 0;
            for (size_t i = 0; i < 3; ++i)
            {
                if (object->requiredCargoType[i] != 0xFF)
                {
                    industry.receivedCargoQuantityDailyTotal[i] = 25;
                    ++inputs;
                }
            }
            industry.productionRate = 255;
            const int expected = object->hasFlags(IndustryObjectFlags::requiresAllCargo) ? 25 : inputs * 25;
            industry.tickDaily();
            for (size_t i = 0; i < 2; ++i)
            {
                if (object->producedCargoType[i] != 0xFF)
                {
                    require(industry.producedCargoQuantityMonthlyTotal[i] + industry.outputBuffer[i] == expected, "Processing industries retain their normal conversion yield");
                }
            }
            ++processors;
            continue;
        }
        require(changes > 0, "Every independent producer grows during 26 years at 75% service");
        for (size_t i = 0; i < 2; ++i)
        {
            if (baseline.initialProductionTarget[i])
            {
                require(industry.dailyProductionTarget[i] > baseline.dailyProductionTarget[i], "Each independent output grows");
            }
        }
        // Lowering the modifier changes the ceiling; it must not disable growth.
        Config::get().industryGrowthFactor = 2;
        for (int month = 0; month < 600; ++month)
        {
            for (size_t i = 0; i < 2; ++i)
            {
                industry.producedCargoQuantityMonthlyTotal[i] = baseline.initialProductionTarget[i] ? 1000 : 0;
                industry.producedCargoQuantityDeliveredMonthlyTotal[i] = 950;
            }
            industry.tickMonthly();
        }
        for (size_t i = 0; i < 2; ++i)
        {
            if (baseline.initialProductionTarget[i])
            {
                require(industry.dailyProductionTarget[i] * 255 / 256 == (baseline.initialProductionTarget[i] * 255 / 256) * 2, "Every independent output reaches the reduced 2x ceiling");
            }
        }
        for (int month = 0; month < 600; ++month)
        {
            for (size_t i = 0; i < 2; ++i)
            {
                industry.producedCargoQuantityMonthlyTotal[i] = baseline.initialProductionTarget[i] ? 1000 : 0;
                industry.producedCargoQuantityDeliveredMonthlyTotal[i] = 0;
            }
            industry.tickMonthly();
        }
        for (size_t i = 0; i < 2; ++i)
        {
            require(industry.dailyProductionTarget[i] == baseline.initialProductionTarget[i], "Unserved production returns to its baseline");
        }
        ++producers;
    }
    industry = original;
    require(producers > 0, "Loaded independent producers are available");
    std::cout << "PASS sustained industry growth for " << producers << " producing types and " << processors << " processing types\n";
}

// Run against a supplied SC5 with packed industry objects. Nothing is written
// back to the scenario or DATs.
static void checkModGrowth()
{
    using namespace OpenLoco;
    Config::get().enhancedIndustryGrowth = true;
    Config::get().industryGrowthFactor = 3;
    IndustryManager::setFlags(IndustryManager::getFlags() | IndustryManager::Flags::disallowIndustriesCloseDown);
    int producers = 0;
    int processors = 0;
    for (auto& industry : IndustryManager::industries())
    {
        const auto& header = ObjectManager::getHeader({ ObjectType::industry, industry.objectId });
        if (header.isVanilla())
        {
            continue;
        }
        const auto original = industry;
        auto* object = reinterpret_cast<IndustryObject*>(ObjectManager::getAny({ ObjectType::industry, industry.objectId }));
        const auto originalObject = *object;
        industry.under_construction = 0xFF;
        const auto month = [&]() {
            getGameState().rng = Core::Prng(0, 1234567); // Force a successful roll.
            industry.tickMonthly();
        };
        const auto active = [&](size_t slot) {
            return object->producedCargoType[slot] != 0xFF && industry.initialProductionTarget[slot] > 1;
        };
        if (industry.canReceiveCargo() && !active(0) && !active(1))
        {
            for (size_t i = 0; i < 2; ++i)
            {
                industry.producedCargoQuantityMonthlyTotal[i] = 100;
                industry.producedCargoQuantityDeliveredMonthlyTotal[i] = 95;
            }
            month();
            require(industry.dailyProductionTarget[0] == original.dailyProductionTarget[0] && industry.dailyProductionTarget[1] == original.dailyProductionTarget[1], "Mod processor must remain input driven");
            ++processors;
        }
        else if (active(0))
        {
            const int base = industry.initialProductionTarget[0];
            std::cout << "CHECK " << header.getName() << " base " << base << " receives cargo " << industry.canReceiveCargo() << '\n';
            for (int i = 0; i < 80; ++i)
            {
                industry.producedCargoQuantityMonthlyTotal[0] = 100;
                industry.producedCargoQuantityDeliveredMonthlyTotal[0] = 95;
                month();
            }
            require(industry.dailyProductionTarget[0] * 255 / 256 == (base * 255 / 256) * 3, "Custom producer reaches configured output cap");
            std::cout << "PASS " << header.getName() << " grew from " << base - 1 << " to " << industry.dailyProductionTarget[0] * 255 / 256 << " per day\n";

            // Exercise a DAT without classic flags and with mixed service.
            object->flags &= ~(IndustryObjectFlags::canIncreaseProduction | IndustryObjectFlags::canDecreaseProduction);
            object->producedCargoType[1] = object->producedCargoType[0];
            industry = original;
            industry.under_construction = 0xFF;
            industry.initialProductionTarget[1] = industry.dailyProductionTarget[1] = 20;
            industry.recentService[0] = industry.recentService[1] = 0xFF;
            industry.producedCargoQuantityMonthlyTotal[0] = 10;
            industry.producedCargoQuantityDeliveredMonthlyTotal[0] = 0;
            industry.producedCargoQuantityMonthlyTotal[1] = 90;
            industry.producedCargoQuantityDeliveredMonthlyTotal[1] = 90;
            month();
            require(industry.recentService[0] == 90 && industry.dailyProductionTarget[0] > base && industry.dailyProductionTarget[1] > 20, "Unflagged two-output mod uses volume-weighted service");
            // Only the second output is active in some mods. Ensure an unused
            // first slot does not supply cargo or count towards service.
            object->producedCargoType[0] = 0xFF;
            industry.recentService[0] = industry.recentService[1] = 0xFF;
            const auto before = industry.dailyProductionTarget[1];
            industry.producedCargoQuantityMonthlyTotal[0] = 400;
            industry.producedCargoQuantityMonthlyTotal[1] = 100;
            industry.producedCargoQuantityDeliveredMonthlyTotal[1] = 95;
            month();
            require(industry.recentService[0] == 95 && industry.dailyProductionTarget[1] > before, "Mod with only a secondary output");
            Config::get().enhancedIndustryGrowth = false;
            const auto target = industry.dailyProductionTarget[1];
            industry.producedCargoQuantityMonthlyTotal[1] = 100;
            industry.producedCargoQuantityDeliveredMonthlyTotal[1] = 95;
            month();
            require(industry.dailyProductionTarget[1] == target, "Disabling enhanced growth restores original DAT rules");
            Config::get().enhancedIndustryGrowth = true;
            ++producers;
        }
        *object = originalObject;
        industry = original;
    }
    require(producers || processors, "Fixture needs modded industries");
    std::cout << "PASS mod growth for " << producers << " producers and " << processors << " processors\n";
}

int main(int argc, char** argv)
{
    if (argc < 3 || argc > 5 || (argc == 5 && std::string_view(argv[4]) != "mod-growth" && std::string_view(argv[4]) != "growth-regression"))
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
        const bool customMap = argc >= 4 && OpenLoco::Ios::GameData::lower(fs::u8path(argv[3]).extension().string()) == ".sc5";
        const auto source = customMap ? fs::u8path(argv[3]) : installation / "Scenarios" / "Boulder Breakers.SC5";
        const auto imported = Mods::install(source, storage, cancelled);
        require(imported.scenarios == 1, "Import a real-format scenario fixture");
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
        if (imported.landscapes)
        {
            OpenLoco::SceneManager::requestSceneLoad(OpenLoco::SceneManager::SceneId::editor, OpenLoco::ScenarioManager::getScenarioPath(modScenario), OpenLoco::S5::LoadFlags::landscape);
            frames(engine, 10);
            require(OpenLoco::SceneManager::isEditorMode(), "Load imported landscape in the editor");
            screenshot(storage / "landscape.png");
            std::cout << "PASS imported editor landscape\n";
            engine.stop();
            SDL_DestroyWindow(window);
            SDL_Quit();
            return 0;
        }
        require(OpenLoco::Scenario::loadAndStart(modScenario), "Load a real scenario");
        frames(engine, 8);
        require(OpenLoco::SceneManager::getCurrentScene() == OpenLoco::SceneManager::SceneId::gameplay, "Enter gameplay scene");
        const auto before = OpenLoco::ScenarioManager::getScenarioTicks();
        frames(engine, 80);
        require(OpenLoco::ScenarioManager::getScenarioTicks() > before, "Advance the actual world simulation");
        std::cout << "PASS real scenario gameplay, simulation ticks=" << OpenLoco::ScenarioManager::getScenarioTicks() << '\n';
        screenshot(fs::u8path(argv[1]) / "gameplay.png");
        if ((argc == 4 && std::string_view(argv[3]) == "growth-regression") || (argc == 5 && std::string_view(argv[4]) == "growth-regression"))
        {
            checkSustainedIndustryGrowth();
            std::cout << "PASS COMPLETE sustained growth probe\n";
            engine.stop();
            SDL_DestroyWindow(window);
            SDL_Quit();
            return 0;
        }
        if (customMap || (argc == 4 && std::string_view(argv[3]) == "growth"))
        {
            if (argc == 5)
            {
                checkModGrowth();
            }
            else if (!customMap)
            {
                runGrowthChecks(engine, window, storage);
            }
            std::cout << "PASS COMPLETE scenario probe\n";
            engine.stop();
            SDL_DestroyWindow(window);
            SDL_Quit();
            return 0;
        }
        if (argc == 4 && std::string_view(argv[3]) == "startup")
        {
            runFreshLaunchChecks(engine, window, installation, fs::u8path(argv[1]), modScenario);
            std::cout << "PASS COMPLETE fresh-launch startup probe\n";
            engine.stop();
            SDL_DestroyWindow(window);
            SDL_Quit();
            return 0;
        }
        if (argc == 4 && std::string_view(argv[3]) == "removal")
        {
            runRemovalTouchChecks(engine, window, fs::u8path(argv[1]));
            std::cout << "PASS COMPLETE construction removal probe\n";
            engine.stop();
            SDL_DestroyWindow(window);
            SDL_Quit();
            return 0;
        }
        if (argc == 3)
        {
            runTouchChecks(engine, window, fs::u8path(argv[1]));
            runRemovalTouchChecks(engine, window, fs::u8path(argv[1]) / "removal");
        }
        if (argc == 4 && std::string_view(argv[3]) == "editing")
        {
            runEditingRoundChecks(engine, window, storage);
            std::cout << "PASS COMPLETE editing round probe\n";
            engine.stop();
            SDL_DestroyWindow(window);
            SDL_Quit();
            return 0;
        }
        if (argc == 4 && std::string_view(argv[3]) == "dec18")
        {
            runDec18TouchChecks(engine, window, fs::u8path(argv[1]));
            std::cout << "PASS COMPLETE December touch probe\n";
            engine.stop();
            SDL_DestroyWindow(window);
            SDL_Quit();
            return 0;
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
        require(OpenLoco::SceneManager::getCurrentScene() == OpenLoco::SceneManager::SceneId::title, "Restart engine at the main menu even when a recovery snapshot exists");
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
