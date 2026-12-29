"""Pre-FXAA motion diagnostics. Usage: python flow.py [flow.bin] [frame ...]"""
import struct,sys,math
from motion import W,H,png,render
from pathlib import Path
record=struct.Struct('<12f')
size=record.size*W*H
def read(path):
    with open(path,'rb') as f:
        while len(head:=f.read(8))==8 and len(buf:=f.read(size))==size:
            yield struct.unpack('<Q',head)[0],buf
def measure(buf,step):
    n=used=changes=rigid=palette=0
    zero=cam=final=total=dx=raw=0.
    for i in range(0,size,48*step):
        x,y,z,valid,a,b,e0,e1,ec,hint,luma,prev=record.unpack_from(buf,i)
        n+=1
        total+=e1
        raw+=e0
        if valid:
            used+=1
            zero+=e0
            cam+=ec
            final+=e1
            dx+=a
        if (x or y) and (abs(x-a)>.5 or abs(y-b)>.5):
            changes+=1
        rigid+=hint==1
        palette+=hint==2
    k=max(1,used)
    return [dx/k,used/n,zero/k,cam/k,final/k,raw/n,total/n,changes/n,rigid/n,palette/n]
def draw(buf):
    rgb=bytearray()
    for x,y,z,valid,a,b,e0,e1,ec,hint,luma,prev in record.iter_unpack(buf):
        c=min(160,max(0,int(luma*160)))
        if (x or y) and (abs(x-a)>.5 or abs(y-b)>.5):
            rgb.extend((255,132,24))
        elif not valid: rgb.extend((c//3,c//2,90))
        else: rgb.extend((c,c,c))
    return [rgb[i:i+3*W] for i in range(0,len(rgb),3*W)]
if __name__=='__main__':
    default=Path('bin/portable/flow.bin')
    if not default.exists(): default=default.with_name('flow-phase4.bin')
    path=sys.argv[1] if len(sys.argv)>1 else default
    frames={n:measure(b,29) for n,b in read(path)}
    if not frames: raise SystemExit('Sin registros completos')
    print('frame dx valid zero camera combined all_zero all_combined corrected rigid_hint palette_hint')
    def log(n,vals): print(n,*[round(x,6) for x in vals])
    for n,v in sorted(frames.items()): log(n,v)
    picks=list(map(int,sys.argv[2:])) or [min(frames,key=lambda n:abs(frames[n][0])),max(frames,key=lambda n:abs(frames[n][0])),max(frames,key=lambda n:frames[n][7])]
    data={n:b for n,b in read(path) if n in picks}
    print('Paneles completos')
    for n in picks: log(n,measure(data[n],1))
    png('flow.png',sum([draw(data[n]) for n in picks],[]))
    png('combined.png',sum([render(b''.join(struct.pack('<4f',*r[:4]) for r in record.iter_unpack(data[n]))) for n in picks],[]))
