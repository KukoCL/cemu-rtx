"""Inspect a local BOTW XFB capture. Requires NumPy and Pillow."""
import argparse
import base64
from collections import Counter
import json
from pathlib import Path
import numpy as np
from PIL import Image, ImageDraw


class Frame:
    def __init__(self, path):
        self.path = Path(path)
        rows = [line.split() for line in self.path.read_text().splitlines()]
        c, *layers = rows[:4]
        assert c[0] == 'C' and rows[-1][0] == 'S'
        self.number, self.w, self.h, df, cf = map(int, c[1:6])
        self.scale, self.offset, self.sy, self.jx, self.jy = map(float, c[6:11])
        self.eye = np.array(c[11:14], float)
        self.vp = np.array(c[14:], float).reshape(4, 4)
        self.axis = np.array(layers[0][4:7], float)
        self.depth, self.color, self.mask = None, None, None
        self.draws = Counter()
        self.triangles = {}
        self.occluders = []
        self.observations, self.batches = [], []
        self.face, self.rejected, self.probes = None, None, None
        self.phase5 = len(rows[-1]) > 6
        opaque = {'4bb6941b27060105', '4bb2141b26860105', '48328e60d0a4b946', '96f90d34063bc546',
                  'cf7b4053fa866590', 'd1e8d7233d1c1', '420ef41bc17cc314', '5a5d903ced34d3a3'}
        with self.path.with_suffix('.bin').open('rb') as data:
            def pixels(dtype):
                return np.fromfile(data, dtype, self.w * self.h).reshape(self.h, self.w)
            if df:
                self.depth = (pixels('<u4') & 0xffffff) / 16777215 if df == 129 else pixels('<f4')
            if cf:
                packed = pixels('<u4')
                self.color = np.stack([((packed >> b) & 1023) >> 2 for b in (0, 10, 20)], -1).astype('uint8')
            for d in rows[4:-1]:
                if d[0] == 'O':
                    self.observations.append((int(d[1]), *d[2:]))
                    continue
                assert d[0] == 'D'
                layer, vs = int(d[1]), d[2]
                mode, count, instances, continued, written, needed = map(int, d[4:10])
                self.draws[continued] += 1
                assert written == needed
                if mode == 4:
                    assert count // 3 * instances == written
                clip = np.fromfile(data, '<f4', written * 12).reshape(-1, 4)
                matrix = np.array(layers[layer][7:], float).reshape(4, 4)
                h = clip @ np.linalg.inv(matrix).T
                valid = np.isfinite(h).all(1) & (np.abs(h[:, 3]) > 1e-8)
                valid &= (np.abs(h[:, :3]) <= 100000 * np.abs(h[:, 3:])).all(1)
                keep = valid.reshape(-1, 3).all(1)
                h = h.reshape(-1, 3, 4)[keep]
                world = h[:, :, :3] / h[:, :, 3:]
                self.triangles.setdefault((layer, vs), []).append(world)
                if self.phase5:
                    group, used = map(int, d[10:12])
                    stride = int(d[15]) if len(d) > 15 else 1
                    disabled = np.zeros(written, dtype=bool)
                    if stride == 4:
                        v = clip.reshape(-1, 3, 4)
                        disabled = (v == v[:, :1]).all((1, 2)) & (v[:, 0, [0, 1, 3]] == 0).all(1)
                    coords = None
                    if group == 2:
                        coords = np.fromfile(data, '<f4', written * 6 * stride).reshape(-1, 3, 2 * stride)
                        assert np.isfinite(coords[keep]).all() and np.isfinite(float(d[14]))
                    if used:
                        assert mode == 4 and layer < 2 and (keep | disabled).all(), 'Unexpected BLAS geometry'
                    # Inactive instances retain their primitive IDs in the GPU's
                    # direct build. Mirror them with zero-area faces for the CPU.
                    packed_world = np.zeros((written, 3, 3))
                    packed_world[keep] = world
                    self.batches.append(dict(layer=layer, vs=vs, ps=d[3], group=group, used=used,
                                             mesh=d[12], texture=d[13], ref=float(d[14]), uv=coords,
                                             second=d[16] if len(d) > 16 else '0', keep=keep, inactive=disabled.sum(),
                                             instances=instances, world=packed_world))
                elif mode == 4 and layer < 2 and vs in opaque:
                    self.occluders.append(world)
            self.active = sorted((b for b in self.batches if b['used']), key=lambda b: b['group'])
            if self.phase5:
                self.occluders = [b['world'] for b in self.active]
                self.opaque_count = sum(len(b['world']) for b in self.active if b['group'] != 2)
                inactive = sum(b['inactive'] for b in self.batches)
                if len(rows[-1]) > 7:
                    assert inactive == int(rows[-1][7])
                print('omitted near draws', rows[-1][6], 'inactive instance triangles', inactive)
            for key in self.triangles:
                self.triangles[key] = np.concatenate(self.triangles[key])
            self.total, invalid, over, skipped = map(int, rows[-1][1:5])
            assert self.total == sum(map(len, self.triangles.values()))
            print(f'frame={self.number} triangles={self.total} draws={self.draws} invalid={invalid} overflow={over} skipped={skipped}')
            if len(rows[-1]) > 5 and int(rows[-1][5]):
                self.mask = pixels('<u4')
                if self.phase5:
                    self.face = (self.mask >> 3).astype(np.int32) - 1
                    self.rejected = (self.mask & 4) != 0
                    self.mask &= 3
                    assert np.array_equal(self.face >= 0, self.mask == 1)
                    assert self.face.max() < sum(map(len, self.occluders))
                    if len(rows[-1]) > 8 and int(rows[-1][8]):
                        n = int(rows[-1][8])
                        assert n == sum(map(len, self.occluders)) - self.opaque_count
                        self.probes = np.fromfile(data, '<u4', n * 3).reshape(n, 3)
            assert not data.read(1), 'Unexpected capture byte count'

    def project(self, vertices):
        h = vertices @ self.vp[:, :3].T + self.vp[:, 3]
        with np.errstate(divide='ignore', invalid='ignore'):
            xy = h[..., :2] / h[..., 3:] * (1, self.sy)
            xy = (xy + 1) * (.5 * self.w, .5 * self.h) + (self.jx, self.jy)
        return xy, h[..., 3]

    def check(self, tris):
        # Compare projected triangle centres to independent camera depth.
        # Report occlusion separately. No light-space round trip as evidence.
        xy, distance = self.project(tris.mean(1))
        inside = ((xy >= 0) & (xy < (self.w, self.h))).all(1) & (distance > 0)
        x, y = xy[inside].astype(int).T
        if not x.size:
            return x, y, np.empty(0)
        clip_z = self.depth[y, x].astype(float) * self.scale + self.offset
        ndc = np.column_stack(((x + .5 - self.jx)*2/self.w - 1,
                               ((y + .5 - self.jy)*2/self.h - 1)*self.sy, clip_z, np.ones(x.size)))
        measured = 1 / (ndc @ np.linalg.inv(self.vp)[3])
        return x, y, distance[inside] - measured

