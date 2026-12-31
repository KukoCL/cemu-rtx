"""Inspect a DLV1 trace offline. No Python dependencies outside the standard library."""
import argparse
import csv
import math
import struct
from pathlib import Path

import hud


def byte(x):
    return max(0, min(255, round(x * 255)))


def analyze(path, scale=16):
    out = path.parent / 'dlss-views'
    out.mkdir(exist_ok=True)
    with path.open('rb') as src, (out / 'metrics.csv').open('w', newline='') as report:
        magic, w, h, ow, oh = struct.unpack('<4s4I', src.read(20))
        if magic != b'DLV1' or not (0 < w <= ow <= 16384 and 0 < h <= oh <= 16384):
            raise ValueError('Invalid trace header')
        cols, rows = (w + 7) // 8, (h + 7) // 8
        count = cols * rows
        writer = csv.writer(report)
        writer.writerow(['frame', 'mean_luma_error', 'depth_rejected', 'slow_rejected',
                         'slow_pinned', 'mean_confidence', 'mean_motion_px'])
        print(f'{w}x{h} -> {ow}x{oh}, {cols}x{rows} samples, vector range +/-{scale} px')
        while token := src.read(8):
            frame, = struct.unpack('<Q', token)
            raw = src.read(count * 48)
            if len(raw) != count * 48:
                raise ValueError(f'Truncated frame {frame}')
            layers = [bytearray() for _ in range(6)]
            rejected = slow = pinned = 0
            error = confidence = motion = 0.
            for vx, vy, z, ok, cx, cy, dx, dy, lum, dl, dz, inside in struct.iter_unpack('<12f', raw):
                # Signed xy in RG, neutral gray at zero. Depth is nonlinear.
                speed = math.hypot(vx, vy)
                motion += speed
                error += dl
                rejected += not ok
                if not ok and .5 <= math.hypot(cx, cy) < w / 320:
                    slow += 1
                    pinned += speed == 0
                trust = inside / (1 + dz + dl / .035)
                confidence += trust
                layers[0].extend([byte(lum)] * 3)
                layers[1].extend([byte(math.sqrt(max(0, 1-z)) * 5)] * 3)
                layers[2].extend((byte(.5 + vx/(2*scale)), byte(.5 + vy/(2*scale)), 128))
                layers[3].extend((byte(.5 + dx/(2*scale)), byte(.5 + dy/(2*scale)), 128))
                layers[4].extend((0, 0, 0) if ok else (255, 85, 30))
                layers[5].extend((byte(1-trust), byte(trust), 40))
            writer.writerow([frame, error/count, rejected/count, slow, pinned, confidence/count, motion/count])
            pixels = bytearray()
            for top in (0, 2, 4):
                for row in range(rows):
                    for layer in layers[top:top+2]:
                        pixels.extend(layer[row*cols*3:(row+1)*cols*3])
            hud.save(out / f'{frame:08}.png', pixels, width=2*cols, height=3*rows)
    print(out)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('path', type=Path)
    parser.add_argument('--scale', type=int, default=16)
    args = parser.parse_args()
    if args.scale <= 0:
        parser.error('Use a positive pixel scale')
    analyze(args.path, args.scale)
