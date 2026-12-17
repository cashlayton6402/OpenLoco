#include "Audio/Audio.h"
#include "GameCommands/GameCommands.h"
#include "GameCommands/Track/CreateSignalsAuto.h"
#include "GameCommands/Track/RemoveSignalsAuto.h"
#include "Graphics/ImageIds.h"
#include "Graphics/RenderTarget.h"
#include "Graphics/TextRenderer.h"
#include "Input.h"
#include "Localisation/FormatArguments.hpp"
#include "Localisation/StringIds.h"
#include "Map/SignalElement.h"
#include "Map/Tile.h"
#include "Map/TileElementEntry.h"
#include "Map/TileManager.h"
#include "Map/Track/TrackData.h"
#include "Map/TrackElement.h"
#include "Objects/ObjectManager.h"
#include "Objects/TrackObject.h"
#include "Objects/TrainSignalObject.h"
#include "Scenario/ScenarioConstruction.h"
#include "Ui.h"
#include "Ui/Dropdown.h"
#include "Ui/ToolManager.h"
#include "Ui/ViewportInteraction.h"
#include "Ui/Widget.h"
#include "Ui/Widgets/CheckboxWidget.h"
#include "Ui/Widgets/DropdownWidget.h"
#include "Ui/Widgets/ImageButtonWidget.h"
#include "Ui/Widgets/LabelWidget.h"
#include "Ui/Widgets/StepperWidget.h"
#include "Ui/Windows/Construction/Construction.h"
#include <OpenLoco/Math/Vector.hpp>

using namespace OpenLoco::World;
using namespace OpenLoco::World::TileManager;

namespace OpenLoco::Ui::Windows::Construction::Signal
{
    constexpr int32_t kWidth = 156;
    constexpr int32_t kHeight = 222;
    constexpr int32_t kSpacing = 4;
    constexpr int32_t kImageButtonSize = 40;
    constexpr int32_t kStepperWidth = 48;

    static constexpr auto widgets = makeWidgets(
        Common::makeCommonWidgets(kWidth, kHeight, StringIds::stringid_2),
        Widgets::dropdownWidgets(Widx::kSignal, Widx::kSignalDropdown, { kSpacing, 45 }, { kWidth - (kSpacing * 2), 12 }, WindowColour::secondary, Widget::kContentNull, StringIds::tooltip_select_signal_type),
        Widgets::ImageButton(Widx::kBothDirections, { ((kWidth - (kSpacing * 2)) / 2) - kSpacing - kImageButtonSize, 110 }, { kImageButtonSize, kImageButtonSize }, WindowColour::secondary, Widget::kContentNull, StringIds::tooltip_signal_both_directions),
        Widgets::ImageButton(Widx::kSingleDirection, { ((kWidth - (kSpacing * 2)) / 2) + kSpacing, 110 }, { kImageButtonSize, kImageButtonSize }, WindowColour::secondary, Widget::kContentNull, StringIds::tooltip_signal_single_direction),
        Widgets::Checkbox(Widx::kAutoMode, { kSpacing, 166 }, { kWidth - (kSpacing * 2), 12 }, WindowColour::secondary, StringIds::signal_placement_repeat, StringIds::signal_placement_repeat_tooltip),
        Widgets::Label(Widx::kStepLabel, { kSpacing, 182 }, { kWidth - (kSpacing * 2), 13 }, WindowColour::secondary, ContentAlign::left, StringIds::signal_placement_step_size),
        Widgets::stepperWidgets(Widx::kStepValue, Widx::kStepDecrease, Widx::kStepIncrease, { kWidth - kSpacing - kStepperWidth, 182 }, { kStepperWidth, 12 }, WindowColour::secondary, StringIds::uint16_raw, StringIds::tooltip_select_signal_type)
        // cost of signal placement is drawn at the bottom of the window as the last widget

    );

    std::span<const Widget> getWidgets()
    {
        return widgets;
    }

    WindowEventList events;
    static std::optional<GameCommands::SignalsPlacementAutoArgs> _touchSignalTarget;

    // 0x0049E64E
    static void onMouseUp(Window& self, WidgetIndex_t widgetIndex, [[maybe_unused]] const WidgetId id)
    {
        switch (id)
        {
            case Common::Widx::kCloseButton:
                WindowManager::close(&self);
                break;

            case Common::Widx::kTabConstruction:
            case Common::Widx::kTabOverhead:
            case Common::Widx::kTabSignal:
            case Common::Widx::kTabStation:
                Common::switchTab(self, widgetIndex);
                break;

            case Widx::kAutoMode:
                auto& cState = getConstructionState();
                cState.repeatedSignalMode = !cState.repeatedSignalMode;
                self.invalidate();
                break;
        }
    }

