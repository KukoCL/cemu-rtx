"""Audit BOTW caster coverage using shadow_capture.py's local frame reader."""
import argparse
from collections import Counter, defaultdict
from pathlib import Path

import numpy as np
from PIL import Image

from shadow_capture import Frame


SKINNED = {'96f90d34063bc546', '6be0c28d25ef3b56', 'c09748fa9bf31604',
           '26ee2b945e674797', 'dee02bbc68714b0e', 'd3311f77a58ed122', '62c5e9b745d067a5'}
COLORS = {'tracked': (255, 82, 61), 'skinned': (255, 191, 67), 'instanced': (205, 116, 255),
          'foliage': (82, 193, 114), 'other cutout': (68, 156, 240), 'opaque': (150, 158, 177)}


def category(b, track):
    if b['mesh'] in track:
        return 'tracked'
    if b['vs'] in SKINNED:
        return 'skinned'
    if b['instances'] > 1:
        return 'instanced'
    if b['ps'] == '19838db2b183a521':
        return 'foliage'
    return 'other cutout' if b['group'] in (2, 4) else 'opaque'


def duplicates(frame):
    """One-to-one pairing across cascades, including repeated uses of one mesh.

    A matching address alone cannot distinguish two rocks. Also require the
    same vertex order, world positions within .002 units, material and interpolants.
    This is a conservative count of coincident faces, not a runtime cull.
    """
    near = defaultdict(list)
    count = 0
    for b in sorted(frame.active, key=lambda v: v['layer']):
        key = tuple(b[k] for k in ('mesh', 'vs', 'ps', 'texture', 'second', 'ref', 'strict')) + (len(b['world']),)
        world = b['world']
        valid = b['keep'] & (world != world[:, :1]).any((1, 2))
        if b['layer'] == 0:
            near[key].append((b, valid))
            continue
        for other, unused in near[key]:
            same = valid & unused
            same &= (np.linalg.norm(world - other['world'], axis=2) <= .002).all(1)
            if b['uv'] is not None:
                same &= (np.abs(b['uv'] - other['uv']) < 1e-5).all((1, 2))
            count += int(same.sum())
            unused[same] = valid[same] = False
            if not valid.any():
                break
    return count


def offscreen(frame, triangles):
    """All three vertices lie outside the same camera plane, in homogeneous space."""
    pos = triangles @ frame.vp[:, :3].T + frame.vp[:, 3]
    w = pos[:, :, 3]
    outside = (w <= 0).all(1)
    for i in (0, 1):
        outside |= (pos[:, :, i] > w).all(1) | (pos[:, :, i] < -w).all(1)
    return outside


def check_faces(frame, triangles, selected):
    """Intersect the reported face for every selected pixel in double precision."""
    def dot(a, b):
        return np.sum(a*b, axis=1)

    indices = np.flatnonzero(selected)
    matches = 0
    for start in range(0, len(indices), 65536):
        y, x = np.divmod(indices[start:start+65536], frame.w)
        p, t_min, _ = frame.origins(x, y, frame.axis)
        a, b, c = triangles[frame.face[y, x]].transpose(1, 0, 2)
        h = np.cross(frame.axis, c-a)
        q = np.cross(p-a, b-a)
        det = dot(b-a, h)
        with np.errstate(divide='ignore', invalid='ignore'):
            u, v, t = dot(p-a, h)/det, (q @ frame.axis)/det, dot(c-a, q)/det
        matches += int(((u >= 0) & (v >= 0) & (u+v <= 1) & (t >= t_min) & (t <= max(100, frame.limit))).sum())
    return matches, len(indices)


