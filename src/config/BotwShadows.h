#pragma once
#include "config/BotwRtxMode.h"
#include <array>

namespace BotwShadows
{
    inline fs::path Path() { return ActiveSettings::GetUserDataPath("botw-shadows.txt"); }

    // v2 stores fixed PCF widths as positive integers. Zero selects variable width.
    inline constexpr int PCSS = 0;
    inline constexpr std::array Filters{2, 3, 5, PCSS};
    inline constexpr std::array RayDistances{80, 120, 160, 240};

    struct Settings
    {
        bool enabled = false;
        int scale = 3;
        int filter = 5;
        int distance = 100;
        int rayDistance = RayDistances.front();
    };

    inline Settings Read()
    {
        std::ifstream file(Path());
        std::string version;
        if (!(file >> version))
            return {};
        // Migrate the original Off / 2x / 3x selection without editing the file.
        if (version == "1" || version == "2")
            return {true, version == "1" ? 2 : 3};
        Settings value;
        if (version != "v2" || !(file >> value.enabled >> value.scale >> value.filter >> value.distance) ||
            value.scale < 1 || value.scale > 3 ||
            std::ranges::find(Filters, value.filter) == Filters.end() ||
            value.distance < 50 || value.distance > 150 || value.distance % 25)
            return {};
        // Older v2 files end after the native shadow distance percentage.
        int units;
        if (file >> units && std::ranges::find(RayDistances, units) != RayDistances.end())
            value.rayDistance = units;
        return value;
    }

    inline bool Save(const Settings& value)
    {
        std::ofstream file(Path());
        file << "v2 " << value.enabled << ' ' << value.scale << ' ' << value.filter << ' ' << value.distance
             << ' ' << value.rayDistance << '\n';
        file.close();
        return file.good();
    }

    // Set before pack activation and shader warmup, frozen for the title.
    inline Settings active;

    inline bool IsBlurPass(uint64_t base, uint64_t aux)
    {
        return aux == 0 && (base == 0x22c410044398c7afULL || base == 0x2a2f55a2b2d64474ULL);
    }
    inline constexpr std::string_view Graphics = "The Legend of Zelda: Breath of the Wild/Graphics";
    inline constexpr std::string_view Variables[] = {
        "$shadowRes", "$shadowNearbyStart", "$shadowNearbyEnd", "$shadowFarStart", "$shadowFarEnd"
    };

    inline bool IsLightingPass(uint64_t base, uint64_t aux)
    {
        return aux == 0x000003c000009269ULL &&
            (base == 0x88133ee405eaae28ULL || base == 0xffe0e8c84f6e8da9ULL);
    }
}
