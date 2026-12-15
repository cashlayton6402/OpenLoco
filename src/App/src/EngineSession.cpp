#include "EngineSession.h"
#include <OpenLoco/Audio/Audio.h>
#include <OpenLoco/CommandLine.h>
#include <OpenLoco/Config.h>
#include <OpenLoco/EditorController.h>
#include <OpenLoco/Environment.h>
#include <OpenLoco/Graphics/Gfx.h>
#include <OpenLoco/Input.h>
#include <OpenLoco/Localisation/LanguageFiles.h>
#include <OpenLoco/Logging.h>
#include <OpenLoco/OpenLoco.h>
#include <OpenLoco/Platform/Platform.h>
#include <OpenLoco/S5/S5.h>
#include <OpenLoco/Scenario/Scenario.h>
#include <OpenLoco/SceneManager.h>
#include <OpenLoco/Ui.h>
#include <OpenLoco/Ui/ToolManager.h>
#include <OpenLoco/Ui/WindowManager.h>
#include <OpenLoco/Version.hpp>
#include <fstream>
#include <stdexcept>

namespace OpenLoco::App
{
    void EngineSession::start(SDL_Window* window, const std::filesystem::path& installation)
    {
        if (_running || _attached)
        {
            throw std::runtime_error("A game session is already active.");
        }
        try
        {
            Diagnostics::Logging::initialize("info, warning, error");
            _logging = true;
            Diagnostics::Logging::info("Starting iPad-compatible engine session: {}", Version::getVersionInfo());
            CommandLineOptions options;
            setCommandLineOptions(options);
            Config::read();
            auto& config = Config::get();
            config.locoInstallPath = installation.u8string();
            // Save/load remains in the app's writable user directory, even if
            // older config text contains a stale desktop or external picker URL.
            config.lastSavePath.clear();
            config.lastLandscapePath.clear();
            config.edgeScrolling = false;
            config.exportObjectsWithSaves = false;
            config.network.enabled = false;
#if defined(OPENLOCO_PLATFORM_IOS)
            config.display.vsync = true;
            config.display.mode = Config::ScreenMode::fullscreenBorderless;
#endif
            Environment::setLocale();
            Environment::resolvePaths();
            SceneManager::resetSession();
            _attached = true;
            Ui::attachWindow(window);
            Ui::initialiseCursors();
            _audio = true;
            Audio::initialiseDSound();
            initialise();
            resetUpdateClock();
            _running = true;
#if defined(OPENLOCO_PLATFORM_IOS)
            const auto recovery = Platform::getUserDirectory() / "Recovery";
            std::ifstream state(recovery / "session.txt");
            int editor = -1;
            if (state >> editor && fs::is_regular_file(recovery / "session.sv5"))
            {
                SceneManager::requestSceneLoad(editor >= 0 ? SceneManager::SceneId::editor : SceneManager::SceneId::gameplay, recovery / "session.sv5", editor >= 0 ? S5::LoadFlags::landscape : S5::LoadFlags::none);
            }
#endif
        }
        catch (...)
        {
            stop();
            throw;
        }
    }

    bool EngineSession::tick()
    {
        if (!_running)
        {
            return false;
        }
        Input::readKeyboardState();
        update();
#if defined(OPENLOCO_PLATFORM_IOS)
        if (SceneManager::isTitleMode())
        {
            std::error_code ec;
            fs::remove(Platform::getUserDirectory() / "Recovery" / "session.txt", ec);
        }
#endif
        return true;
    }

    void EngineSession::checkpoint()
    {
        if (!_running || SceneManager::isTitleMode())
        {
            return;
        }
        const auto directory = Platform::getUserDirectory() / "Recovery";
        fs::create_directories(directory);
        const auto temp = directory / "session.tmp";
        auto flags = S5::SaveFlags::isAutosave | S5::SaveFlags::noWindowClose;
        const bool editor = SceneManager::isEditorMode();
        if (editor)
        {
            flags |= S5::SaveFlags::scenario;
        }
        ToolManager::toolCancel();
        if (S5::exportGameStateToFile(temp, flags))
        {
            const auto file = directory / "session.sv5";
            // Keep the previous complete checkpoint if writing the next one fails.
            const auto backup = directory / "previous.sv5";
            if (fs::exists(backup))
            {
                fs::remove(backup);
            }
            if (fs::exists(file))
            {
                fs::rename(file, backup);
            }
            fs::rename(temp, file);
            std::ofstream state(directory / "session.txt");
            state << (editor ? static_cast<int>(EditorController::getCurrentStep()) : -1);
        }
    }

    void EngineSession::suspend()
    {
        if (_running)
        {
            Audio::pauseSound();
            Audio::pauseMusic();
        }
    }

    void EngineSession::resume()
    {
        if (_running)
        {
            resetUpdateClock();
            Audio::unpauseSound();
        }
    }

    void EngineSession::stop() noexcept
    {
        // Each cleanup action is independent: a partial-startup error must leave
        // the front end able to show setup and its error message.
        const auto attempt = [](auto action) { try { action(); } catch (...) {} };
        if (_running)
        {
            attempt([] { Audio::close(); }); // Preserve the engine's normal config-on-exit behavior.
        }
        _running = false;
        if (_audio)
        {
            attempt([] { Audio::disposeDSound(); });
        }
        _audio = false;
        if (_attached)
        {
            attempt([] { Input::stopCursorDrag(); });
            Ui::WindowManager::setCurrentModalType(Ui::WindowType::undefined);
            attempt([] { Ui::WindowManager::init(); });
            attempt([] { Ui::disposeCursors(); });
            attempt([] { Gfx::disposeDrawingEngine(); });
            Ui::detachWindow();
        }
        _attached = false;
        attempt([] { Localisation::unloadLanguageFile(); });
        if (_logging)
        {
            attempt([] { Diagnostics::Logging::shutdown(); });
        }
        _logging = false;
    }
}
