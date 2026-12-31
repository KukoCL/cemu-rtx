"""Compare FPS over complete 120-frame windows from matched Cemu benchmark logs."""
import argparse
import re
import statistics
from pathlib import Path


def seconds(line):
    h, m, s = map(float, line[1:13].split(':'))
    return h * 3600 + m * 60 + s


def sample(path, start, end):
    lines = path.read_text(encoding='utf-8', errors='replace').splitlines()
    origin = seconds(lines[0])
    fps, flow = [], []
    mode = size = None
    complete = False
    last = 0
    settings = set()
    for line in lines:
        if 'RTX Lab Streamline' in line and 'mode=' in line:
            mode = line.split('mode=')[-1]
        if 'RTX Lab DLSS supported' in line:
            size = line.split('requested ')[1].split(',')[0]
        if 'frames written:' in line:
            complete = int(line.split()[-1]) > 0
        if any(key in line for key in ('Using GPU:', 'Driver version:', 'RTX Lab Reflex low latency=',
                                       'Vulkan HDR:', 'Set vsync frequency', 'RTX Lab packed DLSS')):
            settings.add(line[15:])
        if 'FG=true' in line or re.search(r'FG [2-9]x active=true', line):
            raise ValueError(f'FG enabled in {path}')
        if 'RTX Lab benchmark base=' in line:
            value = float(line.split('base=')[1].split()[0])
            t = (seconds(line) - origin) % 86400
            last = t
            if value > 0 and start <= t - 120/value and t <= end:
                fps.append(value)
        if 'RTX GPU ms' in line and start <= (seconds(line) - origin) % 86400 <= end:
            flow.append(float(line.split('flow=')[1].split()[0]))
    if not (complete and mode and size and fps and flow and last >= end-1):
        raise ValueError(f'Incomplete benchmark in {path}')
    return (mode, size, sorted(settings)), len(fps), statistics.harmonic_mean(fps), statistics.mean(flow)


def compare(before, after, start, end):
    reference = None
    means = []
    for group in (before, after):
        values = []
        for path in group:
            setup, windows, fps, flow = sample(path, start, end)
            if reference is None:
                reference = setup
                print(*setup[:2], f'{start:g}-{end:g} s')
            elif setup != reference:
                raise ValueError(f'Incompatible configuration in {path}')
            print(f'{path}  {windows} x 120  {fps:.2f} FPS  flow {flow:.3f} ms')
            values.append(fps)
        means.append(statistics.mean(values))
    change = (means[1]/means[0] - 1)*100
    print(f'{means[0]:.2f} -> {means[1]:.2f} FPS ({change:+.2f}%)')
    return change >= -2


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ('before', 'after'):
        parser.add_argument('--'+name, type=Path, nargs='+', required=True)
    parser.add_argument('--start', type=float, default=29)
    parser.add_argument('--end', type=float, default=58)
    args = parser.parse_args()
    raise SystemExit(0 if compare(**vars(args)) else 1)
