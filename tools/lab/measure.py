"""Compare simultaneous GPU crops of the actual DLSS-G inputs during a camera pan."""
from pathlib import Path
import re,sys
import numpy as np

root=Path(__file__).parent/sys.argv[1]
log=(root/'log.txt').read_text(encoding='utf-8')
info=re.findall(r'RTX Probe (\d+)x(\d+) TV=.* FG=(\d+) display=(\d+)',log)
w,h,fmt,outfmt=map(int,info[-1])
rx,ry=map(int,re.search(r'requested (\d+)x(\d+) ->',log).groups())
print(info)
a=np.fromfile(root/'fg-data.bin',np.dtype([('frame','<u8'),('fg','u1',(80,384,8)),('tv','u1',(80,384,4)),('mv','<f2',(80,384,2))]))
a.sort(order='frame')
assert outfmt==44 and np.all(np.diff(a['frame'])==1)
tv=a['tv'][...,2::-1].astype('f')
mv=a['mv'].astype('f')*np.array([w/rx,h/ry])
if fmt==97: fg=a['fg'].view('<f2')[...,:3].astype('f')*255.
elif fmt in (37,44): fg=a['fg'].copy().reshape(len(a),160,384,4)[:,:80,...,:3].astype('f')[...,::(-1 if fmt==44 else 1)]
elif fmt==64:
    v=a['fg'].copy().reshape(len(a),160,384,4)[:,:80].view('<u4')
    fg=((v>>np.array([0,10,20]))&1023)*255/1023
else: raise ValueError(fmt)
print('frame range',a['frame'][0],a['frame'][-1],len(a))
pose=np.loadtxt((root/'fg-pose.tsv').read_text().splitlines()[:-1])
ix=np.searchsorted(pose[:,0],a['frame'])
print('pose frames in sequence',np.unique(np.diff(pose[ix,1]),return_counts=True))
print('unchanged (camera)',np.all(np.diff(pose[ix,3:],axis=0)==0,axis=1).sum())
print('frame time (base CPU, ms) p05/50/95',np.percentile(np.diff(pose[ix,2]),[5,50,95]))
print('samples mean RGB, hudless TV',fg.mean((0,1,2)),tv.mean((0,1,2)))
print('same-frame abs RGB error mean,p50,p95,p99',np.abs(tv-fg).mean(),np.percentile(np.abs(tv-fg),[50,95,99]))
if fmt==97:
    lin=np.round(np.clip(fg/255.,0,1)*1023)/1023
    srgb=np.round(np.where(lin<=.0031308,12.92*lin,1.055*lin**(1/2.4)-.055)*255)
    print('predicted error after sRGB conversion',np.abs(tv-srgb).mean(),np.percentile(np.abs(tv-srgb),[50,95,99]))
for lag in (-2,-1,0,1,2):
    print('TV vs FG lag',lag,'MAE',np.abs(tv[2:-2]-fg[2+lag:len(fg)-2+lag]).mean())
print('unchanged (surface)',np.all(tv[1:]==tv[:-1],axis=(1,2,3)).sum())
print('median motion xy p05/50/95',np.percentile(np.median(mv,axis=(1,2)),[5,50,95],axis=0))
fx=tv.mean(axis=-1)
orig=[]; flow=[]; flip=[]; n=0
yy,xx=np.mgrid[:80,:384]
sx=np.rint((xx-192)*rx/w+192).astype(int)
sy=np.rint((yy-40)*ry/h+40).astype(int)
mask=(sx>=0)&(sx<384)&(sy>=0)&(sy<80)
for i in range(1,len(a)):
    dx,dy=np.rint(mv[i,sy.clip(0,79),sx.clip(0,383)]).astype(int).transpose(2,0,1)
    ok=mask&(np.abs(dx)>2)&(xx>=abs(dx))&(xx<384-abs(dx))&(yy>=abs(dy))&(yy<80-abs(dy))
    if ok.sum()<1000: continue
    n+=1
    for dst,sign in ((orig,0),(flow,1),(flip,-1)):
        dst.append(np.abs(fx[i][ok]-fx[i-1,(yy+sign*dy)[ok],(xx+sign*dx)[ok]]).mean())
if n: print('pan pairs, mean luma error in place / MV / reversed MV',n,np.mean(orig),np.mean(flow),np.mean(flip))
