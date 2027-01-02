#include "Cafe/HW/Latte/Renderer/Vulkan/BotwWater.h"
#include <cassert>

int main()
{
    for (auto hash : {0xe57a8ad2ff5cb0bcULL, 0x5108f68f7424be0fULL})
    {
        const std::string uv = hash == 0xe57a8ad2ff5cb0bcULL ? "R14i" : "R6i";
        auto read = [&](int unit) {
            return "texture(textureUnitPS" + std::to_string(unit) + ", vec2(intBitsToFloat(" +
                uv + ".x),intBitsToFloat(" + uv + ".y)))";
        };
        const auto depth = "void main(){\nfloat z = " + read(0) + ".x;\n";
        const auto original = depth + "float m = " + read(3) + ".y;\n}";
        auto shader = original;
        assert(!BotwWater::AlignReads(shader, 0) && shader == original);
        auto incomplete = depth;
        assert(!BotwWater::AlignReads(incomplete, hash) && incomplete == depth);
        assert(BotwWater::AlignReads(shader, hash));
        assert(shader.find(uv + ".xy = floatBitsToInt(gl_FragCoord.xy") < shader.find(read(0)));
        assert(shader.ends_with(original.substr(original.find("float z"))));
    }
}