def common(a, b):
    # Independent world-space check. Only pair points in the same 2 cm
    # voxel. The distance statistic is conditional on that correspondence.
    def index(p):
        q = np.rint(p * 50).astype(np.int64)
        return np.unique(q @ np.array([1, 1 << 21, 1 << 42]), return_index=True)
    ka, ia = index(a)
    kb, ib = index(b)
    keys, ai, bi = np.intersect1d(ka, kb, assume_unique=True, return_indices=True)
    if not len(keys):
        return 'no common voxels'
    e = np.linalg.norm(a[ia[ai]] - b[ib[bi]], axis=1)
    return f'{len(e)}/{len(ka)} voxels, median={np.median(e):.6f}, p95={np.percentile(e,95):.6f}'


def nearby(f):
    """Local coordinates around the recorded eye, shared by both inspectors."""
    palette = {'48328e60d0a4b946': (87, 156, 145), '4bb6941b27060105': (222, 175, 111),
               '4bb2141b26860105': (167, 185, 196), '96f90d34063bc546': (252, 132, 69)}
    for (layer, vs), tris in f.triangles.items():
        if layer != 0:
            continue
        offset = tris - f.eye
        keep = (np.linalg.norm(offset.mean(1), axis=1) < 25) & (np.abs(offset[:, :, 1]).max(1) < 19)
        t = offset[keep]
        if len(t):
            yield vs, t, palette.get(vs, (155, 208, 226))


