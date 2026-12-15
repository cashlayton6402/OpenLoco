#include "Ui/Widgets/CheckboxWidget.h"
#include "Graphics/Colour.h"
#include "Graphics/TextRenderer.h"
#include "Ui.h"
#include "Ui/Window.h"

namespace OpenLoco::Ui::Widgets
{
    static constexpr auto kCheckMarkSize = Ui::Size{ 10, 10 };
    static constexpr auto kLabelMarginLeft = 4;

    // 0x004CB00B
    static void drawCheckBox(Gfx::DrawingContext& drawingCtx, const Widget& widget, const WidgetState& widgetState)
    {
        drawingCtx.fillRectInset(
            Ui::Point{},
            kCheckMarkSize,
            widgetState.colour,
            widgetState.flags | Gfx::RectInsetFlags::borderInset | Gfx::RectInsetFlags::fillDarker);

        if (widgetState.activated)
        {
            auto tr = Gfx::TextRenderer(drawingCtx);
            static constexpr char strCheckmark[] = "\xAC";

            auto colour = widgetState.colour;
            if (widgetState.disabled)
            {
                colour = colour.inset();
            }

            tr.setCurrentFont(widget.font);
            tr.drawString(Ui::Point{}, colour.opaque(), strCheckmark);
        }
    }

    // 0x004CB080
    static void drawLabel(Gfx::DrawingContext& drawingCtx, const Widget& widget, const WidgetState& widgetState)
    {
        if (widget.content == Widget::kContentNull)
        {
            return;
        }

        auto colour = widgetState.colour;
        colour = colour.opaque();

        if (widgetState.disabled)
        {
            colour = colour.inset();
        }

        auto formatArgs = FormatArguments(widget.textArgs);

        auto tr = Gfx::TextRenderer(drawingCtx);
        tr.setCurrentFont(widget.font);

        const auto width = widget.width() - kCheckMarkSize.width - kLabelMarginLeft;
        tr.drawStringLeftClipped(Point{ kCheckMarkSize.width + kLabelMarginLeft, 0 }, width, colour, widget.text, formatArgs);
    }

    void Checkbox::draw(Gfx::DrawingContext& drawingCtx, const Widget& widget, const WidgetState& widgetState)
    {
        if (Ui::isTouchInputEnabled() && widget.height() >= 32)
        {
            const int side = std::min<int>(32, widget.height() - 4);
            const int y = (widget.height() - side) / 2;
            drawingCtx.fillRectInset({ 0, y }, { static_cast<uint16_t>(side), static_cast<uint16_t>(side) }, widgetState.colour, widgetState.flags | Gfx::RectInsetFlags::borderInset | Gfx::RectInsetFlags::fillDarker);
            if (widgetState.activated)
            {
                const auto ink = Colours::getShade(widgetState.disabled ? Colour::grey : Colour::black, 7);
                for (int i = 0; i < 7; ++i)
                {
                    drawingCtx.fillRect(5 + i, y + 14 + i, 7 + i, y + 16 + i, ink, Gfx::RectFlags::none);
                }
                for (int i = 0; i < 13; ++i)
                {
                    drawingCtx.fillRect(11 + i, y + 20 - i, 13 + i, y + 22 - i, ink, Gfx::RectFlags::none);
                }
            }
            auto tr = Gfx::TextRenderer(drawingCtx);
            tr.drawStringLeftClipped({ side + 8, (widget.height() - 10) / 2 }, widget.width() - side - 8, widgetState.colour.opaque(), widget.text, FormatArguments(widget.textArgs));
            return;
        }
        drawCheckBox(drawingCtx, widget, widgetState);
        drawLabel(drawingCtx, widget, widgetState);
    }
}
