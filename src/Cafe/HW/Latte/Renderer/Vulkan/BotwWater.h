#pragma once
#include <cstdint>
#include <string>

namespace BotwWater
{
    // BOTW's water material projects the surface into an unjittered UV.
    // Its depth and material copies were rasterized with viewport jitter.
    // Anchor both and the later refraction offsets to the same sample.
    inline bool AlignReads(std::string& source, std::uint64_t hash)
    {
        const char* uv;
        switch (hash)
        {
        case 0xe57a8ad2ff5cb0bcULL: uv = "R14i"; break;
        case 0x5108f68f7424be0fULL: uv = "R6i"; break;
        default: return false;
        }

        const auto main = source.find("void main");
        const auto first = source.find("texture(textureUnitPS0,", main);
        if (first == std::string::npos) return false;
        const auto line = source.rfind('\n', first);
        if (line == std::string::npos || line < main) return false;
        const std::string coords = std::string(", vec2(intBitsToFloat(") + uv + ".x),intBitsToFloat(" + uv + ".y)))";
        if (source.find("texture(textureUnitPS0" + coords, first) != first ||
            source.find("texture(textureUnitPS3" + coords, first) == std::string::npos)
            return false;
        source.insert(line+1, std::string(uv) + ".xy = floatBitsToInt(gl_FragCoord.xy / vec2(textureSize(textureUnitPS0,0)));\n");
        return true;
    }
}
