#pragma once
#include "config/ActiveSettings.h"
#include <algorithm>
#include <charconv>
#include <cstdlib>
#include <fstream>
#include <string>
#include <string_view>

namespace BotwRtxMode
{
    inline constexpr uint64_t EuropeanTitle = 0x00050000101c9500ULL;
    inline constexpr uint64_t TitleIds[] = { EuropeanTitle, 0x00050000101c9400ULL, 0x00050000101c9300ULL };

    constexpr bool IsBotw(uint64_t title)
    {
        return std::ranges::find(TitleIds, title) != std::end(TitleIds);
    }

    constexpr bool IsConfirmed(uint64_t title, unsigned version)
    {
        return title == EuropeanTitle && version == 208;
    }

    // Per installation. The Jugar updater deliberately never copies this flag.
    inline bool Diagnostics()
    {
        static const bool enabled = [] {
            if (const auto* value = std::getenv("CEMU_RTX_DIAGNOSTICS"))
                return std::string_view(value) == "1";
            std::error_code ec;
            return fs::is_regular_file(ActiveSettings::GetUserDataPath("rtx-diagnostics.on"), ec);
        }();
        return enabled;
    }

    inline constexpr std::string_view Modes[] = {
        "Off", "DLAA", "DLSS Quality", "DLSS Balanced", "DLSS Performance", "DLSS Ultra Performance"
    };
    inline constexpr std::string_view Models[] = { "Auto", "J", "K", "L", "M" };
    enum Generation : unsigned { Off, Dynamic, X2, X3, X4, X5, X6 };
    inline constexpr std::string_view Generations[] = { "Off", "Dynamic", "2", "3", "4", "5", "6" };
    // Keep the existing 0/1 values in rtx-options.txt.
    enum class Reflex : unsigned { Off, On, Boost };

    template<size_t N>
    inline unsigned indexOf(const std::string_view (&names)[N], std::string_view value)
    {
        for (unsigned i = 0; i < N; ++i)
            if (value == names[i]) return i;
        return 0;
    }

    inline fs::path Path() { return ActiveSettings::GetUserDataPath("rtx-options.txt"); }
    inline bool runtimeVerified = false;
    inline fs::path Runtime() { return ActiveSettings::GetExecutablePath().parent_path() / "streamline"; }
    std::string DeviceName();
    constexpr bool IsAda(std::string_view name) { return name.find("RTX 40") != name.npos; }
    constexpr bool IsBlackwell(std::string_view name) { return name.find("RTX 50") != name.npos; }

    constexpr unsigned GenerationLimit(std::string_view gpu, bool unlocked)
    {
        if (IsBlackwell(gpu) || (IsAda(gpu) && unlocked)) return X6;
        return IsAda(gpu) || gpu.empty() ? X2 : Off;
    }

    constexpr unsigned LimitGeneration(unsigned requested, unsigned limit)
    {
        if (limit < X2) return Off;
        if (requested == Dynamic) return limit > X2 ? Dynamic : X2;
        return std::min(requested, limit);
    }

    constexpr Reflex EffectiveReflex(Reflex preference, bool generating)
    {
        return generating && preference == Reflex::Off ? Reflex::On : preference;
    }

    struct Settings
    {
        unsigned mode{}, model{}, generation{}, target{};
        Reflex reflex{};
        bool unlocker{};

        void set(std::string_view key, std::string_view value)
        {
            if (key == "mode") mode = indexOf(Modes, value);
            if (key == "model") model = indexOf(Models, value);
            if (key == "reflex") reflex = value == "2" ? Reflex::Boost : value == "1" ? Reflex::On : Reflex::Off;
            if (key == "generation") generation = indexOf(Generations, value);
            if (key == "unlocker") unlocker = value == "1";
            if (key == "target")
            {
                unsigned n{};
                const auto end = value.data() + value.size();
                auto result = std::from_chars(value.data(), end, n);
                target = result.ec == std::errc{} && result.ptr == end && n >= 30 && n <= 1000 ? n : 0;
            }
        }

        std::string serialize() const
        {
            return fmt::format("mode={}\nmodel={}\nreflex={}\ngeneration={}\ntarget={}\nunlocker={}\n",
                Modes[mode], Models[model], int(reflex), Generations[generation], target, int(unlocker));
        }
    };

    inline Settings Read(bool session = true)
    {
        Settings s;
        std::string line;
        if (std::ifstream in{Path()}; in)
        {
            while (std::getline(in, line))
                if (auto pos = line.find('='); pos != line.npos)
                    s.set(line.substr(0, pos), line.substr(pos + 1));
        }
        else
        {
            std::ifstream mode(ActiveSettings::GetUserDataPath("rtx-mode.txt"));
            std::ifstream extra(ActiveSettings::GetUserDataPath("rtx-presentation.txt"));
            if (std::getline(mode, line)) s.set("mode", line);
            if (std::getline(extra, line))
            {
                if (line == "Reflex" || line == "FG") s.reflex = Reflex::On;
                if (line == "FG") s.generation = X2;
            }
        }
        if (!session) return s;
        if (auto v = std::getenv("CEMU_RTX_LAB"); v && *v) s.set("mode", v);
        if (auto v = std::getenv("CEMU_RTX_MODEL"); v && *v) s.set("model", v);
        if (auto v = std::getenv("CEMU_RTX_PRESENT"); v && *v)
        {
            std::string_view value(v);
            s.generation = value == "FG" ? X2 : indexOf(Generations, value);
            if (value == "ReflexBoost") s.reflex = Reflex::Boost;
            else if (value == "Reflex") s.reflex = Reflex::On;
            else if (s.generation == Off) s.reflex = Reflex::Off;
        }
        if (auto v = std::getenv("CEMU_RTX_TARGET"); v && *v) s.set("target", v);
        if (auto v = std::getenv("CEMU_RTX_MFG"); v && *v) s.set("unlocker", v);
        return s;
    }
}
