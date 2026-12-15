#pragma once
#include "Ui/Widget.h"

namespace OpenLoco::Gfx
{
    class DrawingContext;
}
namespace OpenLoco::Ui
{
    struct Window;
    namespace MobileLayout
    {
        void prepare(Window& window);
        void prepareTouch(Window& window);
        void restoreTouchLayout(Window& window);
        bool drawTouchScaled(Window& window, Gfx::DrawingContext& ctx);
        bool draw(Window& window, Gfx::DrawingContext& ctx);
        bool drawScroll(Window& window, Gfx::DrawingContext& ctx, uint32_t index);
        bool mouseUp(Window& window, WidgetIndex_t index, WidgetId id);
        bool dropdown(Window& window, WidgetId id, int16_t item);
        bool drawGraphFrame(Window& window, Gfx::DrawingContext& ctx);
    }
}
