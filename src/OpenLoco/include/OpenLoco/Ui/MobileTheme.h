#pragma once

#include "Config.h"
#include "Graphics/DrawingContext.h"
#include "Graphics/Gfx.h"
#include "Graphics/RenderTarget.h"
#include "Graphics/TextRenderer.h"
#include "Localisation/Formatting.h"
#include "Localisation/StringIds.h"
#include "Ui/Window.h"
#include <algorithm>
#include <array>
#include <cstdlib>
#include <limits>
#include <optional>
#include <vector>

namespace OpenLoco::Ui::MobileTheme
{
    inline void background(Gfx::DrawingContext& ctx, int left, int top, int width, int height)
    {
        const auto& config = Config::get();
        const auto colour = static_cast<Colour>(std::min<int>(30, config.mobileMenuColour));
        const int opacity = std::min<int>(100, config.mobileMenuOpacity);
        if (opacity == 0 || width <= 0 || height <= 0)
        {
            return;
        }
        const auto fill = Colours::getShade(colour, 5);
        if (opacity == 100)
        {
            ctx.fillRect(left, top, left + width - 1, top + height - 1, fill, Gfx::RectFlags::none);
            return;
        }

        // Blend in the engine's current indexed palette. A cached lookup keeps
        // the per-pixel work to one read/write and follows palette changes.
        static std::array<Gfx::PaletteEntry, 256> previous{};
        static std::array<uint8_t, 256> blend{};
        static int previousFill = -1, previousOpacity = -1;
        const auto palette = Gfx::getRgbaPalette();
        if (palette.size() < 256)
        {
            return;
        }
        const bool paletteChanged = !std::equal(previous.begin(), previous.end(), palette.begin(), [](const auto& a, const auto& b) { return a.r == b.r && a.g == b.g && a.b == b.b; });
        if (paletteChanged || previousFill != fill || previousOpacity != opacity)
        {
            std::copy_n(palette.begin(), 256, previous.begin());
            previousFill = fill;
            previousOpacity = opacity;
            const auto target = palette[fill];
            for (int i = 0; i < 256; ++i)
            {
                const int r = (palette[i].r * (100 - opacity) + target.r * opacity + 50) / 100;
                const int g = (palette[i].g * (100 - opacity) + target.g * opacity + 50) / 100;
                const int b = (palette[i].b * (100 - opacity) + target.b * opacity + 50) / 100;
                int best = std::numeric_limits<int>::max();
                for (int j = 1; j < 256; ++j)
                {
                    const int dr = r - palette[j].r, dg = g - palette[j].g, db = b - palette[j].b;
                    const int distance = dr * dr + dg * dg + db * db;
                    if (distance < best)
                    {
                        best = distance;
                        blend[i] = static_cast<uint8_t>(j);
                    }
                }
            }
        }
        const auto& rt = ctx.currentRenderTarget();
        const int right = std::min(left + width, rt.x + rt.width), bottom = std::min(top + height, rt.y + rt.height);
        left = std::max(left, rt.x);
        top = std::max(top, rt.y);
        if (right <= left || bottom <= top)
        {
            return;
        }
        for (int y = top; y < bottom; ++y)
        {
            auto* pixel = rt.bits + (y - rt.y) * (rt.width + rt.pitch) + (left - rt.x);
            for (int x = left; x < right; ++x, ++pixel)
            {
                *pixel = blend[*pixel];
            }
        }
    }

    inline bool darkInk([[maybe_unused]] Gfx::DrawingContext& ctx, [[maybe_unused]] Point point)
    {
        const auto palette = Gfx::getRgbaPalette();
        if (palette.size() < 256)
        {
            return false;
        }
        // Use the selected surface colour, never a previously drawn glyph or map pixel.
        // Dirty-region clipping must not change the colour of half a price label.
        const auto pixel = Colours::getShade(static_cast<Colour>(std::min<int>(30, Config::get().mobileMenuColour)), 5);
        const auto rgb = palette[pixel];
        return 299 * rgb.r + 587 * rgb.g + 114 * rgb.b > 170000;
    }

