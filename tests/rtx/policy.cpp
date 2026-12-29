#include "Cafe/HW/Latte/Renderer/Vulkan/BotwFramePolicy.h"
#include <cassert>
#include <limits>

int main()
{
    using BotwFramePolicy::AdaptiveHistory;
    AdaptiveHistory state;
    // Starting the game, then panning on the lab's 240 Hz display.
    assert(state.update(2, 6, 65.6, 240) == 2);
    assert(state.update(2, 6, 86.3, 240) == 3);
    assert(state.update(3, 6, 75.7, 240) == 3);
    // A single stall should not force 6x or bias the following decision.
    assert(state.update(3, 6, 37.4, 240) == 3);
    assert(state.update(3, 6, 75.7, 240) == 3);
    assert(state.update(3, 6, 38, 240) == 3);
    assert(state.update(3, 6, 38, 240) == 4);
    assert(state.update(4, 6, 38, 240) == 4);
    assert(state.update(4, 6, 38, 240) == 5);
    assert(state.update(5, 6, 38, 240) == 5);
    assert(state.update(5, 6, 38, 240) == 6);
    assert(state.update(6, 6, 38, 240) == 6);
    assert(state.update(6, 6, 86, 180) == 2);
    assert(state.update(2, 6, 105, 60) == 1);
    assert(state.update(1, 6, 30, 60) == 1);
    state = {}; // menu, invalid scene or new swapchain
    assert(state.update(1, 6, 30, 60) == 1);
    assert(state.update(1, 6, 30, 60) == 2);
    assert(state.update(2, 2, 20, 240) == 2);
    assert(state.update(2, 2, 20, 240) == 2);
    assert(state.update(2, 6, std::numeric_limits<double>::quiet_NaN(), 240) == 1);
    assert(state.update(2, 6, 0, 240) == 1);
}
