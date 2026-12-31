"""Test the output shader's scalar gain with MSVC (Developer Shell) or a C++20 compiler."""
import os
from pathlib import Path
import subprocess
import tempfile

SOURCE = Path(__file__).resolve().parents[2] / "src/Cafe/HW/Latte/Renderer/RendererOuputShader.cpp"
HEADER = """
#include <algorithm>
#include <array>
#include <cassert>
#include <cmath>
#include <cstdio>
using std::exp2;
using std::min;
using std::max;
"""

TEST = r"""
int main()
{
    for (float weight : {0.f, .2f, .5f, 1.f})
    for (float high : {.65f, .9f, 1.f}) {
        float prior = 220.f;
        for (float energy : {0.f, 1.f, 2.f, 6.9375f, 47.f, 184.f, 65504.f}) {
            // Match the shader's smoothstep(1, 3, energy) gate.
            float t = std::clamp((energy - 1.f) / 2.f, 0.f, 1.f);
            float gain = botwGain(220.f, high, energy, 203.f, 1000.f, weight * t*t*(3-2*t));
            assert(gain >= prior && gain * high <= 1000.001f);
            if (!weight || energy <= 1) assert(gain == 220.f);
            prior = gain;
        }
    }
    constexpr float inputs[] = {0, .02f, .18f, .50f, .75f, .90f, 1};
    constexpr float reference[] = {0, 3.20f, 29.26f, 107.50f, 259.22f, 432.68f, 600};
    for (unsigned i = 0; i < std::size(inputs); ++i) {
        float y = inputs[i];
        assert(std::abs(y * hdrGain(y, y, 160, 600, 0) - reference[i]) < .0051f);
    }

    for (float paper : {80.f, 160.f, 203.f, 500.f})
    for (float peak : {200.f, 500.f, 600.f, 1000.f, 4000.f}) {
        if (paper > peak) continue;
        for (int step = -100; step <= 100; ++step) {
            float ev = step / 100.f;
            float previous = 0;
            for (int i = 0; i <= 4096; ++i) {
                float y = i / 4096.f;
                float nits = y * hdrGain(y, y, paper, peak, ev);
                assert(std::isfinite(nits) && nits >= previous && nits <= peak);
                if (i == 0) assert(nits == 0);
                if (i == 4096) assert(nits == peak);
                if (step == 0) assert(nits == y * (paper + (peak - paper) * y*y*y));
                previous = nits;
            }

            for (auto rgb : {std::array{1.f, 0.f, 0.f}, std::array{0.f, 1.f, 0.f},
                             std::array{0.f, 0.f, 1.f}, std::array{1.f, .96f, .03f},
                             std::array{.01f, .21f, .98f}, std::array{1.f, 0.f, 1.f}}) {
                float y = .2126f * rgb[0] + .7152f * rgb[1] + .0722f * rgb[2];
                float gain = hdrGain(y, *std::max_element(rgb.begin(), rgb.end()), paper, peak, ev);
                for (float c : rgb)
                    assert(c * gain >= 0 && c * gain <= peak + .001f);
            }
        }

        for (float ev : {0.f, .25f}) {
            float gray = .18f * hdrGain(.18f, .18f, paper, peak, ev);
            float original = paper * .18f + (peak - paper) * std::pow(.18f, 4.f);
            assert(std::abs(gray - original * exp2(ev)) < .001f);
            if (peak == 600 && (paper == 160 || paper == 203))
                std::printf("%.0f nits / %+.2f EV -> 18%% gray %.3f nits\n", paper, ev, gray);
        }
    }
}
"""


def main():
    source = SOURCE.read_text(encoding="utf-8")
    start = source.index("float hdrGain(")
    end = source.index("\n}", start) + 2
    with tempfile.TemporaryDirectory() as directory:
        folder = Path(directory)
        (folder / "curve.cpp").write_text(HEADER + source[source.index("float botwGain("):source.index("float recoverHighlights(")] + source[start:end] + TEST, encoding="utf-8")
        if os.name == "nt":
            command = ["cl", "/nologo", "/std:c++20", "/EHsc", "/O2", "curve.cpp"]
        else:
            command = [os.environ.get("CXX", "c++"), "-std=c++20", "-O2", "curve.cpp", "-o", "curve"]
        subprocess.run(command, cwd=folder, check=True)
        subprocess.run([folder / ("curve.exe" if os.name == "nt" else "curve")], cwd=folder, check=True)


if __name__ == "__main__":
    main()