    inline void readableColours(char* buffer, bool dark = false)
    {
        // Formatted strings may contain image IDs with embedded zero bytes.
        // Walk control-code arguments rather than treating them as characters.
        for (auto* p = reinterpret_cast<uint8_t*>(buffer); *p; ++p)
        {
            const auto code = *p;
            if (code >= ControlCodes::oneArgBegin && code < ControlCodes::oneArgEnd)
            {
                ++p;
            }
            else if (code >= ControlCodes::twoArgBegin && code < ControlCodes::twoArgEnd)
            {
                p += 2;
            }
            else if (code >= ControlCodes::fourArgBegin && code < ControlCodes::fourArgEnd)
            {
                p += 4;
            }
            else if (code == ControlCodes::Colour::black || code == ControlCodes::Colour::white)
            {
                *p = dark ? ControlCodes::Colour::black : ControlCodes::Colour::white;
            }
            else if (code == ControlCodes::windowColour1 || code == ControlCodes::windowColour2 || code == ControlCodes::windowColour3 || code == ControlCodes::Colour::yellow)
            {
                *p = dark ? ControlCodes::Colour::black : ControlCodes::Colour::yellow;
            }
            else if (code >= ControlCodes::Font::small && code <= ControlCodes::Font::regular)
            {
                *p = ControlCodes::Font::bold;
            }
        }
    }

    inline void text(Gfx::DrawingContext& ctx, Point point, int width, StringId id, FormatArgumentsView args = {}, Colour colour = Colour::white, std::optional<bool> darkOverride = std::nullopt)
    {
        char buffer[1024];
        StringManager::formatString(buffer, std::size(buffer), id, args);
        const bool dark = darkOverride.value_or(darkInk(ctx, point));
        readableColours(buffer, dark);
        const int w = std::max(1, width / 2), h = 12;
        std::vector<uint8_t> pixels(static_cast<size_t>(w) * h, 0);
        std::vector<uint8_t> mask(static_cast<size_t>(w) * h, 255);
        const Gfx::RenderTarget target{ pixels.data(), 0, 0, w, h, 0 };
        ctx.pushRenderTarget(target);
        Gfx::TextRenderer tr(ctx);
        tr.setCurrentFont(Gfx::Font::medium_bold);
        tr.clipString(w, buffer);
        char styled[1025];
        styled[0] = dark && (colour == Colour::white || colour == Colour::yellow) ? ControlCodes::Colour::black : colour == Colour::yellow ? ControlCodes::Colour::yellow
            : colour == Colour::red                                                                                                        ? ControlCodes::Colour::red
            : colour == Colour::green                                                                                                      ? ControlCodes::Colour::green
                                                                                                                                           : ControlCodes::Colour::white;
        StringManager::locoStrcpy(styled + 1, buffer);
        tr.drawString({ 0, 0 }, Colour::white, styled);
        ctx.popRenderTarget();
        const Gfx::RenderTarget maskTarget{ mask.data(), 0, 0, w, h, 0 };
        ctx.pushRenderTarget(maskTarget);
        tr.drawString({ 0, 0 }, Colour::white, styled);
        ctx.popRenderTarget();
        for (int y = 0; y < h; ++y)
        {
            for (int x = 0; x < w;)
            {
                const auto pixel = pixels[static_cast<size_t>(y) * w + x];
                const int start = x++;
                const bool drawn = pixel == mask[static_cast<size_t>(y) * w + start];
                while (x < w && pixels[static_cast<size_t>(y) * w + x] == pixel && (pixels[static_cast<size_t>(y) * w + x] == mask[static_cast<size_t>(y) * w + x]) == drawn)
                {
                    ++x;
                }
                if (drawn)
                {
                    ctx.fillRect(point.x + start * 2, point.y + y * 2, point.x + x * 2 - 1, point.y + y * 2 + 1, pixel, Gfx::RectFlags::none);
                }
            }
        }
    }

    inline void hudText(Gfx::DrawingContext& ctx, Point point, int width, StringId id, FormatArgumentsView args = {}, Colour colour = Colour::white)
    {
        text(ctx, point, width, id, args, colour, false);
    }

