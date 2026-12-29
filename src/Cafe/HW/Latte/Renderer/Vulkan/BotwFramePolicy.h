#pragma once
#include <algorithm>
#include <cmath>

namespace BotwFramePolicy
{
    // Streamline reports generated frames, excluding the real frame.
    constexpr unsigned maximum(unsigned generated)
    {
        return 1 + std::min(generated, 5u);
    }

    // Select the closest attainable total. A dead band around each midpoint
    // avoids reallocating resources when the rate hovers on a boundary.
    inline unsigned adaptive(unsigned current, unsigned limit, double base, unsigned target)
    {
        if (base <= 0 || !std::isfinite(base) || !target) return 1;
        double ratio = std::clamp(target / base, 1.0, double(limit));
        // Prefer dropping a step over repeatedly overshooting the monitor.
        if (ratio > current - 0.55 && ratio < current + 0.65) return std::min(current, limit);
        return unsigned(std::round(ratio));
    }

    // A higher multiplier can lower the base rate on its own. Don't turn
    // one slow loading interval into a jump from 2x straight to 4x or 6x.
    struct AdaptiveHistory
    {
        bool increasePending{};

        unsigned update(unsigned current, unsigned limit, double base, unsigned target)
        {
            const unsigned wanted = adaptive(current, limit, base, target);
            if (wanted <= current)
            {
                increasePending = false;
                return wanted;
            }
            if (!increasePending)
            {
                increasePending = true;
                return current;
            }
            increasePending = false;
            return current + 1;
        }
    };
}
