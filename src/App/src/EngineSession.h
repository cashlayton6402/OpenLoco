#pragma once

#include <filesystem>

struct SDL_Window;

namespace OpenLoco::App
{
    // The SDL front end owns the window and calls tick once per callback. Core
    // title/scenario/gameplay/input/save code is shared with the desktop app.
    class EngineSession
    {
    public:
        void start(SDL_Window* window, const std::filesystem::path& installation);
        bool tick();
        void checkpoint();
        void suspend();
        void resume();
        void stop() noexcept;
        bool running() const { return _running; }

    private:
        bool _running = false;
        bool _logging = false;
        bool _audio = false;
        bool _attached = false;
    };
}
