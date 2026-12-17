#include "Viewport.hpp"
#include "Config.h"
#include "Graphics/Gfx.h"
#include "Graphics/ImageIds.h"
#include "Graphics/RenderTarget.h"
#include "Graphics/SoftwareDrawingEngine.h"
#include "Graphics/TextRenderer.h"
#include "Input.h"
#include "Localisation/FormatArguments.hpp"
#include "Localisation/Formatting.h"
#include "Map/MapSelection.h"
#include "Map/Tile.h"
#include "Map/TileManager.h"
#include "Paint/Paint.h"
#include "SceneManager.h"
#include "Ui/ViewportInteraction.h"
#include "Ui/Window.h"
#include "Ui/WindowManager.h"
#include "Ui/Windows/Construction/Construction.h"
#include "Vehicles/OrderManager.h"
#include "Vehicles/Orders.h"
#include "Vehicles/VehicleManager.h"
#include "World/CompanyManager.h"
#include "World/StationManager.h"
#include "World/TownManager.h"

#include <OpenLoco/Core/ParallelFor.hpp>
#include <algorithm>
#include <cmath>
#include <vector>
#if OPENLOCO_PARALLEL_PAINTING
#include <execution>
#endif

using namespace OpenLoco::World;

namespace OpenLoco::Ui
{
    int Viewport::getRotation() const
    {
        return WindowManager::getCurrentRotation(); // Eventually this should become a variable of the viewport
    }

    void Viewport::setRotation(int32_t value)
    {
        WindowManager::setCurrentRotation(value); // Eventually this should become a variable of the viewport
    }

    // 0x0045A0E7
    void Viewport::render(Gfx::DrawingContext& drawingCtx)
    {
        const auto rt = drawingCtx.currentRenderTarget();

        auto uiRect = rt.getUiRect();
        auto viewRect = getUiRect();

        if (!uiRect.intersects(viewRect))
        {
            return;
        }
        const auto rect = uiRect.intersection(viewRect);
        if (smoothScale == 1.0f)
        {
            paint(drawingCtx, rect);
            return;
        }
        const auto saved = *this;
        const float scale = smoothScale;
        const int left = x + static_cast<int>(std::floor((rect.left() - x) * scale));
        const int top = y + static_cast<int>(std::floor((rect.top() - y) * scale));
        const int right = x + static_cast<int>(std::ceil((rect.right() - x) * scale));
        const int bottom = y + static_cast<int>(std::ceil((rect.bottom() - y) * scale));
        const int sampleWidth = std::max(1, right - left), sampleHeight = std::max(1, bottom - top);
        static thread_local std::vector<uint8_t> pixels;
        pixels.assign(static_cast<size_t>(sampleWidth) * sampleHeight, 0);
        const Gfx::RenderTarget sample{ pixels.data(), left, top, sampleWidth, sampleHeight, 0 };
        width = std::max(1, static_cast<int>(width * scale));
        height = std::max(1, static_cast<int>(height * scale));
        smoothScale = 1.0f;
        drawingCtx.pushRenderTarget(sample);
        paint(drawingCtx, sample.getUiRect());
        drawingCtx.popRenderTarget();
        *this = saved;
        std::vector<int> sourceX(rect.width());
        for (int px = rect.left(); px < rect.right(); ++px)
        {
            sourceX[px - rect.left()] = std::clamp(x + static_cast<int>(std::floor((px - x) * scale)) - left, 0, sampleWidth - 1);
        }
        for (int py = rect.top(); py < rect.bottom(); ++py)
        {
            auto* dest = rt.bits + (py - rt.y) * (rt.width + rt.pitch) + rect.left() - rt.x;
            const int sy = std::clamp(y + static_cast<int>(std::floor((py - y) * scale)) - top, 0, sampleHeight - 1);
            for (int px = rect.left(); px < rect.right(); ++px)
            {
                *dest++ = pixels[static_cast<size_t>(sy) * sampleWidth + sourceX[px - rect.left()]];
            }
        }
    }

    // 0x0048DE97
    static void drawStationNames(Gfx::DrawingContext& drawingCtx, ZoomLevel zoom)
    {
        for (const auto& station : StationManager::stations())
        {
            if ((station.flags & StationFlags::flag_5) != StationFlags::none)
            {
                continue;
            }

            bool isHovered = (World::hasMapSelectionFlag(World::MapSelectionFlags::hoveringOverStation))
                && (station.id() == Input::getHoveredStationId());

            drawStationName(drawingCtx, station, zoom, isHovered);
        }
    }