    // 0x0049E669
    static void onMouseDown(Window& self, WidgetIndex_t widgetIndex, [[maybe_unused]] const WidgetId id)
    {
        auto& cState = getConstructionState();
        switch (id)
        {
            case Widx::kSignalDropdown:
            {
                uint8_t signalCount = 0;
                while (cState.signalList[signalCount] != 0xFF)
                {
                    signalCount++;
                }

                auto widget = self.widgets[widx::signal];
                auto xPos = widget.left + self.x;
                auto yPos = widget.top + self.y;
                auto width = widget.width() + 2;
                auto height = widget.height();

                Dropdown::show(xPos, yPos, width, height, self.getColour(WindowColour::secondary), signalCount, (1 << 7));

                for (auto signalIndex = 0; signalIndex < signalCount; signalIndex++)
                {
                    auto signal = cState.signalList[signalIndex];
                    if (signal == cState.lastSelectedSignal)
                    {
                        Dropdown::setHighlightedItem(signalIndex);
                    }

                    auto trainSignalObj = ObjectManager::get<TrainSignalObject>(signal);

                    Dropdown::add(signalIndex, trainSignalObj->name);
                }
                break;
            }

            case Widx::kBothDirections:
            {
                if (Ui::isMobileUi())
                {
                    self.mobilePage = 0;
                }
                cState.isSignalBothDirections = 1;
                ToolManager::toolCancel();
                ToolManager::toolSet(self, widgetIndex, CursorId::placeSignal);
                break;
            }

            case Widx::kSingleDirection:
            {
                if (Ui::isMobileUi())
                {
                    self.mobilePage = 1;
                }
                cState.isSignalBothDirections = 0;
                ToolManager::toolCancel();
                ToolManager::toolSet(self, widgetIndex, CursorId::placeSignal);
                break;
            }

            case Widx::kStepDecrease:
            {
                cState.signalPlacementStepSize = std::max<uint8_t>(1, cState.signalPlacementStepSize - 1);
                self.invalidate();

                break;
            }

            case Widx::kStepIncrease:
            {
                cState.signalPlacementStepSize = std::min<uint8_t>(kMaxSignalPlacementStepSize, cState.signalPlacementStepSize + 1);
                self.invalidate();
                break;
            }
        }
    }

    // 0x0049E67C
    static void onDropdown(Window& self, [[maybe_unused]] WidgetIndex_t widgetIndex, const WidgetId id, int16_t itemIndex)
    {
        if (id != Widx::kSignalDropdown)
        {
            return;
        }

        auto& cState = getConstructionState();
        if (itemIndex != -1)
        {
            removeConstructionGhosts();
            cState.lastSelectedSignal = cState.signalList[itemIndex];
            Scenario::getConstruction().signals[cState.trackType] = cState.signalList[itemIndex];
            self.invalidate();
        }
    }

    // 0x0049E76F
    static void onTick(Window& self)
    {
        Common::onTick(self, GhostVisibilityFlags::signal);
    }

    // 0x004A417A
    // false for left, true for right
    static bool getSide(const World::Pos3& loc, const Point& mousePos, const TrackElement& elTrack, const Viewport& viewport)
    {
        Common::setNextAndPreviousTrackTile(elTrack, loc);

        const bool isCloserToNext = Common::isPointCloserToNextOrPreviousTile(mousePos, viewport);

        return isCloserToNext;
    }

    static std::optional<GameCommands::SignalsPlacementAutoArgs> getSignalPlacementArgsFromCursor(const int16_t x, const int16_t y, const bool isBothDirectons)
    {
        auto [interaction, viewport] = ViewportInteraction::getMapCoordinatesFromPos(x, y, ~(ViewportInteraction::InteractionItemFlags::track));
        if (interaction.type != ViewportInteraction::InteractionItem::track)
        {
            return std::nullopt;
        }

        auto* elTrack = reinterpret_cast<World::TileElementEntry*>(interaction.object)->as<TrackElement>();
        if (elTrack == nullptr)
        {
            return std::nullopt;
        }

        auto& cState = getConstructionState();

        GameCommands::SignalsPlacementAutoArgs args;
        args.type = cState.lastSelectedSignal;
        args.pos = World::Pos3(interaction.pos.x, interaction.pos.y, elTrack->baseHeight());
        args.rotation = elTrack->rotation();
        args.trackId = elTrack->trackId();
        args.index = elTrack->sequenceIndex();
        args.trackObjType = elTrack->trackObjectId();
        args.step = cState.repeatedSignalMode ? cState.signalPlacementStepSize : 0;

        if (isBothDirectons)
        {
            args.sides = 0xC000;
        }
        else
        {
            args.sides = getSide(args.pos, { x, y }, *elTrack, *viewport) ? 0x4000 : 0x8000;
            if (Ui::isMobileUi())
            {
                if (const auto* window = WindowManager::find(WindowType::construction); window && window->mobilePage != 0)
                {
                    args.sides = window->mobilePage == 2 ? 0x4000 : 0x8000;
                }
            }
        }

        return { args };
    }

