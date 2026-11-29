#include "Input.h"
#include "Audio/Audio.h"
#include "Config.h"
#include "Game.h"
#include "Localisation/StringIds.h"
#include "Ui.h"
#include "Ui/ScrollView.h"
#include "Ui/Window.h"
#include <OpenLoco/Platform/Platform.h>
#include <SDL3/SDL.h>
#include <map>

namespace OpenLoco::Input
{
    static Flags _flags;
    static State _state;
    static Ui::Point _cursorDragStart;
    static uint32_t _cursorDragState;
    static bool _cursorDragRelative;
    static float _cursorDragRemainderX;
    static float _cursorDragRemainderY;
    static bool _exitRequested = false;
    static void (*_touchInputHook)(void*) = nullptr;
    static void* _touchInputContext = nullptr;

    void setTouchInputHook(void (*hook)(void*), void* context)
    {
        _touchInputHook = hook;
        _touchInputContext = context;
    }

    void prepareTouchInput()
    {
        if (_touchInputHook != nullptr)
        {
            _touchInputHook(_touchInputContext);
        }
    }

    void init()
    {
        _flags = Flags::none;
        _state = State::reset;
        _exitRequested = false;
        _cursorDragState = 0;
        _cursorDragRelative = false;
        _cursorDragRemainderX = _cursorDragRemainderY = 0;
    }

    bool hasFlag(Flags value)
    {
        return (_flags & value) != Flags::none;
    }

    void setFlag(Flags value)
    {
        _flags |= value;
    }

    void resetFlag(Flags value)
    {
        _flags &= ~value;
    }

    State state()
    {
        return _state;
    }

    void state(State state)
    {
        _state = state;
    }

    // 0x00407218
    void startCursorDrag()
    {
        if (_cursorDragState == 0)
        {
            _cursorDragState = 1;
            auto cursor = Ui::getCursorPos();
            _cursorDragStart = cursor;
            _cursorDragRemainderX = 0.0f;
            _cursorDragRemainderY = 0.0f;

            _cursorDragRelative = Ui::setRelativeMouseMode(true);
            if (_cursorDragRelative)
            {
                SDL_GetRelativeMouseState(nullptr, nullptr);
            }
            else
            {
                Ui::hideCursor();
            }
        }
    }

    // 0x00407231
    void stopCursorDrag()
    {
        if (_cursorDragState != 0)
        {
            _cursorDragState = 0;
            if (_cursorDragRelative)
            {
                Ui::setRelativeMouseMode(false);
                _cursorDragRelative = false;
            }
#if !defined(OPENLOCO_PLATFORM_IOS)
            Ui::setCursorPos(_cursorDragStart.x, _cursorDragStart.y);
#endif
            Ui::showCursor();
        }
    }

    Ui::Point getNextDragOffset()
    {
        float deltaX = 0.0f;
        float deltaY = 0.0f;

        if (_cursorDragRelative)
        {
            SDL_GetRelativeMouseState(&deltaX, &deltaY);
        }
        else
        {
            const auto current = Ui::getCursorPos();
            deltaX = static_cast<float>(current.x - _cursorDragStart.x);
            deltaY = static_cast<float>(current.y - _cursorDragStart.y);

#if defined(OPENLOCO_PLATFORM_IOS)
            // Touch cannot warp: consume displacement once, rather than repeatedly
            // accumulating distance from the original contact on every frame.
            _cursorDragStart = current;
#else
            Ui::setCursorPos(_cursorDragStart.x, _cursorDragStart.y);
#endif
        }

        const auto scale = Config::get().scaleFactor;
        _cursorDragRemainderX += deltaX / scale;
        _cursorDragRemainderY += deltaY / scale;

        const auto offsetX = static_cast<int16_t>(_cursorDragRemainderX);
        const auto offsetY = static_cast<int16_t>(_cursorDragRemainderY);
        _cursorDragRemainderX -= offsetX;
        _cursorDragRemainderY -= offsetY;

        return { offsetX, offsetY };
    }

    // 0x004072EC
    bool processMessagesMini()
    {
#if defined(OPENLOCO_PLATFORM_IOS)
        Platform::pumpUiEvents();
        return !_exitRequested;
#else
        SDL_Event e;
        while (SDL_PollEvent(&e))
        {
            switch (e.type)
            {
                case SDL_EVENT_QUIT:
                    return false;
                case SDL_EVENT_WINDOW_MOVED:
                    Ui::windowPositionChanged(e.window.data1, e.window.data2);
                    break;
                case SDL_EVENT_WINDOW_RESIZED:
                case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED:
                case SDL_EVENT_WINDOW_DISPLAY_SCALE_CHANGED:
                    Ui::triggerResize();
                    break;
            }
        }
        return false;
#endif
    }