    inline Point wrappedText(Gfx::DrawingContext& ctx, Point point, int width, int height, StringId id, FormatArgumentsView args = {}, Colour colour = Colour::white)
    {
        char buffer[2048];
        StringManager::formatString(buffer, std::size(buffer), id, args);
        const auto [lineWidth, breaks] = Gfx::TextRenderer::wrapString(Gfx::Font::medium_bold, buffer, std::max(1, width / 2));
        auto* line = buffer;
        const int bottom = point.y + height;
        for (int i = 0; i <= breaks && point.y + 24 <= bottom; ++i)
        {
            StringManager::locoStrcpy(StringManager::getBufferString(StringIds::buffer_2039), line);
            text(ctx, point, width, StringIds::buffer_2039, {}, colour);
            line += StringManager::locoStrlen(line) + 1;
            point.y += 26;
        }
        return point;
    }

    inline void plusMinus(Gfx::DrawingContext& ctx, Point centre, bool plus, bool enabled = true)
    {
        const auto gold = Colours::getShade(enabled ? Colour::yellow : Colour::grey, 7);
        ctx.fillRect(centre.x - 15, centre.y - 4, centre.x + 15, centre.y + 4, gold, Gfx::RectFlags::none);
        if (plus)
        {
            ctx.fillRect(centre.x - 4, centre.y - 15, centre.x + 4, centre.y + 15, gold, Gfx::RectFlags::none);
        }
    }

    inline void panel(Gfx::DrawingContext& ctx, int left, int top, int width, int height, StringId title, FormatArgumentsView args = {})
    {
        background(ctx, left, top, width, height);
        ctx.drawRectInset(left, top, width, height, Colour::grey, Gfx::RectInsetFlags::fillNone);
        ctx.fillRectInset(left, top, left + width - 1, top + 27, Colour::grey, Gfx::RectInsetFlags::none);
        char buffer[1024];
        StringManager::formatString(buffer, std::size(buffer), title, args);
        Gfx::TextRenderer tr(ctx);
        tr.setCurrentFont(Gfx::Font::medium_bold);
        const int textWidth = std::min(width - 16, static_cast<int>(tr.getStringWidth(buffer)) * 2);
        text(ctx, { left + (width - textWidth) / 2, top + 3 }, textWidth + 1, title, args, Colour::white, false);
    }

    inline void button(Gfx::DrawingContext& ctx, const Widget& widget, bool selected = false, bool disabled = false)
    {
        const auto colour = disabled ? Colour::grey : selected ? Colour::darkBlue
                                                               : Colour::grey;
        // Small stepped corners retain crisp edges in the palette renderer.
        for (int y = widget.top; y <= widget.bottom; ++y)
        {
            const int edge = std::min(y - widget.top, widget.bottom - y);
            const int inset = edge < 2 ? 7 : edge < 4 ? 3
                                                      : 1;
            const auto shade = edge < 2 ? 8 : y < widget.top + widget.height() / 2 ? 6
                                                                                   : 4;
            ctx.fillRect(widget.left + inset, y, widget.right - inset, y, Colours::getShade(colour, shade), Gfx::RectFlags::none);
        }
        ctx.drawRectInset(widget.left + 4, widget.top + 4, widget.width() - 8, widget.height() - 8, colour, Gfx::RectInsetFlags::fillNone);
    }

    inline void diamond(Gfx::DrawingContext& ctx, Point centre, int radius, Colour colour)
    {
        for (int y = -radius; y <= radius; ++y)
        {
            const int halfWidth = radius - std::abs(y);
            ctx.fillRect(centre.x - halfWidth, centre.y + y, centre.x + halfWidth, centre.y + y, Colours::getShade(colour, 7), Gfx::RectFlags::none);
        }
    }