def viewer(f, output):
    """Generate a self-contained, offline inspection view of the local crop."""
    groups = []
    for vs, t, rgb in nearby(f):
        bounds = [t.min((0, 1)).tolist(), t.max((0, 1)).tolist()]
        groups.append(dict(vs=f'{int(vs, 16):016x}', color=rgb, count=len(t), bounds=bounds,
                           data=base64.b64encode(t.astype('<f4').tobytes()).decode('ascii')))
    if not groups:
        raise ValueError('No local triangles in layer zero')
    groups.sort(key=lambda g: -g['count'])
    data = dict(frame=f.number, groups=groups, axis=f.axis.tolist(), eye=f.eye.tolist())
    html = Path(__file__).with_name('shadow_view.html').read_text(encoding='utf-8')
    target = output / f'{f.number}-viewer.html'
    target.write_text(html.replace('/*CAPTURE*/', json.dumps(data, allow_nan=False)), encoding='utf-8')
    print(f'3D view {target} triangles={sum(g["count"] for g in groups)}')


def independent(f, output, yaw):
    """Orthographic camera independent of both game VP and light VP."""
    w, h = 1600, 960
    yaw = np.deg2rad(yaw)
    right = np.array([np.cos(yaw), 0, -np.sin(yaw)])
    front = np.array([np.sin(yaw), .68, np.cos(yaw)])
    front /= np.linalg.norm(front)
    up = np.cross(front, right)
    basis = np.array([right, -up, front])
    groups = []
    for _, t, color in nearby(f):
        normal = np.cross(t[:, 1]-t[:, 0], t[:, 2]-t[:, 0])
        normal /= np.maximum(1e-12, np.linalg.norm(normal, axis=1))[:, None]
        n = normal * np.sign(normal @ front)[:, None]
        shade = np.clip(.54 + .39 * (n @ np.array([-.6, .7, .38])) + .15 * (n @ front), .20, 1.12)
        rgb = (shade[:, None] * color).clip(0, 255).astype('uint8')
        points = t @ basis.T
        pos = (points[:, :, :2]*46 + (w*.5, h*.4)).round().astype(int)
        groups.extend(zip(points[:, :, 2].mean(1), pos.reshape(-1, 6).tolist(), rgb.tolist()))
    out = Image.new('RGB', (w, h), (11, 20, 34))
    draw = ImageDraw.Draw(out)
    for _, points, color in sorted(groups, key=lambda tri: tri[0]):
        draw.polygon(points, tuple(color), tuple(int(c*.66) for c in color))
    out.save(output / f'{f.number}-mesh.png')


def inspect(f, output, yaw):
    def cloud(layer):
        return np.vstack([t.reshape(-1, 3) for (l, v), t in f.triangles.items() if l == layer])
    if not f.w:
        print('No camera in this capture')
        return
    print('eye', f.eye, 'light', f.axis)
    if any(l == 0 for l, _ in f.triangles):
        independent(f, output, yaw)
        for layer in (1, 2):
            if any(l == layer for l, _ in f.triangles):
                print('0 vs', layer, common(cloud(0), cloud(layer)))
    base = f.color if f.color is not None else np.repeat((255 * f.depth)[:, :, None], 3, axis=2).astype('uint8')
    overlay = Image.fromarray((base * .66).astype('uint8'))
    draw = ImageDraw.Draw(overlay)
    Image.fromarray(base).save(output / f'{f.number}-scene.png')
    for vs in sorted(set(vs for l, vs in f.triangles)):
        tris = np.concatenate([t for (l, v), t in f.triangles.items() if v == vs])
        x, y, error = f.check(tris)
        ok = np.abs(error) < .10
        for a, b in zip(x[ok].tolist(), y[ok].tolist()):
            draw.ellipse((a-1, b-1, a+1, b+1), fill=(77, 255, 226))
        median = np.median(abs(error[ok])) if ok.any() else np.nan
        print(f'{vs:0>16} triangles={len(tris)} on_screen={len(x)} aligned={ok.sum()} '
              f'front={(error <= -.10).sum()} behind={(error >= .10).sum()} median_aligned={median:.5f}')
    overlay.save(output / f'{f.number}-projected.png')
    if f.mask is not None:
        print('mask', np.unique(f.mask, return_counts=True))
        Image.fromarray(np.where(f.mask == 1, 0, 255).astype('uint8')).save(output / f'{f.number}-mask.png')