def check_materials(frame):
    """Compare directed Ray Query results to the guest alpha expressions.

    The original GPU samplers supply the two raw taps at the known interior
    point. Recompute the interpolated opacity and comparison independently.
    """
    stats = defaultdict(Counter)
    examples = 0
    start = 0
    for b in frame.active:
        if b['group'] not in (2, 4):
            continue
        n = len(b['world'])
        samples = frame.probes[start:start+n]
        start += n
        status = samples[:, 0]
        assert (status <= 3).all() and not status[~b['keep']].any()
        alpha, second = samples[:, 1:].view('<f4').T
        valid = (status == 1) | (status == 2)
        assert np.isfinite(alpha[valid]).all() and np.isfinite(second[valid]).all()
        if b['uv'].shape[2] == 8:
            factors = np.einsum('ijk,j->ik', b['uv'][:, :, 4:7], np.array([.5, .25, .25], dtype=np.float32))
            x, y, fade = factors.T
            opacity = fade * np.clip(x * (y * (alpha * second)), 0, 1)
            kind = 'vertex opacity + two textures' if b['second'] != '0' else 'vertex opacity + one texture'
        else:
            opacity = alpha
            kind = 'simple alpha'
        expected = opacity > b['ref'] if b['strict'] else opacity >= b['ref']
        kind += ' >' if b['strict'] else ' >='
        for i in np.flatnonzero(valid & (expected != (status == 1)))[:5 - examples]:
            print(f'directed mismatch mesh={b["mesh"]} layer={b["layer"]} face={i} '
                  f'CPU alpha={opacity[i]:.8f} ref={b["ref"]} GPU blocked={status[i] == 1}')
            examples += 1
        stats[kind].update(hit=int((status == 1).sum()), reject=int((status == 2).sum()),
                           degenerate=int((status == 0).sum()), no_candidate=int((status == 3).sum()),
                           agree=int(((expected == (status == 1)) & valid).sum()))
    for kind, s in stats.items():
        count = s['hit'] + s['reject']
        print(f'directed {kind} CPU comparison={s["agree"]}/{count}', dict(s))
        if not count or s['agree'] < .98*count or s['no_candidate'] > .02*count:
            raise ValueError(f'Directed material test failed for {kind}')


def deformation(frame, previous):
    """Compare corresponding vertices after removing translation and rotation.

    Only compare unique draws with the same topology in the first cascade.
    Two objects sharing a mesh cannot safely be paired by submission order.
    """
    parts = defaultdict(list)
    for b in frame.active:
        if b['layer'] == 0 and b['vs'] in SKINNED and b['instances'] == 1 and b['keep'].all():
            parts[b['mesh'], b['vs'], len(b['world'])].append(b['world'].reshape(-1, 3))
    current = {key: draws[0] for key, draws in parts.items() if len(draws) == 1}
    for key in sorted(current.keys() & previous.keys(), key=lambda k: -k[2])[:3]:
        a, b = previous[key], current[key]
        delta = np.linalg.norm(b.mean(0) - a.mean(0))
        a, b = a - a.mean(0), b - b.mean(0)
        u, _, vh = np.linalg.svd(a.T @ b)
        if np.linalg.det(u @ vh) < 0:
            u[:, -1] *= -1
        rms = np.sqrt(np.mean(np.sum((a @ (u @ vh) - b)**2, axis=1)))
        print(f'pose vs prior frame mesh={key[0]} triangles={key[2]} centre shift={delta:.5f} '
              f'after rigid fit RMS={rms:.5f}')
    return current


def edge_width(vertices, axis, radius, lift):
    """Project a fixed opaque mesh on a level plane using 512 solar directions.

    Hold its orientation and the sun fixed, vary only separation. Measure
    the 10th to 90th percentile spread of the rightmost projected point.
    This controls for changes in the camera, wind and the animation.
    """
    u = np.cross(axis, [0., 1., 0.])
    u /= np.linalg.norm(u)
    v = np.cross(axis, u)
    i = np.arange(512)
    r = np.tan(np.deg2rad(radius)) * np.sqrt((i+.5)/len(i))
    angle = i*2*np.pi*.618033989
    directions = axis + (r*np.cos(angle))[:, None]*u + (r*np.sin(angle))[:, None]*v
    slopes = (directions @ u) / directions[:, 1]
    heights = vertices[:, 1]-vertices[:, 1].min()+lift
    edge = np.max((vertices @ u)[:, None]-heights[:, None]*slopes, axis=0)
    return np.ptp(np.percentile(edge, [10, 90]))


