#include "GameTouch.h"
#include <OpenLoco/Config.h>
#include <OpenLoco/Input.h>
#include <OpenLoco/Localisation/StringIds.h>
#include <OpenLoco/Map/MapSelection.h>
#include <OpenLoco/Map/Tile.h>
#include <OpenLoco/SceneManager.h>
#include <OpenLoco/Ui.h>
#include <OpenLoco/Ui/ScrollView.h>
#include <OpenLoco/Ui/ToolManager.h>
#include <OpenLoco/Ui/ViewportInteraction.h>
#include <OpenLoco/Ui/Widget.h>
#include <OpenLoco/Ui/WindowManager.h>
#include <OpenLoco/Ui/Windows/Construction/Construction.h>
#include <OpenLoco/Viewport.hpp>
#include <SDL3/SDL_mouse.h>
#include <SDL3/SDL_video.h>
#include <algorithm>
#include <cmath>

namespace OpenLoco::App
{
    using namespace Ui;
    using namespace Ios;

    void GameTouch::attach(SDL_Window* window)
    {
        if (_window == nullptr)
        {
            Input::cancelTouchPointer();
        }
        _window = window;
        SDL_GetWindowSize(window, &_width, &_height);
        _scene = static_cast<uint8_t>(SceneManager::getCurrentScene());
        Ui::setTouchInputEnabled(true);
        _mobileProfile = Ui::isMobileUi();
        Input::setTouchInputHook([](void* context) { static_cast<GameTouch*>(context)->process(); }, this);
    }
    void GameTouch::detach()
    {
        Input::setTouchInputHook(nullptr, nullptr);
        if (_window != nullptr)
        {
            Input::cancelTouchPointer();
        }
        Ui::setTouchInputEnabled(false);
        _window = nullptr;
        _events.clear();
        _gestures.reset();
        _placement.reset();
        _mobilePreview.reset();
        _mobileMapAnchor.reset();
        Ui::setTouchBuildPreview(false);
        _pressed = _cancel = false;
    }
    void GameTouch::cancel()
    {
        _events.clear();
        _cancel = true;
    }
    bool GameTouch::event(const SDL_Event& event)
    {
        if (event.type == SDL_EVENT_FINGER_DOWN || event.type == SDL_EVENT_FINGER_MOTION || event.type == SDL_EVENT_FINGER_UP || event.type == SDL_EVENT_FINGER_CANCELED)
        {
            if (_events.size() >= 512 || event.type == SDL_EVENT_FINGER_CANCELED)
            {
                cancel();
            }
            else
            {
                _events.push_back(event);
            }
            return true;
        }
        // SDL touch-to-mouse emulation is disabled. Ignore any already queued
        // synthetic mouse event rather than handling one contact twice.
        return (event.type == SDL_EVENT_MOUSE_MOTION && event.motion.which == SDL_TOUCH_MOUSEID)
            || ((event.type == SDL_EVENT_MOUSE_BUTTON_DOWN || event.type == SDL_EVENT_MOUSE_BUTTON_UP) && event.button.which == SDL_TOUCH_MOUSEID);
    }
    void GameTouch::pointer(TouchPoint point)
    {
        SDL_Event event{};
        event.type = SDL_EVENT_MOUSE_MOTION;
        event.motion.which = SDL_TOUCH_MOUSEID;
        event.motion.x = point.x;
        event.motion.y = point.y;
        Input::processEvent(event);
    }
    void GameTouch::button(TouchPoint point, bool down)
    {
        pointer(point);
        SDL_Event event{};
        event.type = down ? SDL_EVENT_MOUSE_BUTTON_DOWN : SDL_EVENT_MOUSE_BUTTON_UP;
        event.button.which = SDL_TOUCH_MOUSEID;
        event.button.button = SDL_BUTTON_LEFT;
        event.button.x = point.x;
        event.button.y = point.y;
        Input::processEvent(event);
    }
    void GameTouch::pick(TouchPoint point)
    {
        _target = Target::none;
        _panRemainder = {};
        const auto scale = Config::get().scaleFactor;
        const auto x = static_cast<int16_t>(point.x / scale), y = static_cast<int16_t>(point.y / scale);
        auto* window = WindowManager::findAt(x, y);
        if (window == nullptr)
        {
            return;
        }
        const auto modal = WindowManager::getCurrentModalType();
        if (modal != WindowType::undefined && window->type != modal)
        {
            return;
        }
        _widget = window->findWidgetAt(x, y);
        if (_widget == kWidgetIndexNull)
        {
            return;
        }
        _windowType = static_cast<uint8_t>(window->type);
        _windowNumber = window->number;
        const auto& widget = window->widgets[_widget];
        _target = widget.type == WidgetType::viewport ? Target::viewport : Target::widget;
        if (widget.type == WidgetType::scrollview)
        {
            auto part = ScrollView::getPart(*window, &window->widgets[_widget], x, y);
            if (part.area == ScrollPart::view)
            {
                _target = Target::scroll;
                _scroll = part.index;
            }
        }
    }
    uint64_t GameTouch::toolSignature() const
    {
        if (!Input::hasFlag(Input::Flags::toolActive))
        {
            return 0;
        }
        uint64_t value = 1 + static_cast<uint8_t>(ToolManager::getToolWindowType());
        value = (value << 16) | ToolManager::getToolWindowNumber();
        value = (value << 8) | (static_cast<uint8_t>(ToolManager::getToolWidgetIndex()) + 1);
        if (Ui::isMobileUi() && ToolManager::getToolWindowType() == WindowType::construction)
        {
            const auto& state = Windows::Construction::getConstructionState();
            for (const auto part : { state.trackType, state.lastSelectedTrackPiece, state.lastSelectedTrackGradient, state.constructionRotation, state.lastSelectedBridge, state.lastSelectedStationType, state.lastSelectedSignal })
            {
                value = value * 257 + part;
            }
            value = value * 65537 + state.lastSelectedMods;
            value = value * 257 + static_cast<uint8_t>(state.isSignalBothDirections);
            value = value * 257 + state.signalPlacementStepSize;
            if (const auto* window = WindowManager::find(WindowType::construction); window && window->currentTab == 2)
            {
                value = value * 257 + window->mobilePage;
            }
        }
        if (Ui::isMobileUi())
        {
            if (const auto* tool = ToolManager::toolGetActiveWindow(); tool && (tool->type == WindowType::terraform || tool->type == WindowType::industryList))
            {
                value = value * 257 + tool->currentTab;
                if (tool->type == WindowType::industryList || tool->currentTab >= 3)
                {
                    value = value * 65537 + static_cast<uint16_t>(tool->rowHover);
                }
            }
        }
        return value;
    }
    void GameTouch::clearPreview()
    {
        _placement.reset();
        _mobilePreview.reset();
        _mobileMapAnchor.reset();
        Ui::takeTouchToolTarget();
        Windows::Construction::Construction::clearTouchRemovalTarget();
        Windows::Construction::Signal::clearTouchSelection();
        Ui::setTouchStationTarget(std::nullopt);
        Ui::setTouchBuildPreview(false);
        Ui::setTouchToolPosition(std::nullopt);
        if (auto* tool = ToolManager::toolGetActiveWindow())
        {
            if (tool->type == WindowType::construction)
            {
                Windows::Construction::removeConstructionGhosts();
            }
            tool->callToolUpdate(ToolManager::getToolWidgetIndex(), WidgetId::none, -1, -1);
        }
    }
    void GameTouch::action(const TouchAction& action)
    {
        const auto scale = Config::get().scaleFactor;
        const Point point{ static_cast<int32_t>(action.point.x / scale), static_cast<int32_t>(action.point.y / scale) };
        auto* window = WindowManager::find(static_cast<WindowType>(_windowType), _windowNumber);
        if (action.type != TouchActionType::cancel && (window == nullptr || _widget < 0 || static_cast<size_t>(_widget) >= window->widgets.size()))
        {
            return;
        }
        const auto modal = WindowManager::getCurrentModalType();
        if (action.type != TouchActionType::cancel && modal != WindowType::undefined && window->type != modal)
        {
            return;
        }
        switch (action.type)
        {
            case TouchActionType::tap:
            {
                if (_target == Target::none)
                {
                    return;
                }
                if (_target == Target::widget && Windows::TextInput::tryOpenStepperInput(*window, _widget))
                {
                    return;
                }
                pointer(action.point);
                if (_target == Target::viewport && Ui::isMobileUi() && !Input::hasFlag(Input::Flags::toolActive))
                {
                    if (const auto* construction = WindowManager::find(WindowType::construction); construction && construction->currentTab == 0)
                    {
                        Windows::Construction::Construction::selectTouchRemovalTarget(point.x, point.y);
                        if (Windows::Construction::Construction::hasTouchRemovalTarget())
                        {
                            return;
                        }
                    }
                }
                if (_target == Target::viewport && Input::hasFlag(Input::Flags::toolActive))
                {
                    Ui::setTouchStationTarget(std::nullopt);
                    Ui::setTouchToolPosition(point);
                    auto* tool = ToolManager::toolGetActiveWindow();
                    if (Ui::isMobileUi() && tool != nullptr && tool->type == WindowType::construction)
                    {
                        // A map contact only positions the ghost. All construction
                        // commits come from the separate Build action.
                        _mobilePreview = action.point;
                        _previewSpecification = toolSignature();
                        if (tool->currentTab == 0)
                        {
                            // An explicit map target is free placement, even if
                            // the desktop state still refers to a previous end.
                            Windows::Construction::getConstructionState().constructionHover = true;
                            Windows::Construction::Construction::selectTouchRemovalTarget(point.x, point.y);
                        }
                        else if (tool->currentTab == 1)
                        {
                            Windows::Construction::Construction::selectTouchRemovalTarget(point.x, point.y);
                        }
                        tool->callToolUpdate(ToolManager::getToolWidgetIndex(), WidgetId::none, point.x, point.y);
                        const auto flag = tool->currentTab == 0 ? Windows::Construction::GhostVisibilityFlags::track
                            : tool->currentTab == 1             ? Windows::Construction::GhostVisibilityFlags::station
                            : tool->currentTab == 2             ? Windows::Construction::GhostVisibilityFlags::signal
                                                                : Windows::Construction::GhostVisibilityFlags::overhead;
                        const bool visible = Windows::Construction::Common::hasGhostVisibilityFlag(flag);
                        Ui::setTouchBuildPreview(visible);
                        _mobileMapAnchor.reset();
                        if (visible)
                        {
                            const auto& state = Windows::Construction::getConstructionState();
                            _mobileMapAnchor = (tool->currentTab == 0 ? state.ghostRemovalTrackPos : tool->currentTab == 1 ? state.stationGhostPos
                                                                                                                           : state.signalGhostPos)
                                + World::Pos3{ 16, 16, 0 };
                        }
                        return;
                    }
                    if (Ui::isMobileUi() && tool != nullptr && (tool->type == WindowType::terraform || tool->type == WindowType::industryList || tool->type == WindowType::company || tool->type == WindowType::vehicle))
                    {
                        _mobilePreview = action.point;
                        _previewSpecification = toolSignature();
                        tool->callToolUpdate(ToolManager::getToolWidgetIndex(), WidgetId::none, point.x, point.y);
                        const auto hit = ViewportInteraction::getMapCoordinatesFromPos(point.x, point.y, ~(ViewportInteraction::InteractionItemFlags::surface | ViewportInteraction::InteractionItemFlags::water)).first;
                        Ui::setTouchBuildPreview(hit.type != ViewportInteraction::InteractionItem::noInteraction || World::hasMapSelectionFlag(World::MapSelectionFlags::enable));
                        return;
                    }
                    if (tool != nullptr && tool->type == WindowType::construction
                        && ToolManager::getToolWidgetIndex() == Windows::Construction::Construction::widx::construct)
                    {
                        const auto& state = Windows::Construction::getConstructionState();
                        uint64_t specification = toolSignature();
                        // Mix all track/road choices into confirmation identity.
                        for (const auto part : { state.trackType, state.lastSelectedTrackPiece, state.lastSelectedTrackGradient, state.constructionRotation, state.lastSelectedBridge })
                        {
                            specification = specification * 257 + part;
                        }
                        specification = specification * 65537 + state.lastSelectedMods;
                        const auto hit = ViewportInteraction::getMapCoordinatesFromPos(point.x, point.y, ~(ViewportInteraction::InteractionItemFlags::surface | ViewportInteraction::InteractionItemFlags::water)).first;
                        if (hit.type == ViewportInteraction::InteractionItem::noInteraction)
                        {
                            clearPreview();
                            return;
                        }
                        const auto tile = World::toTileSpace(hit.pos);
                        const uint64_t location = (static_cast<uint64_t>(static_cast<uint16_t>(tile.x)) << 16) | static_cast<uint16_t>(tile.y);
                        const auto preview = _placement.preview();
                        if (!_placement.tap(action.point, specification, location))
                        {
                            return;
                        }
                        // Build exactly the previewed position, not a nearby
                        // second contact's pixel (especially when zoomed out).
                        if (preview)
                        {
                            button(*preview, true);
                            button(*preview, false);
                            return;
                        }
                    }
                }
                button(action.point, true);
                button(action.point, false);
                break;
            }
            case TouchActionType::dragBegin:
                clearPreview();
                if (_target == Target::widget)
                {
                    button(action.point, true);
                    _pressed = true;
                }
                break;
            case TouchActionType::dragMove:
                if (window == nullptr)
                {
                    return;
                }
                if (_target == Target::viewport && window->viewports[0] != nullptr && !window->hasFlags(WindowFlags::viewportNoScrolling))
                {
                    const auto zoom = window->viewports[0]->zoom;
                    _panRemainder.x -= action.delta.x / scale * window->viewports[0]->smoothScale;
                    _panRemainder.y -= action.delta.y / scale * window->viewports[0]->smoothScale;
                    const auto dx = static_cast<int32_t>(_panRemainder.x), dy = static_cast<int32_t>(_panRemainder.y);
                    _panRemainder.x -= dx;
                    _panRemainder.y -= dy;
                    window->viewportConfigurations[0].savedViewX += zoom.applyTo(dx);
                    window->viewportConfigurations[0].savedViewY += zoom.applyTo(dy);
                    window->invalidate();
                }
                else if (_target == Target::scroll)
                {
                    auto* widget = &window->widgets[_widget];
                    _panRemainder.x -= action.delta.x / scale;
                    _panRemainder.y -= action.delta.y / scale;
                    const int dx = _panRemainder.x, dy = _panRemainder.y;
                    _panRemainder.x -= dx;
                    _panRemainder.y -= dy;
                    ScrollView::contentDrag(*window, widget, _widget, _scroll, dx, dy);
                }
                else if (_pressed)
                {
                    pointer(action.point);
                }
                break;
            case TouchActionType::dragEnd:
                if (_pressed)
                {
                    button(action.point, false);
                }
                _pressed = false;
                break;
            case TouchActionType::pinch:
                if (_target != Target::viewport || window == nullptr)
                {
                    return;
                }
                pointer(action.point);
                clearPreview();
                window->viewportZoomContinuous(action.scale, point);
                break;
            case TouchActionType::cancel:
                Input::cancelTouchPointer();
                _pressed = false;
                clearPreview();
                break;
        }
    }
    void GameTouch::process()
    {
        if (_window == nullptr)
        {
            return;
        }
        int width = 0, height = 0;
        SDL_GetWindowSize(_window, &width, &height);
        const auto scene = static_cast<uint8_t>(SceneManager::getCurrentScene());
        if (width != _width || height != _height || scene != _scene)
        {
            cancel(); // Discard contacts measured against the previous geometry/scene.
            _width = width;
            _height = height;
            _scene = scene;
            const auto scale = Config::get().scaleFactor;
            if (width > 0 && height > 0 && (static_cast<int>(Ui::width() * scale) != width || static_cast<int>(Ui::height() * scale) != height))
            {
                Ui::triggerResize();
            }
        }
        if (_cancel)
        {
            _cancel = false;
            Input::cancelTouchPointer();
            _pressed = false;
            _gestures.reset();
            clearPreview();
        }
        const auto currentTool = toolSignature();
        if (_mobileMapAnchor && currentTool != 0 && Ui::isMobileUi())
        {
            if (const auto* main = WindowManager::getMainWindow(); main && main->viewports[0])
            {
                const auto point = main->viewports[0]->viewportToWindow(World::gameToScreen(*_mobileMapAnchor, WindowManager::getCurrentRotation()));
                const auto scale = Config::get().scaleFactor;
                _mobilePreview = TouchPoint{ point.x * scale, point.y * scale };
                Ui::setTouchToolPosition(point);
            }
        }
        if (currentTool != _tool || _mobileProfile != Ui::isMobileUi())
        {
            if (_mobileProfile != Ui::isMobileUi())
            {
                _events.clear();
                _gestures.reset();
            }
            const auto* tool = ToolManager::toolGetActiveWindow();
            if (_mobileProfile == Ui::isMobileUi() && Ui::isMobileUi() && _mobilePreview
                && tool && tool->type == WindowType::construction && tool->currentTab <= 2)
            {
                // Revalidate every construction choice at the existing map anchor.
                const auto scale = Config::get().scaleFactor;
                _previewSpecification = currentTool;
                const Point anchor{ static_cast<int32_t>(_mobilePreview->x / scale), static_cast<int32_t>(_mobilePreview->y / scale) };
                Ui::setTouchToolPosition(anchor);
                if (auto* active = ToolManager::toolGetActiveWindow())
                {
                    if (active->currentTab == 0 && _mobileMapAnchor)
                    {
                        Windows::Construction::Construction::refreshTouchPreview(*_mobileMapAnchor - World::Pos3{ 16, 16, 0 });
                    }
                    else
                    {
                        active->callToolUpdate(ToolManager::getToolWidgetIndex(), WidgetId::none, anchor.x, anchor.y);
                    }
                    const auto flag = active->currentTab == 0 ? Windows::Construction::GhostVisibilityFlags::track
                        : active->currentTab == 1             ? Windows::Construction::GhostVisibilityFlags::station
                                                              : Windows::Construction::GhostVisibilityFlags::signal;
                    Ui::setTouchBuildPreview(Windows::Construction::Common::hasGhostVisibilityFlag(flag));
                }
            }
            else
            {
                clearPreview();
            }
            _tool = currentTool;
            _mobileProfile = Ui::isMobileUi();
        }
        if (_mobilePreview && currentTool != 0 && Ui::isMobileUi() && Ui::hasTouchBuildPreview())
        {
            if (auto* active = ToolManager::toolGetActiveWindow(); active && active->type == WindowType::construction && active->currentTab <= 2)
            {
                const auto flag = active->currentTab == 0 ? Windows::Construction::GhostVisibilityFlags::track
                    : active->currentTab == 1             ? Windows::Construction::GhostVisibilityFlags::station
                                                          : Windows::Construction::GhostVisibilityFlags::signal;
                if (!Windows::Construction::Common::hasGhostVisibilityFlag(flag))
                {
                    const auto scale = Config::get().scaleFactor;
                    if (active->currentTab == 0 && _mobileMapAnchor)
                    {
                        Windows::Construction::Construction::refreshTouchPreview(*_mobileMapAnchor - World::Pos3{ 16, 16, 0 });
                    }
                    else
                    {
                        active->callToolUpdate(ToolManager::getToolWidgetIndex(), WidgetId::none, _mobilePreview->x / scale, _mobilePreview->y / scale);
                    }
                    Ui::setTouchBuildPreview(Windows::Construction::Common::hasGhostVisibilityFlag(flag));
                }
            }
        }
        if (const auto next = Ui::takeTouchToolTarget(); next && Ui::isMobileUi() && Input::hasFlag(Input::Flags::toolActive))
        {
            _mobileMapAnchor = *next;
            Ui::followTouchConstruction(*next);
            if (const auto* main = WindowManager::getMainWindow(); main && main->viewports[0])
            {
                const auto screen = main->viewports[0]->viewportToWindow(World::gameToScreen(*next, WindowManager::getCurrentRotation()));
                const auto scale = Config::get().scaleFactor;
                _mobilePreview = TouchPoint{ screen.x * scale, screen.y * scale };
                _previewSpecification = currentTool;
                Ui::setTouchToolPosition(screen);
                Ui::setTouchStationTarget(*next);
                if (auto* tool = ToolManager::toolGetActiveWindow())
                {
                    tool->callToolUpdate(ToolManager::getToolWidgetIndex(), WidgetId::none, screen.x, screen.y);
                    Ui::setTouchBuildPreview(Windows::Construction::Common::hasGhostVisibilityFlag(Windows::Construction::GhostVisibilityFlags::station));
                }
            }
        }
        if (Ui::takeTouchBuildRequest() && _mobilePreview && currentTool == _previewSpecification
            && WindowManager::getCurrentModalType() == WindowType::undefined)
        {
            const auto anchor = *_mobilePreview;
            const auto scale = Config::get().scaleFactor;
            const Point point{ static_cast<int32_t>(anchor.x / scale), static_cast<int32_t>(anchor.y / scale) };
            const auto* toolWindow = ToolManager::toolGetActiveWindow();
            const bool anchoredTrack = toolWindow && toolWindow->type == WindowType::construction && toolWindow->currentTab == 0 && _mobileMapAnchor;
            const auto* target = WindowManager::findAt(point);
            if (!anchoredTrack && (target == nullptr || target->type != WindowType::main))
            {
                clearPreview();
                return;
            }
            // Revalidate the ghost at its fixed position through the original
            // tool before queuing a complete click. Commands retain their own
            // availability, funds and placement validation.
            if (auto* tool = ToolManager::toolGetActiveWindow())
            {
                Windows::Construction::Construction::clearTouchRemovalTarget();
                if (anchoredTrack)
                {
                    Windows::Construction::Construction::buildTouchPreview(*tool);
                }
                else
                {
                    tool->callToolUpdate(ToolManager::getToolWidgetIndex(), WidgetId::none, point.x, point.y);
                    button(anchor, true);
                    button(anchor, false);
                }
            }
            _mobilePreview.reset();
            _mobileMapAnchor.reset();
            Ui::setTouchBuildPreview(false);
            Ui::setTouchToolPosition(std::nullopt);
        }
        while (!_events.empty())
        {
            const auto event = _events.front();
            _events.pop_front();
            if (width <= 0 || height <= 0)
            {
                break;
            }
            const TouchPoint point{ event.tfinger.x * width, event.tfinger.y * height };
            std::vector<TouchAction> actions;
            if (event.type == SDL_EVENT_FINGER_DOWN)
            {
                const auto scale = Config::get().scaleFactor;
                const Point contact{ static_cast<int32_t>(point.x / scale), static_cast<int32_t>(point.y / scale) };
                const auto* contactWindow = WindowManager::findAt(contact);
                bool closingVehicle = false;
                if (contactWindow && contactWindow->type == WindowType::vehicle)
                {
                    for (const auto& widget : contactWindow->widgets)
                    {
                        closingVehicle |= !widget.hidden && widget.tooltip == StringIds::tooltip_close_window
                            && contact.x >= contactWindow->x + widget.left && contact.x <= contactWindow->x + widget.right
                            && contact.y >= contactWindow->y + widget.top && contact.y <= contactWindow->y + widget.bottom;
                    }
                }
                if (auto* main = WindowManager::getMainWindow(); main && Windows::Main::viewportIsFocusedOnAnyEntity(*main))
                {
                    // Closing the vehicle panel leaves a clear-screen follow
                    // view. The next contact anywhere else releases tracking.
                    if (!closingVehicle)
                    {
                        auto& view = main->viewportConfigurations[0];
                        view.viewportTargetSprite = EntityId::null;
                        view.savedViewX = main->viewports[0]->viewX;
                        view.savedViewY = main->viewports[0]->viewY;
                        main->flags &= ~WindowFlags::scrollingToLocation;
                    }
                }
                if (!_gestures.active())
                {
                    pick(point);
                }
                actions = _gestures.down(event.tfinger.fingerID, point);
            }
            else if (event.type == SDL_EVENT_FINGER_MOTION)
            {
                actions = _gestures.move(event.tfinger.fingerID, point);
            }
            else
            {
                actions = _gestures.up(event.tfinger.fingerID, point);
            }
            for (const auto& item : actions)
            {
                action(item);
            }
            // Let the engine consume one completed interaction before hit-testing
            // the next one (opening a dropdown, changing a tab, entering a modal).
            if (!_gestures.active())
            {
                break;
            }
        }
    }
}
