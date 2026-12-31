#pragma once
#include "config/BotwRtxMode.h"

namespace BotwShadows
{
    inline fs::path Path() { return ActiveSettings::GetUserDataPath("botw-shadows.txt"); }

    inline int Read()
    {
        int mode{};
        std::ifstream file(Path());
        return file >> mode && mode >= 0 && mode <= 2 ? mode : 0;
    }

    // Set before pack activation and shader warmup, frozen for the title.
    inline int mode{};
    inline int Scale() { return mode + 1; }

    inline bool IsBlurPass(uint64_t base, uint64_t aux)
    {
        return aux == 0 && (base == 0x22c410044398c7afULL || base == 0x2a2f55a2b2d64474ULL);
    }
    inline constexpr std::string_view Graphics = "The Legend of Zelda: Breath of the Wild/Graphics";

    inline bool IsLightingPass(uint64_t base, uint64_t aux)
    {
        return aux == 0x000003c000009269ULL &&
            (base == 0x88133ee405eaae28ULL || base == 0xffe0e8c84f6e8da9ULL);
    }
}