    // 0x004977E5
    static void drawTownNames(Gfx::DrawingContext& drawingCtx, ZoomLevel zoom)
    {
        for (auto& town : TownManager::towns())
        {
            town.drawLabel(drawingCtx, zoom);
        }
    }

    // 0x00470A62
    static void drawRoutingNumbers(Gfx::DrawingContext& drawingCtx, ZoomLevel zoom)
    {
        if (!World::hasMapSelectionFlag(World::MapSelectionFlags::unk_04))
        {
            return;
        }

        const auto& rt = drawingCtx.currentRenderTarget();

        auto tr = Gfx::TextRenderer(drawingCtx);

        auto orderNum = 0;
        for (auto& orderFrame : Vehicles::OrderManager::displayFrames())
        {
            auto orderRing = Vehicles::OrderRingView(orderFrame.orderOffset);
            auto* order = orderRing.atIndex(0);
            if (!order || !order->hasFlags(Vehicles::OrderFlags::HasNumber))
            {
                continue;
            }
            orderNum++;
            if (!orderFrame.frame.contains(rt.getUiRect(), zoom))
            {
                continue;
            }
            auto res = Vehicles::OrderManager::generateOrderUiStringAndLoc(orderFrame.orderOffset, orderNum);
            auto& orderString = res.second;
            if (orderString.empty())
            {
                continue;
            }

            tr.setCurrentFont(Gfx::Font::medium_normal);

            auto point = Point(orderFrame.frame.left[zoom.index()] + 1, orderFrame.frame.top[zoom.index()]);
            tr.drawString(point, AdvancedColour(Colour::white).outline(), const_cast<char*>(orderString.c_str()));
        }
    }

    // 0x0045A1A4
    void Viewport::paint(Gfx::DrawingContext& drawingCtx, const Rect& rect)
    {
        const auto& rt = drawingCtx.currentRenderTarget();

        Paint::SessionOptions options{};
        if (hasFlags(ViewportFlags::seeThroughScenery | ViewportFlags::seeThroughTracks))
        {
            // TODO: unused
            options.foregroundCullHeight = viewHeight / 2 + viewY;
        }
        PaletteIndex_t fillColour = PaletteIndex::brown2;
        if (hasFlags(ViewportFlags::underground_view | ViewportFlags::flag_7 | ViewportFlags::flag_8))
        {
            fillColour = PaletteIndex::black0;
        }
        options.rotation = getRotation();
        options.viewFlags = flags;

        Gfx::RenderTarget zoomViewRt{};
        zoomViewRt.width = rect.width();
        zoomViewRt.height = rect.height();
        zoomViewRt.x = zoom.applyInversedTo(viewX) + (rect.left() - x);
        zoomViewRt.y = zoom.applyInversedTo(viewY) + (rect.top() - y);

        zoomViewRt.pitch = rt.width + rt.pitch - zoomViewRt.width;
        zoomViewRt.bits = rt.bits + (rect.left() - rt.x) + ((rect.top() - rt.y) * (rt.width + rt.pitch));

        // make sure, the compare operation is done in int32_t to avoid the loop becoming an infinite loop.
        // this as well as the [x += 32] in the loop causes signed integer overflow -> undefined behaviour.
        const auto columnWidth = zoom.applyInversedTo(32);
        auto rightBorder = zoomViewRt.x + zoomViewRt.width;
        // Floors to nearest column
        auto alignedX = zoomViewRt.x & ~(columnWidth - 1);

        // Drawing is performed in columns of 32 pixels (1 tile wide)
        sfl::small_vector<Gfx::RenderTarget, 512> columns;

        // Generate and sort columns.
        for (auto columnX = alignedX; columnX < rightBorder; columnX += columnWidth)
        {
            Gfx::RenderTarget columnRt = zoomViewRt;
            if (columnX >= columnRt.x)
            {
                auto leftPitch = columnX - columnRt.x;
                columnRt.width -= leftPitch;
                columnRt.pitch += leftPitch;
                columnRt.bits += leftPitch;
                columnRt.x = columnX;
            }
            auto columnRightX = columnX + columnWidth;
            auto paintRight = columnRt.x + columnRt.width;
            if (paintRight >= columnRightX)
            {
                auto rightPitch = paintRight - columnRightX;
                paintRight -= rightPitch;
                columnRt.pitch += rightPitch;
            }

            columnRt.width = paintRight - columnRt.x;

            columns.push_back(columnRt);
        }

        const auto renderColumn = [&](const auto& columnRt) {
            // TODO: This bypasses the interface currently, needs refactoring to create a new drawing context per thread.
            Gfx::SoftwareDrawingContext columnDrawingCtx;
            columnDrawingCtx.pushRenderTarget(columnRt);

            columnDrawingCtx.clear(fillColour);
            auto sess = Paint::PaintSession(columnRt, zoom, options);
            sess.generate();
            sess.arrangeStructs();
            sess.drawStructs(columnDrawingCtx);
            // Climate code used to draw here.

            if (!SceneManager::isTitleMode())
            {
                if (!options.hasFlags(ViewportFlags::hideStationNames))
                {
                    if (zoom <= Config::get().stationNamesMinScale)
                    {
                        drawStationNames(columnDrawingCtx, zoom);
                    }
                }
                if (!options.hasFlags(ViewportFlags::hideTownNames))
                {
                    drawTownNames(columnDrawingCtx, zoom);
                }
            }

            sess.drawStringStructs(columnDrawingCtx);
            drawRoutingNumbers(columnDrawingCtx, zoom);
        };
        const auto drawOverlays = [&] {
            // Coverage is a screen overlay, not a terrain paint entry. Draw it
            // once after all map columns have joined, independent of zoom or
            // the number of dirty columns on a high-resolution iPad display.
            Gfx::SoftwareDrawingContext overlay;
            overlay.pushRenderTarget(zoomViewRt);
            drawTouchCatchment(overlay, zoom);
            Ui::Windows::Construction::Construction::drawTouchRemovalSelection(overlay, zoom);
            Ui::Windows::Construction::Signal::drawTouchSelection(overlay, zoom);
        };
#if !OPENLOCO_PARALLEL_PAINTING
        if (Ui::isTouchInputEnabled() && columns.size() >= 16)
        {
            // libc++ on iOS has no parallel execution-policy backend. Use a
            // small persistent pool rather than painting the full map on one core.
            static Core::ParallelFor workers(std::min<unsigned>(3, std::thread::hardware_concurrency() > 1 ? std::thread::hardware_concurrency() - 1 : 0));
            workers.run(columns.size(), [&](size_t i) { renderColumn(columns[i]); });
            drawOverlays();
            return;
        }
#endif
#if OPENLOCO_PARALLEL_PAINTING
        std::for_each(std::execution::par, columns.begin(), columns.end(), renderColumn);
#else
        std::for_each(columns.begin(), columns.end(), renderColumn);
#endif
        drawOverlays();
    }

