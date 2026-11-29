#pragma once

#include <array>
#include <cmath>
#include <cstdint>
#include <optional>
#include <vector>

namespace OpenLoco::Ios
{
    struct TouchPoint
    {
        float x = 0, y = 0;
    };
    enum class TouchActionType
    {
        tap,
        dragBegin,
        dragMove,
        dragEnd,
        pinch,
        cancel
    };
    struct TouchAction
    {
        TouchActionType type;
        TouchPoint point;
        TouchPoint delta{};
        float scale = 1;
    };

    // Defer clicks until the contact is classified: dragging and pinching must
    // not first select/build something at their starting location.
    class TouchGestures
    {
    public:
        bool active() const { return _fingers[0].active || _fingers[1].active; }
        void reset() { *this = {}; }
        std::vector<TouchAction> down(uint64_t id, TouchPoint point)
        {
            if (find(id) != nullptr)
            {
                return {};
            }
            if (!active())
            {
                _start = point;
                _dragging = _multi = false;
            }
            for (auto& finger : _fingers)
            {
                if (!finger.active)
                {
                    finger = { id, point, true };
                    if (_fingers[0].active && _fingers[1].active)
                    {
                        _multi = true;
                        return { { TouchActionType::cancel, point } };
                    }
                    break;
                }
            }
            return {};
        }
        std::vector<TouchAction> move(uint64_t id, TouchPoint point)
        {
            auto* finger = find(id);
            if (finger == nullptr)
            {
                return {};
            }
            const auto previous = finger->point;
            if (previous.x == point.x && previous.y == point.y)
            {
                return {};
            }
            const auto oldDistance = distance(_fingers[0].point, _fingers[1].point);
            finger->point = point;
            if (_multi)
            {
                if (!_fingers[0].active || !_fingers[1].active)
                {
                    return {};
                }
                const auto newDistance = distance(_fingers[0].point, _fingers[1].point);
                const TouchPoint centre{ (_fingers[0].point.x + _fingers[1].point.x) / 2, (_fingers[0].point.y + _fingers[1].point.y) / 2 };
                if (oldDistance < 8 || newDistance < 8)
                {
                    return {};
                }
                return { { TouchActionType::pinch, centre, {}, newDistance / oldDistance } };
            }
            if (!_dragging && distance(_start, point) >= 8)
            {
                _dragging = true;
                return { { TouchActionType::dragBegin, _start }, { TouchActionType::dragMove, point, { point.x - _start.x, point.y - _start.y } } };
            }
            if (_dragging)
            {
                return { { TouchActionType::dragMove, point, { point.x - previous.x, point.y - previous.y } } };
            }
            return {};
        }
        std::vector<TouchAction> up(uint64_t id, TouchPoint point)
        {
            auto* finger = find(id);
            if (finger == nullptr)
            {
                return {};
            }
            auto result = move(id, point); // Finger-up may contain coalesced motion.
            finger->active = false;
            if (!_multi)
            {
                result.push_back({ _dragging ? TouchActionType::dragEnd : TouchActionType::tap, _dragging ? point : _start });
            }
            return result;
        }

    private:
        struct Finger
        {
            uint64_t id = 0;
            TouchPoint point{};
            bool active = false;
        };
        std::array<Finger, 2> _fingers{};
        TouchPoint _start{};
        bool _dragging = false, _multi = false;
        Finger* find(uint64_t id)
        {
            for (auto& finger : _fingers)
            {
                if (finger.active && finger.id == id)
                {
                    return &finger;
                }
            }
            return nullptr;
        }
        static float distance(TouchPoint a, TouchPoint b) { return std::hypot(a.x - b.x, a.y - b.y); }
    };

    class TouchPlacement
    {
    public:
        std::optional<TouchPoint> preview() const { return _point; }
        bool tap(TouchPoint point, uint64_t specification, uint64_t location = 0)
        {
            const bool confirm = _point && _specification == specification && _location == location && std::hypot(point.x - _point->x, point.y - _point->y) <= 12;
            _point = confirm ? std::nullopt : std::optional(point);
            _specification = specification;
            _location = location;
            return confirm;
        }
        void reset() { _point.reset(); }

    private:
        std::optional<TouchPoint> _point;
        uint64_t _specification = 0;
        uint64_t _location = 0;
    };
}
