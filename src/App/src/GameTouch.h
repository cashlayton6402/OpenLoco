#pragma once
#include "IosGameInput.h"
#include <OpenLoco/Engine/World.hpp>
#include <SDL3/SDL_events.h>
#include <deque>
#include <optional>

struct SDL_Window;
namespace OpenLoco::App
{
    class GameTouch
    {
    public:
        void attach(SDL_Window* window);
        void detach();
        bool event(const SDL_Event& event);
        void cancel();
        void process();

    private:
        enum class Target
        {
            none,
            viewport,
            scroll,
            widget
        };
        SDL_Window* _window = nullptr;
        std::deque<SDL_Event> _events;
        Ios::TouchGestures _gestures;
        Ios::TouchPlacement _placement;
        std::optional<Ios::TouchPoint> _mobilePreview;
        std::optional<OpenLoco::World::Pos3> _mobileMapAnchor;
        uint64_t _previewSpecification = 0;
        bool _mobileProfile = false;
        Target _target = Target::none;
        uint8_t _windowType = 0;
        uint16_t _windowNumber = 0;
        int16_t _widget = -1;
        size_t _scroll = 0;
        Ios::TouchPoint _panRemainder{};
        bool _pressed = false, _cancel = false;
        uint64_t _tool = 0;
        int _width = 0, _height = 0;
        uint8_t _scene = 0;
        void pick(Ios::TouchPoint point);
        void action(const Ios::TouchAction& action);
        void pointer(Ios::TouchPoint point);
        void button(Ios::TouchPoint point, bool down);
        void clearPreview();
        uint64_t toolSignature() const;
    };
}
