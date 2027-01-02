"""Summarize warm, non-overlapping BOTW shadow timing windows in Cemu logs."""
import argparse
import re
from pathlib import Path
from statistics import mean, median


def seconds(line):
    match = re.match(r'^\[(\d\d):(\d\d):(\d\d\.\d{3})\]', line)
    if match:
        return 3600 * int(match[1]) + 60 * int(match[2]) + float(match[3])


def report(path, start, end):
    lines = path.read_text(encoding='utf-8', errors='replace').splitlines()
    initial = None
    metrics, fps, memory = [], [], {}
    for line in lines:
        if 'BOTW RayQuery bytes:' in line or 'BOTW RayQuery filter bytes:' in line:
            memory.update({k: int(v) for k, v in re.findall(r'(\w+)=(\d+)', line)})
        now = seconds(line)
        if now is None:
            continue
        if initial is None:
            initial = now
        if not start <= (now - initial) % 86400 < end:
            continue
        if 'BOTW shadow profile frame=' in line:
            metrics.append({k: float(v) for k, v in re.findall(r'([\w+]+)=([\d.]+)', line)})
        if match := re.search(r'RTX Lab benchmark base=([\d.]+) FPS', line):
            fps.append(float(match[1]))
    print(path, f'interval=[{start}, {end}) seconds')
    if memory:
        print('Main buffer requests (MiB, no diagnostics)', round(sum(memory.values()) / 2**20, 2))
    if fps:
        print(f'base FPS from RTX meter={median(fps):.2f} ({len(fps)} windows)')
    if not metrics:
        if not fps:
            raise ValueError('No timing samples. Check the interval and enable CEMU_BOTW_SHADOW_PROFILE=1.')
        return
    print(f"{len(metrics)} windows of 120 frames, {sum(int(m['traced']) for m in metrics)} traced")
    print('Median of per-window statistics (ms except baseFPS)')
    for name in ('baseFPS', 'median', 'p95', 'draws', 'dispatch', 'draws+XFB', 'unpack', 'BLAS+TLAS',
                 'rays', 'filter', 'lighting'):
        print(f'{name}={median(m[name] for m in metrics):.3f}', end=' ')
    print()
    total = [m.get('reuseRigid', 0.) + sum(m[k] for k in ('draws+XFB', 'unpack', 'BLAS+TLAS', 'rays', 'filter', 'lighting'))
             for m in metrics]
    print(f'GPU span including native draws and lighting (ms)={mean(total):.3f}')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('logs', type=Path, nargs='+')
    parser.add_argument('--start', type=float, default=0, help='first window end, seconds after launch')
    parser.add_argument('--end', type=float, default=float('inf'), help='exclusive last window end')
    args = parser.parse_args()
    for log in args.logs:
        report(log, args.start, args.end)