def cpu_intersections(f, direction, mesh=None):
    """Independent float64 intersection test against the captured triangle soup."""
    if f.mask is None or f.depth is None:
        raise ValueError('Ray validation needs a traced capture with camera depth')
    candidates = np.concatenate((mesh if mesh is not None else f).occluders)
    if not f.phase5 and len(candidates) > 196608:
        raise ValueError('Coverage capped in this frame, use an uncapped capture')
    a, b, c = candidates.transpose(1, 0, 2)
    edge1, edge2 = b - a, c - a
    cross = np.cross(direction, edge2)
    dot = lambda u, v: np.einsum('ij,ij->i', u, v)
    det = dot(edge1, cross)
    inv_det = np.divide(1., det, where=np.abs(det) > 1.e-12, out=np.zeros_like(det))
    inverse = np.linalg.inv(f.vp)

    def point(x, y):
        z = float(f.depth[y, x])
        h = inverse @ np.array([(x+.5-f.jx)*2/f.w-1, ((y+.5-f.jy)*2/f.h-1)*f.sy,
                                z*f.scale+f.offset, 1])
        return h[:3] / h[3]

    def hit(x, y, details=False):
        p = point(x, y)
        if np.linalg.norm(p-f.eye) > 80:
            return np.empty(0, dtype=int) if details else False
        dx, dy = point(min(x+1, f.w-1), y)-p, point(x, min(y+1, f.h-1))-p
        n = np.cross(dx, dy)
        if n@n > 1.e-16 and dx@dx < .25 and dy@dy < .25:
            p += n * np.sign(n@direction) * (.018 / np.linalg.norm(n))
        # Möller-Trumbore, no back-face culling. For phase 5 return all
        # geometric candidates. The texture lookup is done only on the GPU.
        s = p-a
        u = dot(s, cross) * inv_det
        keep = (u >= 0) & (u <= 1) & (inv_det != 0)
        q = np.cross(s[keep], edge1[keep])
        v = np.einsum('ij,j->i', q, direction) * inv_det[keep]
        distance = dot(edge2[keep], q) * inv_det[keep]
        valid = (v >= 0) & (u[keep]+v <= 1) & (distance >= .035) & (distance <= 100)
        return np.flatnonzero(keep)[valid] if details else bool(np.any(valid))

    return hit, len(candidates)


