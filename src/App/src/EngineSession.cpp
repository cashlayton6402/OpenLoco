#include "EngineSession.h"
#include <OpenLoco/Audio/Audio.h>
#include <OpenLoco/CommandLine.h>
#include <OpenLoco/Config.h>
#include <OpenLoco/Environment.h>
#include <OpenLoco/Graphics/Gfx.h>
#include <OpenLoco/Input.h>
#include <OpenLoco/Localisation/LanguageFiles.h>
#include <OpenLoco/Logging.h>
#include <OpenLoco/OpenLoco.h>
#include <OpenLoco/SceneManager.h>
#include <OpenLoco/Ui.h>
#include <OpenLoco/Ui/WindowManager.h>
#include <OpenLoco/Version.hpp>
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
            config.scaleFactor = 1.0f;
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
        return true;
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
