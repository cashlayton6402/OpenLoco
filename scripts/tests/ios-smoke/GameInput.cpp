#include "IosGameInput.h"
#include <cstdlib>
#include <iostream>

static void require(bool value, const char* message)
{
    if (!value)
    {
        std::cerr << "FAIL " << message << '\n';
        std::exit(1);
    }
}

int main()
{
    using namespace OpenLoco::Ios;
    TouchGestures gestures;
    require(gestures.down(1, { 10, 20 }).empty(), "Finger-down cannot click before gesture classification");
    auto tap = gestures.up(1, { 12, 21 });
    require(tap.size() == 1 && tap[0].type == TouchActionType::tap && tap[0].point.x == 10, "Tap uses its initial target despite finger jitter");
    require(gestures.up(1, { 12, 21 }).empty(), "Duplicate up never produces another click");
    gestures.down(2, { 10, 20 });
    auto drag = gestures.move(2, { 30, 20 });
    require(drag.size() == 2 && drag[0].type == TouchActionType::dragBegin && drag[1].delta.x == 20, "Drag starts without selecting/building and consumes initial displacement");
    auto end = gestures.up(2, { 40, 20 });
    require(end.size() == 2 && end[0].type == TouchActionType::dragMove && end[0].delta.x == 10 && end[1].type == TouchActionType::dragEnd, "Final coalesced movement is not lost");
    gestures.down(3, { 10, 20 });
    auto coalesced = gestures.up(3, { 40, 20 });
    require(coalesced.size() == 3 && coalesced.back().type == TouchActionType::dragEnd, "Up-only large movement is a drag, never a misplaced tap");
    gestures.down(4, { 10, 20 });
    auto cancel = gestures.down(5, { 110, 20 });
    require(cancel.size() == 1 && cancel[0].type == TouchActionType::cancel, "Second finger cancels pending selection");
    auto pinch = gestures.move(5, { 160, 20 });
    require(pinch.size() == 1 && pinch[0].type == TouchActionType::pinch && std::abs(pinch[0].scale - 1.5f) < 0.001f, "Pinch emits relative scale");
    require(gestures.up(5, { 160, 20 }).empty() && gestures.up(4, { 10, 20 }).empty(), "Neither pinch release clicks anything");
    gestures.down(6, { 10, 20 });
    gestures.reset();
    require(gestures.up(6, { 10, 20 }).empty() && !gestures.active(), "Background/rotation cancellation cannot release into a button");
    gestures.down(7, { 10, 20 });
    require(gestures.up(7, { 10, 20 }).size() == 1, "Fresh contact works after cancellation");
    TouchPlacement placement;
    require(!placement.tap({ 200, 300 }, 1), "First tap only previews");
    require(!placement.tap({ 300, 300 }, 1), "Different location moves preview instead of building");
    require(placement.tap({ 302, 301 }, 1), "Same preview location confirms");
    require(!placement.tap({ 302, 301 }, 1), "Commit consumes confirmation");
    require(!placement.tap({ 302, 301 }, 2), "Changing piece/rotation/road type requires fresh preview");
    placement.reset();
    require(!placement.tap({ 302, 301 }, 2), "Pan/zoom/cancel invalidates placement confirmation");
    placement.reset();
    require(!placement.tap({ 20, 20 }, 2, 100) && !placement.tap({ 21, 20 }, 2, 101), "A nearby pixel on a different world tile only moves the preview");
    std::cout << "PASS touch gestures, coalesced events, pinch cancellation and placement confirmation\n";
}
