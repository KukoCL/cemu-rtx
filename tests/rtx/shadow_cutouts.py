"""Exercise the BOTW foliage capture reader without a game dump."""
from pathlib import Path
from tempfile import TemporaryDirectory

import numpy as np
from PIL import Image

from shadow_capture import Frame
from shadow_coverage import check_materials, report


def fixture(path, legacy):
    matrix = ' '.join(map(str, np.eye(4).ravel()))
    rows = [f'C 1 6 1 126 0 1 0 1 0 0 0 0 0 {matrix}']
    rows += [f'L {i} 1 0 0 0 1 {matrix}' for i in range(3)]
    triangle = np.array([[-2, -2, 1, 1], [2, -2, 1, 1], [0, 2, 1, 1]], '<f4')
    probes = []
    with path.with_suffix('.bin').open('wb') as data:
        np.full(6, .5, '<f4').tofile(data)
        # Layer, topology, UV stride, strict test and second texture. The
        # old format implied the comparison from the stride.
        batches = [(0, 4, 1, False, 0), (1, 4, 4, True, 1)]
        if not legacy:
            batches += [(1, 5, 1, True, 0), (1, 6, 4, False, 0),
                        (2, 19, 4, False, 1), (2, 20, 4, True, 0)]
        for i, (layer, mode, stride, strict, second) in enumerate(batches):
            # Six faces per draw. Two instances of a three-triangle fan
            # or strip, with restart, or one converted triangle list.
            count, instances = (8, 2) if mode in (5, 6) else (18, 1)
            group = 4 if layer == 2 else 2
            row = f'D {layer} ab cd {mode} {count} {instances} 0 6 6 {group} 1 {i} 1 0.5 {stride} {second}'
            rows.append(row if legacy else f'{row} {int(strict)} 6')
            np.tile(triangle, (6, 1)).tofile(data)
            uv = np.ones((6, 3, 2*stride), '<f4')
            if stride == 4:
                uv[:, :, 4] = 2
                uv[:, :, 6] = .5  # applied after saturation
            uv.tofile(data)
            taps = np.zeros((6, 3), '<u4')
            taps[:, 1:].view('<f4')[:] = np.array([[0, 1], [.5, 1], [1, 1]] * 2)
            if second:
                taps[:, 2].view('<f4')[::3] = 0
                taps[:, 1].view('<f4')[::3] = 1
            taps[:, 0] = ([2, 2, 2 if stride == 4 else 1] if strict else [2, 1, 1]) * 2
            probes.append(taps)
        # Clear, hit, alpha rejection, rejection plus hit, then two clear rays.
        np.array([0, 17, 4, 29, 0, 0], '<u4').tofile(data)
        np.concatenate(probes).tofile(data)
        np.full(6, 0xffffffff, '<u4').tofile(data)
    total = 6 * len(batches)
    rows.append(f'S {total} 0 0 0 1 0 0 {total} 240 2 27 3')
    path.write_text('\n'.join(rows), encoding='utf-8')


if __name__ == '__main__':
    with TemporaryDirectory() as folder:
        path = Path(folder) / 'foliage.tsv'
        fixture(path, legacy=True)
        check_materials(Frame(path))
        fixture(path, legacy=False)
        frame = Frame(path)
        assert len(frame.active) == 6 and frame.near_count == 24
        report(frame, path.parent, [])
        with Image.open(path.parent / '1-cutouts.png') as image:
            np.testing.assert_array_equal(np.asarray(image)[0, :4],
                                          [(0, 0, 0), (82, 193, 114), (96, 229, 227), (255, 164, 55)])