    static uint32_t placeSignalGhost(const GameCommands::SignalsPlacementAutoArgs& args)
    {
        auto res = GameCommands::doCommand(args, GameCommands::Flags::apply | GameCommands::Flags::preventBuildingClearing | GameCommands::Flags::noErrorWindow | GameCommands::Flags::noPayment | GameCommands::Flags::ghost);
        if (res != GameCommands::kFailure)
        {
            Common::setGhostVisibilityFlag(GhostVisibilityFlags::signal);

            auto& cState = getConstructionState();
            cState.signalGhostPos = args.pos;
            cState.signalGhostRotation = args.rotation;
            cState.signalGhostTrackId = args.trackId;
            cState.signalGhostTileIndex = args.index;
            cState.signalGhostSides = args.sides;
            cState.signalGhostTrackObjId = args.trackObjType;
            cState.signalGhostStep = args.step;
        }
        return res;
    }

    // 0x0049FEF6
    void removeSignalGhost()
    {
        if (Common::hasGhostVisibilityFlag(GhostVisibilityFlags::signal))
        {
            auto& cState = getConstructionState();

            GameCommands::SignalsRemovalAutoArgs args;
            args.pos = cState.signalGhostPos;
            args.rotation = cState.signalGhostRotation;
            args.trackId = cState.signalGhostTrackId;
            args.index = cState.signalGhostTileIndex;
            args.flags = cState.signalGhostSides;
            args.trackObjType = cState.signalGhostTrackObjId;
            args.step = cState.signalGhostStep;
            GameCommands::doCommand(args, GameCommands::Flags::apply | GameCommands::Flags::noErrorWindow | GameCommands::Flags::noPayment | GameCommands::Flags::ghost);

            Common::unsetGhostVisibilityFlag(GhostVisibilityFlags::signal);
        }
    }

    // 0x0049E745
    static void onToolUpdate(Window& self, const WidgetIndex_t widgetIndex, [[maybe_unused]] const WidgetId id, const int16_t x, const int16_t y)
    {
        if (widgetIndex != widx::single_direction && widgetIndex != widx::both_directions)
        {
            return;
        }

        const bool isBothDirections = widgetIndex == widx::both_directions;

        auto& cState = getConstructionState();

        auto placementArgs = getSignalPlacementArgsFromCursor(x, y, isBothDirections);
        if (!placementArgs || (placementArgs->trackObjType != cState.trackType))
        {
            _touchSignalTarget.reset();
            removeConstructionGhosts();
            if (cState.signalCost != GameCommands::kFailure)
            {
                cState.signalCost = GameCommands::kFailure;
                self.invalidate();
            }
            return;
        }

        _touchSignalTarget = placementArgs;
        if (Common::hasGhostVisibilityFlag(GhostVisibilityFlags::signal))
        {
            if (cState.signalGhostPos == placementArgs->pos
                && cState.signalGhostRotation == placementArgs->rotation
                && cState.signalGhostTrackId == placementArgs->trackId
                && cState.signalGhostTileIndex == placementArgs->index
                && cState.signalGhostSides == placementArgs->sides
                && cState.signalGhostTrackObjId == placementArgs->trackObjType
                && cState.signalGhostStep == placementArgs->step)
            {
                return;
            }
        }

        removeConstructionGhosts();

        auto cost = placeSignalGhost(*placementArgs);
        if (cost != cState.signalCost)
        {
            cState.signalCost = cost;
            self.invalidate();
        }
    }

