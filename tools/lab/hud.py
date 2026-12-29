"""Render the paired GPU readback and its binary UI mask, without game assets."""
import struct
import sys
import zlib
from pathlib import Path

WIDTH, HEIGHT = 1280, 360

def chunk(tag, content):
    return (struct.pack('>I', len(content)) + tag + content
            + struct.pack('>I', zlib.crc32(tag + content)))

def save(name, pixels, alpha=False):
    stride = WIDTH * (4 if alpha else 3)
    rows = b''.join(b'\0' + pixels[i:i+stride] for i in range(0,len(pixels),stride))
    header = struct.pack('>IIBBBBB', WIDTH, HEIGHT, 8, 6 if alpha else 2, 0, 0, 0)
    Path(name).write_bytes(b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR',header)
                           + chunk(b'IDAT',zlib.compress(rows)) + chunk(b'IEND',b''))

def main(path):
    raw = path.read_bytes()
    if len(raw) != 8 + WIDTH * HEIGHT * 8:
        raise ValueError('Captura incompleta')
    frame, = struct.unpack_from('<Q', raw)
    clean, final, hud = bytearray(), bytearray(), bytearray()
    changed = 0
    for scene, composed, mask in struct.iter_unpack('<3sx3sB',raw[8:]):
        clean.extend(scene)
        final.extend(composed)
        hud.extend(composed + b'\xff' if mask else bytes(4))
        changed += bool(mask)
    save('scene.png',clean)
    save('composed.png',final)
    save('hud.png',hud,True)
    print(f'Fotograma {frame}, {changed} de {WIDTH*HEIGHT} puntos ({changed/(WIDTH*HEIGHT):.2%}) con cambios tras FXAA')
    log = path.with_name('jitter.tsv')
    if log.exists():
        rows = [line.split() for line in log.read_text().splitlines()]
        same = next((row for row in rows if int(row[0])==frame),None)
        if same:
            print('Desplazamiento en píxeles',same[1:3], 'dibujos desplazados', same[3])
        print('Posiciones distintas',len({(x,y) for _,x,y,_,_ in rows}))

if __name__ == '__main__':
    main(Path(sys.argv[1] if len(sys.argv)>1 else 'bin/portable/hud.bin'))
