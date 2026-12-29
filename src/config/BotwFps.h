#pragma once
#include <atomic>
#include <cstdint>
#include <fmt/format.h>
#include <string>
namespace BotwFps {
    enum class Mode : uint8_t { Off, Fixed, Adaptive, Dynamic };
    struct State {
        Mode mode{};
        bool reflex{}, boost{};
    };
    inline std::atomic<State> state{};

    // One atomic snapshot, in tenths of a frame per second.
    inline std::atomic<uint64_t> counts{};
    inline void publish(double base,double shown){
        counts.store((uint64_t(base*10+.5)<<32) | uint32_t(shown*10+.5));
    }

    std::string overlay(double fps);

    std::string summary(double fps);
}