    bool processEvent(const SDL_Event& e)
    {
        if (_exitRequested)
        {
            return false;
        }
        switch (e.type)
        {
            case SDL_EVENT_QUIT:
                _exitRequested = true;
                return false;

            case SDL_EVENT_WINDOW_MOVED:
                Ui::windowPositionChanged(e.window.data1, e.window.data2);
                break;
            case SDL_EVENT_WINDOW_RESIZED:
            case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED:
            case SDL_EVENT_WINDOW_DISPLAY_SCALE_CHANGED:
                Ui::triggerResize();
                break;

            case SDL_EVENT_MOUSE_MOTION:
            {
                Ui::setTouchCursor(e.motion.which == SDL_TOUCH_MOUSEID ? std::optional(Ui::Point{ static_cast<int32_t>(e.motion.x), static_cast<int32_t>(e.motion.y) }) : std::nullopt);
                auto scaleFactor = Config::get().scaleFactor;
                auto x = static_cast<int32_t>(e.motion.x / scaleFactor);
                auto y = static_cast<int32_t>(e.motion.y / scaleFactor);
                auto xrel = static_cast<int32_t>(e.motion.xrel / scaleFactor);
                auto yrel = static_cast<int32_t>(e.motion.yrel / scaleFactor);
                moveMouse(x, y, xrel, yrel);
                break;
            }
            case SDL_EVENT_MOUSE_WHEEL:
                mouseWheel(e.wheel.y);
                break;
            case SDL_EVENT_MOUSE_BUTTON_DOWN:
            {
                auto scaleFactor = Config::get().scaleFactor;
                const auto x = static_cast<int32_t>(e.button.x / scaleFactor);
                const auto y = static_cast<int32_t>(e.button.y / scaleFactor);
                if (e.button.which == SDL_TOUCH_MOUSEID)
                {
                    Ui::setTouchCursor(Ui::Point{ static_cast<int32_t>(e.button.x), static_cast<int32_t>(e.button.y) });
                    moveMouse(x, y, 0, 0);
                }
                else
                {
                    Ui::setTouchCursor(std::nullopt);
                }
                setPendingMouseInputUpdate();
                switch (e.button.button)
                {
                    case SDL_BUTTON_LEFT:
                        enqueueMouseButton({ { x, y }, 1, e.button.which == SDL_TOUCH_MOUSEID });
                        break;
                    case SDL_BUTTON_RIGHT:
                        enqueueMouseButton({ { x, y }, 2, e.button.which == SDL_TOUCH_MOUSEID });
                        setRightMouseButtonDown(true);
                        break;
                }
                break;
            }
            case SDL_EVENT_MOUSE_BUTTON_UP:
            {
                auto scaleFactor = Config::get().scaleFactor;
                const auto x = static_cast<int32_t>(e.button.x / scaleFactor);
                const auto y = static_cast<int32_t>(e.button.y / scaleFactor);
                if (e.button.which == SDL_TOUCH_MOUSEID)
                {
                    Ui::setTouchCursor(Ui::Point{ static_cast<int32_t>(e.button.x), static_cast<int32_t>(e.button.y) });
                    moveMouse(x, y, 0, 0);
                }
                else
                {
                    Ui::setTouchCursor(std::nullopt);
                }
                setPendingMouseInputUpdate();
                switch (e.button.button)
                {
                    case SDL_BUTTON_LEFT:
                        enqueueMouseButton({ { x, y }, 3, e.button.which == SDL_TOUCH_MOUSEID });
                        break;
                    case SDL_BUTTON_RIGHT:
                        enqueueMouseButton({ { x, y }, 4, e.button.which == SDL_TOUCH_MOUSEID });
                        setRightMouseButtonDown(false);
                        break;
                }
                break;
            }
            case SDL_EVENT_KEY_DOWN:
            {
                auto keycode = e.key.key;

#if !(defined(__APPLE__) && defined(__MACH__))
                // Toggle fullscreen when ALT+RETURN is pressed
                if (keycode == SDLK_RETURN)
                {
                    if ((e.key.mod & SDL_KMOD_LALT) || (e.key.mod & SDL_KMOD_RALT))
                    {
                        Ui::toggleFullscreenDesktop();
                    }
                }
#endif

                handleKeyInput(keycode);
                break;
            }
            case SDL_EVENT_KEY_UP:
                break;
            case SDL_EVENT_TEXT_INPUT:
                enqueueText(e.text.text);
                break;

            case SDL_EVENT_DROP_FILE:
                Game::onDropFile(e.drop.data);
                break;
        }

        return !_exitRequested;
    }

    // 0x0040726D: desktop polling stays intact; UIKit delivers the same events
    // through processEvent and pumps its run loop only for legacy modal prompts.
    bool processMessages()
    {
#if defined(OPENLOCO_PLATFORM_IOS)
        Platform::pumpUiEvents();
#else
        SDL_Event event;
        while (SDL_PollEvent(&event))
        {
            if (!processEvent(event))
            {
                return false;
            }
        }
#endif
        readKeyboardState();
        return !_exitRequested;
    }
}
