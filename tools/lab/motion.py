"""Inspect BOTW RG16F readbacks. Python standard library only."""
import math, struct, sys, zlib, statistics
from pathlib import Path
W,H=640,180
SIZE=W*H*16
def png(file,rows):
    def chunk(tag,data):
        return struct.pack('>I',len(data))+tag+data+struct.pack('>I',zlib.crc32(tag+data))
    raw=b''.join(b'\0'+row for row in rows)
    Path(file).write_bytes(b'\x89PNG\r\n\x1a\n'+chunk(b'IHDR',struct.pack('>IIBBBBB',W,len(rows),8,2,0,0,0))+chunk(b'IDAT',zlib.compress(raw))+chunk(b'IEND',b''))
def read(path):
    with open(path,'rb') as f:
        while len(head:=f.read(8))==8 and len(buf:=f.read(SIZE))==SIZE:
            yield struct.unpack('<Q',head)[0],buf
def pixels(buf):
    return struct.iter_unpack('<4f',buf)
def render(buf,depth=False):
    raw=bytearray()
    for x,y,z,ok in pixels(buf):
        if depth:
            c=int(255*min(1,max(0,1-z)**.35))
            raw.extend((c,c,c))
        else:
            # Red = right, blue = left, green = down, magenta = up.
            raw.extend(max(0,min(255,round(v))) for v in
                       (24+6*max(x,0)-4*min(y,0),24+6*max(y,0),24+6*max(-x,0)-4*min(y,0)))
    return [raw[i:i+W*3] for i in range(0,len(raw),W*3)]
def main(path, picks):
    frames={}
    for n,buf in read(path):
        grid=[struct.unpack_from('<4f',buf,i) for i in range(0,SIZE,16*41)]
        if not all(ok==1 and math.isfinite(x+y) and 0<=z<=1 for x,y,z,ok in grid):
            raise ValueError(n)
        x,y,z,_=zip(*grid)
        mid=statistics.median(x)
        mag=statistics.median(map(math.hypot,x,y))
        print(f'{n:6}  dx {mid:8.3f}  dy {statistics.median(y):8.3f}  |v| {mag:7.3f}  z {min(z):.6f}..{max(z):.6f}')
        if max(z)-min(z)>.01:
            frames[n]=(mid,mag)
    if not frames: raise SystemExit('No hay muestras con profundidad variable')
    if not picks:
        # Use a typical moving frame in each direction, keeping outliers in the log.
        picks=[min(frames,key=lambda n:frames[n][1])]
        for sign in (-1,1):
            turns=sorted((n for n in frames if frames[n][0]*sign>1),key=lambda n:frames[n][1])
            if turns: picks.append(turns[len(turns)//2])
    data={n:b for n,b in read(path) if n in picks}
    print('Paneles de arriba abajo',picks)
    for n in picks:
        if n not in data: raise SystemExit(f'Falta el fotograma {n}')
        x,y,z,ok=zip(*pixels(data[n]))
        if not all(a==1 and math.isfinite(b+c) and 0<=d<=1 for a,b,c,d in zip(ok,x,y,z)):
            raise ValueError(n)
        i=(H//2)*W+W//2
        print(f'{n} ({len(x)} puntos) mediana X {statistics.median(x):.4f} Y {statistics.median(y):.4f} centro X {x[i]:.4f} Y {y[i]:.4f} z {z[i]:.6f} |v| p95 {statistics.quantiles(map(math.hypot,x,y),n=100)[94]:.4f}')
    for name,depth in [('motion',False),('depth',True)]:
        png(name+'.png',sum([render(data[n],depth) for n in picks],[]))
if __name__=='__main__':
    default=Path('bin/portable/motion.bin')
    if not default.exists(): default=default.with_name('motion-phase3.bin')
    main(sys.argv[1] if len(sys.argv)>1 else default,list(map(int,sys.argv[2:])))