    // 0x004CA444
    viewport_pos Viewport::centre2dCoordinates(const Pos3& loc)
    {
        auto centre = World::gameToScreen(loc, getRotation());

        return { centre.x - viewWidth / 2, centre.y - viewHeight / 2 };
    }

    SavedViewSimple Viewport::toSavedView() const
    {
        SavedViewSimple result;
        const auto centre = getCentre();
        result.viewX = centre.x;
        result.viewY = centre.y;
        result.zoomLevel = static_cast<ZoomLevel>(zoom);
        result.rotation = getRotation();
        return result;
    }

    viewport_pos Viewport::getCentre() const
    {
        return { viewX + viewWidth / 2, viewY + viewHeight / 2 };
    }

    Point Viewport::getWindowCentre() const
    {
        return { x + width / 2, y + height / 2 };
    }

    // 0x0045F997
    Pos2 Viewport::getCentreMapPosition() const
    {
        const viewport_pos initialVPPos = getCentre();

        const auto rotation = getRotation();
        // Vanilla unrolled on rotation at this point

        auto result = viewportCoordToMapCoord(initialVPPos.x, initialVPPos.y, 0, rotation);
        for (auto i = 0; i < 6; i++)
        {
            const auto z = World::TileManager::getHeight(result);
            result = viewportCoordToMapCoord(initialVPPos.x, initialVPPos.y, z.landHeight, rotation);
        }

        return result;
    }

    std::optional<Pos2> Viewport::getCentreScreenMapPosition() const
    {
        auto* owner = WindowManager::findWindowForViewport(this);
        if (owner == nullptr)
        {
            return {};
        }

        auto res = Ui::ViewportInteraction::getSurfaceLocFromUi(getWindowCentre() + owner->position());
        if (!res)
        {
            return {};
        }
        return { res->first };
    }
}