    // 0x0049E75A
    static void onToolUp([[maybe_unused]] Window& self, const WidgetIndex_t widgetIndex, [[maybe_unused]] const WidgetId id, const int16_t x, const int16_t y)
    {
        if (widgetIndex != widx::single_direction && widgetIndex != widx::both_directions)
        {
            return;
        }

        removeConstructionGhosts();

        const bool isBothDirections = widgetIndex == widx::both_directions;
        auto& cState = getConstructionState();

        auto args = getSignalPlacementArgsFromCursor(x, y, isBothDirections);
        if (!args)
        {
            return;
        }

        const auto errorTitle = isBothDirections || cState.repeatedSignalMode ? StringIds::cant_build_signals_here : StringIds::cant_build_signal_here;
        if (args->trackObjType != cState.trackType)
        {
            Error::open(errorTitle, StringIds::wrong_type_of_track_road);
            return;
        }

        GameCommands::setErrorTitle(errorTitle);
        auto res = GameCommands::doCommand(*args, GameCommands::Flags::apply);
        if (res == GameCommands::kFailure)
        {
            return;
        }

        Audio::playSound(Audio::SoundId::construct, Audio::ChannelId::effects, GameCommands::getPosition());
    }

    void clearTouchSelection() { _touchSignalTarget.reset(); }

    std::optional<StringId> selectedSignalName()
    {
        if (!_touchSignalTarget)
        {
            return std::nullopt;
        }
        const auto& target = *_touchSignalTarget;
        for (const auto& entry : TileManager::get(target.pos))
        {
            const auto* track = entry.as<TrackElement>();
            if (!track || track->isGhost() || !track->hasSignal() || track->baseHeight() != target.pos.z
                || track->rotation() != target.rotation || track->trackId() != target.trackId || track->sequenceIndex() != target.index
                || track->trackObjectId() != target.trackObjType)
            {
                continue;
            }
            const auto* signal = entry.next()->as<SignalElement>();
            if (!signal)
            {
                continue;
            }
            if (signal->getLeft().hasSignal() && !signal->isLeftGhost())
            {
                return ObjectManager::get<TrainSignalObject>(signal->getLeft().signalObjectId())->name;
            }
            if (signal->getRight().hasSignal() && !signal->isRightGhost())
            {
                return ObjectManager::get<TrainSignalObject>(signal->getRight().signalObjectId())->name;
            }
        }
        return std::nullopt;
    }

    void drawTouchSelection(Gfx::DrawingContext& ctx, ZoomLevel zoom)
    {
        const auto* window = WindowManager::find(WindowType::construction);
        if (!Ui::isMobileUi() || !window || window->currentTab != 2 || !selectedSignalName())
        {
            return;
        }
        const auto& target = *_touchSignalTarget;
        const auto pieces = TrackData::getTrackPiece(target.trackId);
        if (target.index >= pieces.size())
        {
            return;
        }
        const auto& selected = pieces[target.index];
        const auto origin = target.pos - World::Pos3(Math::Vector::rotate(World::Pos2{ selected.x, selected.y }, target.rotation), selected.z);
        const auto rotation = WindowManager::getCurrentRotation();
        const auto ink = Colours::getShade(Colour::yellow, 9);
        for (const auto& piece : pieces)
        {
            const auto tile = origin + World::Pos3(Math::Vector::rotate(World::Pos2{ piece.x, piece.y }, target.rotation), piece.z);
            const World::Pos3 offsets[] = { { 0, 0, 0 }, { 32, 0, 0 }, { 32, 32, 0 }, { 0, 32, 0 } };
            std::array<Point, 4> points;
            for (int i = 0; i < 4; ++i)
            {
                const auto point = World::gameToScreen(tile + offsets[i], rotation);
                points[i] = { zoom.applyInversedTo(point.x), zoom.applyInversedTo(point.y) };
            }
            for (int i = 0; i < 4; ++i)
            {
                ctx.drawLine(points[i], points[(i + 1) % 4], ink);
                ctx.drawLine(points[i] + Point{ 0, 1 }, points[(i + 1) % 4] + Point{ 0, 1 }, ink);
            }
        }
        // Keep a tiny signal selection visible even at the widest zoom.
        const auto point = World::gameToScreen(target.pos + World::Pos3{ 16, 16, 0 }, rotation);
        const Point centre{ zoom.applyInversedTo(point.x), zoom.applyInversedTo(point.y) };
        for (const int sx : { -1, 1 })
        {
            for (const int sy : { -1, 1 })
            {
                const auto corner = centre + Point{ sx * 20, sy * 20 };
                ctx.drawLine(corner, corner - Point{ sx * 8, 0 }, ink);
                ctx.drawLine(corner, corner - Point{ 0, sy * 8 }, ink);
            }
        }
    }

    void removeAtPreview()
    {
        if (!_touchSignalTarget)
        {
            return;
        }
        const auto target = *_touchSignalTarget;
        GameCommands::SignalsRemovalAutoArgs args;
        args.pos = target.pos;
        args.rotation = target.rotation;
        args.trackId = target.trackId;
        args.index = target.index;
        args.flags = 0xC000;
        args.trackObjType = target.trackObjType;
        args.step = 0;
        removeConstructionGhosts();
        if (GameCommands::doCommand(args, GameCommands::Flags::apply) != GameCommands::kFailure)
        {
            clearTouchSelection();
        }
    }