def validate_rays(f, per_class):
    hit, count = cpu_intersections(f, f.axis)
    rng = np.random.default_rng(17)
    if f.phase5:
        # An opaque intersection always blocks. An alpha miss requires a
        # cutout on the ray and no opaque intersection anywhere behind it.
        groups = {'opaque hit': (f.face >= 0) & (f.face < f.opaque_count),
                  'cutout hit': f.face >= f.opaque_count,
                  'through hole': f.rejected & (f.face < 0),
                  'clear': ~f.rejected & (f.face < 0)}
        checked = 0
        for name, mask in groups.items():
            cells = np.flatnonzero(mask & (f.depth > 0) & (f.depth < 1))
            if not len(cells):
                print(f'{name} no samples')
                continue
            samples = rng.choice(cells, min(len(cells), per_class), replace=False)
            checked += len(samples)
            matches = 0
            for index, k in enumerate(samples):
                y, x = divmod(int(k), f.w)
                faces = hit(x, y, True)
                if f.face[y, x] >= 0:
                    agreed = f.face[y, x] in faces
                else:
                    agreed = not np.any(faces < f.opaque_count) and bool(len(faces)) == f.rejected[y, x]
                if not agreed and index - matches < 5:
                    print(f'{name} mismatch pixel=({x},{y}) GPU face={f.face[y, x]} '
                          f'CPU candidates={faces[:10].tolist()} opaque limit={f.opaque_count}')
                matches += int(agreed)
            print(f'{name} CPU geometry matches={matches}/{len(samples)} rays={len(cells)} triangles={count}')
            if matches < .98 * len(samples):
                raise ValueError(f'Ray query mismatch in {name}')
        if not checked:
            raise ValueError('No pixels with usable depth for ray validation')
        return
    for expected in (True, False):
        cells = np.flatnonzero(((f.mask == 1) == expected) & (f.depth > 0) & (f.depth < 1))
        samples = rng.choice(cells, min(len(cells), per_class), replace=False)
        matches = sum(hit(int(k % f.w), int(k // f.w)) == expected for k in samples)
        print(f'GPU hit={expected} CPU agree={matches}/{len(samples)} triangles={count}')
        if not len(samples) or matches < .98 * len(samples):
            raise ValueError('Ray query mismatch')


def check_sun(a, b, rect, samples):
    """Freeze receivers and geometry in a. Only rotate the CPU rays to b's sun."""
    if any(any(batch['group'] == 2 for batch in f.active) for f in (a, b)):
        raise ValueError('The frozen-sun CPU test requires opaque geometry')
    if a.mask is None or b.mask is None or a.mask.shape != b.mask.shape:
        raise ValueError('Need two traced frames with equal resolution')
    if not np.allclose(a.eye, b.eye, rtol=0, atol=1.e-4) or not np.allclose(a.vp[[0, 1, 3]], b.vp[[0, 1, 3]]):
        raise ValueError('Use the same camera position and orientation for both frames')
    x, y, w, h = rect
    if min(x, y) < 0 or min(w, h) < 1 or x+w > a.w or y+h > a.h:
        raise ValueError('Invalid receiver region')
    region = np.s_[y:y+h, x:x+w]
    orig, later = a.mask[region] == 1, b.mask[region] == 1
    changed = np.argwhere(orig != later)
    if not len(changed) or np.allclose(a.axis, b.axis):
        raise ValueError('Need two distinct light directions and a moving shadow')
    rng = np.random.default_rng(17)
    selected = rng.choice(len(changed), min(samples, len(changed)), replace=False)
    pixels = [(int(i), int(j)) for i, j in changed[selected]]
    before, count = cpu_intersections(a, a.axis)
    after, _ = cpu_intersections(a, b.axis)
    unmatched = [(i, j) for i, j in pixels
                 if (before(x+j, y+i), after(x+j, y+i)) != (orig[i, j], later[i, j])]
    both = len(pixels) - len(unmatched)
    print(f'Frozen frame={a.number} triangles={count} region={rect} changed GPU pixels={len(changed)}/{w*h}')
    print(f'Only sun from frame={b.number} CPU reproduces both GPU states={both}/{len(pixels)} changed samples')
    if not both:
        raise ValueError('No verified moving shadow in this region')
    if unmatched:
        for label, receiver, mesh in [('receivers', b, a), ('occluders', a, b), ('both', b, b)]:
            trace, _ = cpu_intersections(receiver, b.axis, mesh)
            agree = sum(trace(x+j, y+i) == later[i, j] for i, j in unmatched)
            print(f'Using later {label} in the CPU test matches later GPU state for {agree}/{len(unmatched)} remaining samples')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('files', nargs='+', type=Path)
    parser.add_argument('--out', type=Path, required=True)
    parser.add_argument('--yaw', type=float, default=42)
    parser.add_argument('--viewer', action='store_true', help='also write an interactive local 3D view of the near cascade')
    parser.add_argument('--rays', type=int, default=0, help='check up to N rays per hit or miss category against CPU intersections')
    parser.add_argument('--sun-region', type=int, nargs=4, metavar=('X', 'Y', 'W', 'H'),
                        help='test two light directions on the first frame in a region of two fixed-camera captures')
    args = parser.parse_args()
    if args.sun_region and len(args.files) != 2:
        parser.error('--sun-region requires two frames')
    args.out.mkdir(parents=True, exist_ok=True)
    previous = None
    for path in args.files:
        f = Frame(path)
        inspect(f, args.out, args.yaw)
        if args.viewer:
            viewer(f, args.out)
        if args.rays:
            validate_rays(f, args.rays)
        if previous is not None:
            if args.sun_region:
                check_sun(previous, f, args.sun_region, args.rays or 128)
            print('camera displacement', np.linalg.norm(f.eye - previous.eye))
            for name in ('4bb6941b27060105', '48328e60d0a4b946', '4bb2141b26860105'):
                key = (0, name)
                if key in previous.triangles and key in f.triangles:
                    print(name, 'vs prior frame', common(previous.triangles[key].reshape(-1, 3),
                                                         f.triangles[key].reshape(-1, 3)))
        previous = f


if __name__ == '__main__':
    main()