    inline void verticalArrow(Gfx::DrawingContext& ctx, Point centre, bool up, Colour colour)
    {
        const auto palette = Colours::getShade(colour, 7);
        ctx.fillRect(centre.x - 4, centre.y - 12, centre.x + 4, centre.y + 12, palette, Gfx::RectFlags::none);
        for (int i = 0; i < 13; ++i)
        {
            const int y = centre.y + (up ? -14 + i : 14 - i);
            ctx.fillRect(centre.x - i, y, centre.x + i, y, palette, Gfx::RectFlags::none);
        }
    }

    // Reuse loaded game artwork at touch-control size. Nothing is extracted
    // from the reference screenshots or written into the app's asset bundle.
    inline void sprite(Gfx::DrawingContext& ctx, Point centre, uint32_t image, int maxWidth = 54, int maxHeight = 54, bool remapButtonFace = false, bool mirrored = false)
    {
        const auto destination = ctx.currentRenderTarget();
        if (!destination.getUiRect().intersects(Ui::Rect(centre.x - maxWidth / 2 - 1, centre.y - maxHeight / 2 - 1, maxWidth + 2, maxHeight + 2)))
        {
            return;
        }
        const auto* element = Gfx::getG1Element(ImageId::fromUInt32(image).getIndex());
        if (!element || element->width <= 0 || element->height <= 0 || element->width > 512 || element->height > 512)
        {
            return;
        }
        const int w = element->width, h = element->height;
        static thread_local std::vector<uint8_t> bits;
        bits.assign(static_cast<size_t>(w) * h, 0);
        const Gfx::RenderTarget target{ bits.data(), 0, 0, w, h, 0 };
        ctx.pushRenderTarget(target);
        if (remapButtonFace)
        {
            // These legacy glyphs use the primary-colour ramp for their button
            // face. Leaving it unremapped displays the palette's white placeholders.
            image = ImageId::fromUInt32(image).withPrimary(Colour::grey).toUInt32();
        }
        ctx.drawImage(ZoomLevel::full, -element->xOffset, -element->yOffset, image);
        ctx.popRenderTarget();
        int minX = w, minY = h, maxX = -1, maxY = -1;
        for (int y = 0; y < h; ++y)
        {
            for (int x = 0; x < w; ++x)
            {
                if (bits[static_cast<size_t>(y) * w + x] != 0)
                {
                    minX = std::min(minX, x);
                    minY = std::min(minY, y);
                    maxX = std::max(maxX, x);
                    maxY = std::max(maxY, y);
                }
            }
        }
        if (maxX < minX || maxY < minY)
        {
            return;
        }
        const int contentWidth = maxX - minX + 1, contentHeight = maxY - minY + 1;
        const int scale = std::max(1, std::min(maxWidth * 100 / contentWidth, maxHeight * 100 / contentHeight));
        const int outWidth = std::max(1, contentWidth * scale / 100), outHeight = std::max(1, contentHeight * scale / 100);
        const int left = centre.x - outWidth / 2, top = centre.y - outHeight / 2;
        {
            const int beginX = std::max<int>(left, destination.x), endX = std::min<int>(left + outWidth, destination.x + destination.width);
            const int beginY = std::max<int>(top, destination.y), endY = std::min<int>(top + outHeight, destination.y + destination.height);
            if (beginX >= endX || beginY >= endY)
            {
                return;
            }
            std::vector<int> columns(endX - beginX);
            for (int x = beginX; x < endX; ++x)
            {
                columns[x - beginX] = minX + ((x - left + 1) * contentWidth - 1) / outWidth;
                if (mirrored)
                {
                    columns[x - beginX] = maxX - (columns[x - beginX] - minX);
                }
            }
            for (int y = beginY; y < endY; ++y)
            {
                const int sourceY = minY + ((y - top + 1) * contentHeight - 1) / outHeight;
                auto* output = destination.bits + (y - destination.y) * (destination.width + destination.pitch) + beginX - destination.x;
                const auto* source = bits.data() + static_cast<size_t>(sourceY) * w;
                for (int x = beginX; x < endX; ++x)
                {
                    const auto colour = source[columns[x - beginX]];
                    if (colour)
                    {
                        *output = colour;
                    }
                    ++output;
                }
            }
            return;
        }
    }
}
