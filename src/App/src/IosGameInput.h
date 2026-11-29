#pragma once

#include <cstdint>

namespace OpenLoco::Ios
{
    // SDL maintains touch-mouse coordinates. Preserve the chosen button for
    // the whole contact even if the native mode selector changes mid-drag.
    class TouchButton
    {
    public:
        uint8_t down(bool panMode)
        {
            if (_pressed == 0)
            {
                _pressed = panMode ? 3 : 1; // SDL right/left button identifiers.
            }
            return _pressed;
        }
        uint8_t up()
        {
            const auto previous = _pressed;
            _pressed = 0;
            return previous;
        }
        bool pressed() const { return _pressed != 0; }

    private:
        uint8_t _pressed = 0;
    };
}