    // 0x0049E499
    static void prepareDraw(Window& self)
    {
        Common::prepareDraw(self);

        auto& cState = getConstructionState();
        auto trackObj = ObjectManager::get<TrackObject>(cState.trackType);

        {
            auto args = FormatArguments(self.widgets[Common::widx::caption].textArgs);
            args.push(trackObj->name);
        }

        auto trainSignalObject = ObjectManager::get<TrainSignalObject>(cState.lastSelectedSignal);
        self.widgets[widx::signal].text = trainSignalObject->name;

        if (cState.repeatedSignalMode)
        {
            self.activatedWidgets |= (1 << widx::auto_mode);
            self.disabledWidgets &= ~(
                (1ULL << widx::step_label) | (1ULL << widx::step_value) | (1ULL << widx::signal_placement_step_decrease) | (1ULL << widx::signal_placement_step_increase));
        }
        else
        {
            self.activatedWidgets &= ~(1 << widx::auto_mode);
            self.disabledWidgets |= (1ULL << widx::step_label) | (1ULL << widx::step_value) | (1ULL << widx::signal_placement_step_decrease) | (1ULL << widx::signal_placement_step_increase);
        }

        // Update step size value display
        {
            auto& widget = self.widgets[widx::step_value];
            FormatArguments args{ widget.textArgs };
            args.push<uint16_t>(cState.signalPlacementStepSize); // can't push a single byte???
        }

        Common::repositionTabs(self);
    }

    // 0x0049E501
    static void draw(Window& self, Gfx::DrawingContext& drawingCtx)
    {
        auto tr = Gfx::TextRenderer(drawingCtx);

        self.draw(drawingCtx);
        Common::drawTabs(self, drawingCtx);

        auto& cState = getConstructionState();
        auto trainSignalObject = ObjectManager::get<TrainSignalObject>(cState.lastSelectedSignal);

        {
            FormatArguments args{};
            args.push(trainSignalObject->description);

            tr.drawStringLeftWrapped({ 3, 63 }, 130, Colour::black, StringIds::signal_black, args);
        }

        auto baseImageId = trainSignalObject->image;

        // Both directions
        {
            auto xPos = self.widgets[widx::both_directions].midX();
            auto yPos = self.widgets[widx::both_directions].bottom - 4;

            drawingCtx.drawImage(ZoomLevel::full, xPos - 8, yPos, baseImageId);

            drawingCtx.drawImage(ZoomLevel::full, xPos + 8, yPos, baseImageId + 4);
        }

        // Single direction
        {
            auto xPos = self.widgets[widx::single_direction].midX();
            auto yPos = self.widgets[widx::single_direction].bottom - 4;

            drawingCtx.drawImage(ZoomLevel::full, xPos, yPos, baseImageId);
        }

        auto drawSeparator = [&self, &drawingCtx](int16_t yPos) {
            auto xPos = 3;
            auto width = self.width - 7;
            drawingCtx.drawRectInset(xPos, yPos, width, 1, self.getColour(WindowColour::secondary), Gfx::RectInsetFlags::borderInset);
        };

        drawSeparator(self.widgets[widx::single_direction].bottom + 9);
        drawSeparator((Ui::isTouchInputEnabled() ? self.height : kHeight) - 12 - 9);

        if (cState.signalCost != GameCommands::kFailure && cState.signalCost != 0)
        {
            FormatArguments args{};
            args.push<uint32_t>(cState.signalCost);
            auto point = Point(self.width / 2, (Ui::isTouchInputEnabled() ? self.height : kHeight) - kSpacing - 12); // drawn at the bottom of the window, centered
            tr.drawStringCentred(point, Colour::black, StringIds::build_cost, args);
        }
    }

    void tabReset(Window& self)
    {
        self.holdableWidgets = kHoldableWidgets;
        self.callOnMouseDown(Signal::widx::both_directions, self.widgets[Signal::widx::both_directions].id);
    }

    static constexpr WindowEventList kEvents = {
        .onClose = Common::onClose,
        .onMouseUp = onMouseUp,
        .onMouseDown = onMouseDown,
        .onDropdown = onDropdown,
        .onTick = onTick,
        .onToolUpdate = onToolUpdate,
        .toolUp = onToolUp,
        .prepareDraw = prepareDraw,
        .draw = draw,
    };

    const WindowEventList& getEvents()
    {
        return kEvents;
    }
}
