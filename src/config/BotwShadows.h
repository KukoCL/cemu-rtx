#pragma once
#include "config/BotwRtxMode.h"
#include <array>
#include <atomic>

namespace BotwShadows
{
    inline fs::path Path() { return ActiveSettings::GetUserDataPath("botw-shadows.txt"); }

    // v2 stores fixed PCF widths as positive integers. Zero selects variable width.
    inline constexpr int PCSS = 0;
    inline constexpr std::array Filters{2, 3, 5, PCSS};
    inline constexpr std::array RayDistances{80, 120, 160, 240, 320, 480, 640};
    inline constexpr std::array Samples{1, 2, 4, 16};
    inline constexpr std::array Radii{27, 55, 110}; // hundredths of a degree
    enum class Mode { Maps = 0, Soft = 2 };
    enum class Status { Idle, Maps, Vulkan, Unsupported, Disabled, Waiting, Shader, Scene, Soft };
    // The running title owns its settings. Only publish the actual rendering path to wx.
    inline std::atomic<Status> status{Status::Idle};

    struct Settings
    {
        // Retain the legacy map values for older builds. Active packs control the maps.
        int scale = 3;
        int filter = 5;
        int distance = 100;
        int rayDistance = RayDistances.front();
        Mode mode = Mode::Maps;
        int samples = 2;
        int radius = 27;

        bool trace() const { return mode != Mode::Maps; }
        bool temporal() const { return trace() && samples < Samples.back(); }
        bool farCascade() const { return trace() && rayDistance > RayDistances.front(); }
    };

    inline Settings Parse(std::istream& file)
    {
        std::string version;
        if (!(file >> version))
            return {};
        // Migrate the original Off / 2x / 3x selection without editing the file.
        if (version == "1" || version == "2")
            return {version == "1" ? 2 : 3, 5, 100, RayDistances.front(), Mode::Soft};
        Settings value;
        // v2 used the first flag for tracing. In v3 it only disabled pack
        // settings, so ignore it even when loading a previously checked box.
        bool legacyEnabled;
        if ((version != "v2" && version != "v3") || !(file >> legacyEnabled >> value.scale >> value.filter >> value.distance) ||
            value.scale < 1 || value.scale > 3 ||
            std::ranges::find(Filters, value.filter) == Filters.end() ||
            value.distance < 50 || value.distance > 150 || value.distance % 25)
            return {};
        // Older v2 files end after the native shadow distance percentage.
        int units;
        const bool validRange = (file >> units) && std::ranges::find(RayDistances, units) != RayDistances.end();
        if (validRange)
            value.rayDistance = units;
        if (version == "v2")
            value.mode = legacyEnabled ? Mode::Soft : Mode::Maps;
        else
        {
            int mode;
            if (!validRange || !(file >> mode >> value.samples >> value.radius) ||
                mode < 0 || mode > int(Mode::Soft) ||
                std::ranges::find(Samples, value.samples) == Samples.end() ||
                (value.radius != 0 && std::ranges::find(Radii, value.radius) == Radii.end())) return {};
            // v3 used mode 1 and zero-radius mode 2 for hard shadows.
            value.mode = mode == 0 ? Mode::Maps : Mode::Soft;
            if (mode == 1 || value.radius == 0)
                value.radius = Radii.front();
        }
        return value;
    }

    inline Settings Read()
    {
        std::ifstream file(Path());
        return Parse(file);
    }

    inline void Write(std::ostream& file, const Settings& value)
    {
        file << "v3 0 " << value.scale << ' ' << value.filter << ' ' << value.distance
             << ' ' << value.rayDistance << ' ' << int(value.mode) << ' ' << value.samples << ' ' << value.radius << '\n';
    }

    inline bool Save(const Settings& value)
    {
        std::ofstream file(Path());
        Write(file, value);
        file.close();
        return file.good();
    }

    // Set before pack activation and shader warmup, frozen for the title.
    inline Settings active;

    inline bool IsLightingPass(uint64_t base, uint64_t aux)
    {
        return aux == 0x000003c000009269ULL &&
            (base == 0x88133ee405eaae28ULL || base == 0xffe0e8c84f6e8da9ULL);
    }
}
