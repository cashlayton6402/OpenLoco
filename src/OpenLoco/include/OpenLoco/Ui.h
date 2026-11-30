#pragma once

#include <OpenLoco/Engine/Ui/Point.hpp>
#include <OpenLoco/Engine/World.hpp>
#include <optional>
#include <string>
#include <vector>

struct SDL_Window;

namespace OpenLoco::Config
{
    enum class ScreenMode;
    struct Display;
    struct Resolution;
}

namespace OpenLoco::Ui
{
    enum class WindowType : uint8_t;
    void setTouchInputEnabled(bool enabled);
    bool isTouchInputEnabled();
    bool isMobileUi();
    void setTouchBuildPreview(bool ready);
    bool hasTouchBuildPreview();
    void requestTouchBuild();
    bool takeTouchBuildRequest();
    void setTouchCursor(std::optional<Point> point);
    void setTouchToolPosition(std::optional<Point> point);
    void followTouchConstruction(const World::Pos3& pos);
    void queueTouchToolTarget(const World::Pos3& pos);
    void setTouchStationTarget(std::optional<World::Pos3> pos);
    std::optional<World::Pos3> getTouchStationTarget();
    std::optional<World::Pos3> takeTouchToolTarget();
    void focusTouchKeyboard(WindowType type, uint16_t number, int16_t widgetIndex);
    void hideTouchKeyboard();
    struct Viewport;

    struct ScreenInfo
    {
        int16_t width;
        int16_t height;
        int16_t width_2;
        int16_t height_2;
        int16_t width_3;
        int16_t height_3;
    };

    enum class CursorId : uint8_t
    {
        pointer,
        blank,
        upArrow,
        upDownArrow,
        handPointer,
        busy,
        diagonalArrows,
        picker,
        plantTree,
        placeFountain,
        placeStatue,
        placeBench,
        crosshair,
        placeTrashBin,
        placeLantern,
        placeFence,
        placeFlowers,
        placePath,
        landTool,
        waterTool,
        placeHome,
        placeVolcano,
        footsteps,
        brush,
        placeBanner,
        openHand,
        dragHand,
        placeTrain,
        placeTrainAlt,
        placeBus,
        placeBusAlt,
        placeTruck,
        placeTruckAlt,
        placeTram,
        placeTramAlt,
        placePlane,
        placeShip,
        inwardArrows,
        placeTown,
        placeBuilding,
        placeFactory,
        bulldozerTool,
        placeSignal,
        placeHQ,
        placeStation,
    };

    constexpr uint8_t kNumCursors = 45;

    struct Resolution
    {
        int32_t width;
        int32_t height;
    };

    namespace ScaleFactor
    {
        const float min = 1.0f;
        const float max = 4.0f;
        const float step = 0.25f;
    };

    void* hwnd();

    int32_t width();
    int32_t height();
    bool isInitialized();

    void createWindow(const Config::Display& cfg);
    // Use the front end's existing window; it retains ownership of SDL lifetime.
    void attachWindow(SDL_Window* window);
    void detachWindow();
    void initialise();
    void initialiseCursors();
    void disposeCursors();
    void setCursor(CursorId id);
    CursorId getCursor();
    Point getCursorPosScaled();
    Point getCursorPos();
    void setCursorPosScaled(int32_t scaledX, int32_t scaledY);
    void setCursorPos(int32_t x, int32_t y);
    void hideCursor();
    void showCursor();
    bool setRelativeMouseMode(bool enabled);
    void tick();
    void triggerResize();
    void render();
    void showMessageBox(const std::string& title, const std::string& message);
    Config::Resolution getResolution();
    Config::Resolution getDesktopResolution();
    bool setDisplayMode(Config::ScreenMode mode, Config::Resolution newResolution);
    bool setDisplayMode(Config::ScreenMode mode);
    void updateFullscreenResolutions();
    std::vector<Resolution> getFullscreenResolutions();
    Resolution getClosestResolution(int32_t inWidth, int32_t inHeight);
    void handleInput();
    void minimalHandleInput();
    void setWindowScaling(float newScaleFactor);
    void adjustWindowScale(float adjust_by);
    bool hasInputFocus();

    void windowPositionChanged(int32_t x, int32_t y);
    void windowSizeChanged(int32_t width, int32_t height);

#if !(defined(__APPLE__) && defined(__MACH__))
    void toggleFullscreenDesktop();
#endif
}