def report(frame, output, track):
    if not frame.phase5 or frame.face is None:
        raise ValueError('Need a traced phase 5 frame')
    camera = {mesh for layer, mesh, *_ in frame.observations if layer == -1}
    shadow = {mesh for layer, mesh, *_ in frame.observations if layer >= 0}
    missing = Counter(vs for layer, mesh, vs, _ in frame.observations if layer == -1 and mesh not in shadow)
    print(f'mesh signatures camera={len(camera)} light={len(shadow)} shared={len(camera & shadow)} '
          f'camera only={len(camera-shadow)} light only={len(shadow-camera)}')
    print('most frequent camera draws without matching shadow signature (possible LOD changes)', missing.most_common(4))
    near = Counter(row for row in frame.observations if row[0] in (0, 1))
    traced = Counter((b['layer'], b['mesh'], b['vs'], b['ps']) for b in frame.active if b['layer'] < 2)
    excluded = Counter((vs, ps) for _, _, vs, ps in (near - traced).elements())
    print(f'near draws observed={sum(near.values())} traced={sum(traced.values())} '
          f'untraced by shader pair={dict(excluded)}')
    topology = {4: 'triangles', 5: 'fan', 6: 'strip', 19: 'quads', 20: 'quad strip'}
    candidates = np.concatenate(frame.occluders)
    hits = np.bincount(frame.face.ravel()+1, minlength=len(candidates)+1)[1:]
    valid = np.concatenate([b['keep'] for b in frame.active])
    assert not hits[~valid].any()
    outside = offscreen(frame, candidates) & valid
    print(f'BLAS slots={len(valid)} inactive={(~valid).sum()} cross-layer pairs={duplicates(frame)} '
          f'offscreen faces={outside.sum()} offscreen caster hits={hits[outside].sum()}')
    print(f'alpha rejection rays={frame.rejected.sum()} through to light={(frame.rejected & (frame.face < 0)).sum()} '
          f'blocked behind cutout={(frame.rejected & (frame.face >= 0)).sum()}')
    totals = defaultdict(Counter)
    palette = np.zeros((len(candidates)+1, 3), dtype=np.uint8)
    palette[0] = (13, 23, 38)
    instances = Counter()
    cutouts = defaultdict(Counter)
    begin = 0
    for b in frame.active:
        kind = category(b, track)
        end = begin+len(b['world'])
        num_hits = int(hits[begin:end].sum())
        if b['group'] in (2, 4):
            stride = b['uv'].shape[2] // 2
            key = (b['layer'], topology[b['mode']], stride, '>' if b['strict'] else '>=')
            cutouts[key].update(draws=1, faces=end-begin, uv_slots=(end-begin)*stride, hits=num_hits)
        totals[kind].update(draws=1, slots=end-begin, hits=num_hits)
        palette[begin+1:end+1] = COLORS[kind]
        if b['instances'] > 1:
            instances[b['instances']] += 1
        if kind == 'tracked':
            centre = b['world'][b['keep']].mean((0, 1))
            print(f'track={b["mesh"]} layer={b["layer"]} vs={b["vs"]} triangles={end-begin} '
                  f'centre={centre.round(5)} hits={num_hits}')
            if frame.phase6 and frame.radius and b['layer'] == 0 and b['group'] == 0 and frame.axis[1] > .1:
                vertices = b['world'][b['keep']].reshape(-1, 3)
                widths = [edge_width(vertices, frame.axis, frame.radius/100., lift) for lift in (0, 1, 2)]
                assert edge_width(vertices, frame.axis, 0, 2) < 1e-9
                print('fixed sun silhouette spread for lifts 0, 1, 2:', np.round(widths, 5))
        begin = end
    for kind, values in sorted(totals.items()):
        print(kind, dict(values))
    for (layer, mode, stride, compare), values in sorted(cutouts.items()):
        print(f'cutout layer={layer} mode={mode} stride={stride} alpha {compare} ref', dict(values))
    print('instance count to draw count', dict(instances))
    if frame.probes is not None:
        check_materials(frame)
    image = palette[frame.face+1]
    image[frame.rejected & (frame.face < 0)] = (96, 229, 227)
    Image.fromarray(image).save(output / f'{frame.number}-casters.png')
    # Isolate cutouts even for animated or instanced meshes. The centre
    # ray can reject one transparent candidate and still hit another face.
    image.fill(0)
    image[np.append(~frame.opaque, False)[frame.face]] = COLORS['foliage']
    image[frame.rejected & (frame.face < 0)] = (96, 229, 227)
    image[frame.rejected & (frame.face >= 0)] = (255, 164, 55)
    Image.fromarray(image).save(output / f'{frame.number}-cutouts.png')
    for kind in ('tracked', 'skinned', 'instanced', 'foliage', 'other cutout'):
        if totals[kind]['hits']:
            selected = (palette == COLORS[kind]).all(1)
            good, count = check_faces(frame, candidates, selected[frame.face+1])
            print(f'{kind} exact GPU face intersected on CPU={good}/{count}')
            if count >= 100 and good < .98*count:
                raise ValueError(f'Committed face mismatch for {kind}')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('files', nargs='+', type=Path)
    parser.add_argument('--out', type=Path, required=True)
    parser.add_argument('--track', action='append', default=[], help='mesh signature from a phase 5 D row, column 13')
    args = parser.parse_args()
    args.out.mkdir(parents=True, exist_ok=True)
    previous = {}
    for path in args.files:
        frame = Frame(path)
        report(frame, args.out, args.track)
        previous = deformation(frame, previous)


if __name__ == '__main__':
    main()
