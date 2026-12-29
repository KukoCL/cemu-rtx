#include "Common/precompiled.h"
#include "config/BotwRtxMode.h"
#include "config/BotwFps.h"
#include "Cafe/HW/Latte/Renderer/Vulkan/BotwFramePolicy.h"

using namespace BotwRtxMode;

constexpr auto ada = "NVIDIA GeForce RTX 4080";
constexpr auto blackwell = "NVIDIA GeForce RTX 5090";
static_assert(GenerationLimit(ada, false) == X2);
static_assert(GenerationLimit(ada, true) == X6);
static_assert(GenerationLimit(blackwell, false) == X6);
static_assert(GenerationLimit("NVIDIA GeForce RTX 3080", true) == Off);
static_assert(GenerationLimit("", true) == X2);
static_assert(LimitGeneration(Dynamic, BotwFramePolicy::maximum(0)) == Off);
static_assert(LimitGeneration(Dynamic, BotwFramePolicy::maximum(1)) == X2);
static_assert(LimitGeneration(Dynamic, BotwFramePolicy::maximum(2)) == Dynamic);
static_assert(LimitGeneration(Dynamic, GenerationLimit(blackwell, false)) == Dynamic);
static_assert(LimitGeneration(Off, X2) == Off);
static_assert(LimitGeneration(X6, X2) == X2);
static_assert(LimitGeneration(X2, X6) == X2);
static_assert(LimitGeneration(X6, X4) == X4);
static_assert(EffectiveReflex(Reflex::Off, false) == Reflex::Off);
static_assert(EffectiveReflex(Reflex::Off, true) == Reflex::On);
static_assert(EffectiveReflex(Reflex::On, true) == Reflex::On);
static_assert(EffectiveReflex(Reflex::Boost, true) == Reflex::Boost);
static_assert(EffectiveReflex(Reflex::Boost, false) == Reflex::Boost);

int main()
{
    for (auto generation : Generations)
        for (auto reflex : { "0", "1", "2" })
        {
            Settings s;
            s.set("reflex", reflex);
            s.set("generation", generation);
            assert(unsigned(s.reflex) == unsigned(reflex[0] - '0'));
            assert(Generations[s.generation] == generation);
            assert(s.serialize().find(fmt::format("reflex={}\ngeneration={}\n", reflex, generation)) != std::string::npos);
        }
    Settings s;
    s.set("reflex", "bad");
    assert(s.reflex == Reflex::Off);
}
