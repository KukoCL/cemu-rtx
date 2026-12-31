"""Read the BOTW Vulkan tone probe. Units are game-relative, never display nits."""
import argparse
import math
import struct
from pathlib import Path


def ufloat(bits, m):
    e = bits >> m
    f = (bits & ((1 << m) - 1)) / (1 << m)
    if e == 31:
        return math.nan if f else math.inf
    return math.ldexp(f + bool(e), max(e, 1) - 15)


rg = [ufloat(i, 6) for i in range(2048)]
blue = [ufloat(i, 5) for i in range(1024)]


def rgb(v):
    return rg[v & 2047], rg[(v >> 11) & 2047], blue[v >> 22]


def compare(scene, packed):
    """Neutral T1 vs a highlight guide. Assume linear C0, no AA or HUD."""
    color = [c / 1023 for c in packed]
    y = sum(c * weight for c, weight in zip(color, (.2126, .7152, .0722)))
    base = 203 + 797 * y**3
    excess = max(scene) - 1
    gain = base
    if excess > 0 and max(color) > 0:
        # Illustrative half-response at 8 units above 1, capped by peak.
        guide = 203 + 797 * excess / (excess + 8)
        gain = max(base, guide / max(color))
    return round(y * base, 1), round(y * gain, 1)


def report(path, rect, step):
    buf = path.read_bytes()
    frame, a, b, f, w, h, g, xres, yres, k = struct.unpack_from("<10I", buf)
    if (f, g, k, xres, yres) != (122, 122, 64, w, h) or min(a, b, w, h) == 0:
        raise ValueError("Unexpected formats or dimensions")
    if len(buf) != 40 + 4 * (a*b + 2*w*h):
        raise ValueError("Incomplete frame")
    data = memoryview(buf)[40:].cast("I")
    low, scene, out = data[:a*b], data[a*b:a*b+w*h], data[a*b+w*h:]
    x0, y0, x1, y1 = rect or (0, 0, w, h)
    if not (0 <= x0 < x1 <= w and 0 <= y0 < y1 <= h and step > 0):
        raise ValueError("Invalid rectangle or sample step")
    print(path, frame, (a, b), (w, h), 'step', step)
    count = above = clipped = 0
    peaks = {}
    reds = {}
    for y in range(y0, y1, step):
        for x in range(x0, x1, step):
            i = y*w+x
            s = rgb(scene[i])
            # Nearest sample for context only. The game may filter this input.
            t = rgb(low[(y*b//h)*a+x*a//w])
            o = tuple((out[i] >> n) & 1023 for n in (0, 10, 20))
            count += 1
            above += max(s) > 1
            clipped += max(o) == 1023
            if o[0] == 1023 and s[0] > 1:
                entry = (s[0], x, y)
                lo, hi = reds.get(o, (entry, entry))
                reds[o] = min(lo, entry), max(hi, entry)
            for label, value in [('max', max(s)), ('warm', s[0]-max(s[1:]))]:
                if label not in peaks or value > peaks[label][0]:
                    peaks[label] = value, x, y, s, t, o
    print('samples', count, 'T1>1', above, 'C0 at limit', clipped)
    if reds:
        o = max(reds, key=lambda key: reds[key][1][0] - reds[key][0][0])
        lo, hi = reds[o]
        if hi[0] > lo[0]:
            print('same C0 RGB', o, 'T1 red min/max with x y', lo, hi)
            for _, x, y in (lo, hi):
                s = rgb(scene[y*w+x])
                print(x, y, 'T1 RGB', s, 'model nits (neutral, guided)', compare(s, o))
    for label, sample in peaks.items():
        print(label, 'value x y T1 T0(nearest) C0', *sample)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('path', type=Path)
    parser.add_argument('--rect', type=int, nargs=4, metavar=('X0', 'Y0', 'X1', 'Y1'))
    parser.add_argument('--step', type=int, default=4)
    args = parser.parse_args()
    report(args.path, args.rect, args.step)
