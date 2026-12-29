"""Locate the game frames in WGC, then measure movement between real frames."""
from pathlib import Path
import sys
import numpy as np

def shift(a,b):
    # Position of the correlation peak in an image pair, in screen pixels.
    fa=np.fft.rfft2(a*np.hanning(80)[:,None]*np.hanning(384)[None,:])
    fb=np.fft.rfft2(b*np.hanning(80)[:,None]*np.hanning(384)[None,:])
    prod=fb*fa.conj()
    response=np.fft.irfft2(prod/(np.abs(prod)+1e-4))
    dy,dx=np.unravel_index(response.argmax(),response.shape)
    return (dx+192)%384-192, (dy+40)%80-40, response.max()

def sample(path):
    cap=np.fromfile(path/'window.bin',np.dtype([('ticks','<i8'),('pic','u1',(80,384,4))]))
    assert len(cap)>2
    real=np.fromfile(path/'fg-data.bin',np.dtype([('id','<u8'),('fg','u1',(80,384,8)),('tv','u1',(80,384,4)),('mv','<f2',(80,384,2))]))
    real.sort(order='id')
    ref=real['tv'][...,:3]
    observed=cap['pic'][...,:3]
    times=cap['ticks']/10000
    print('window samples',len(cap),'ms',times[-1]-times[0], 'interval p05/50/95',np.percentile(np.diff(times),[5,50,95]))
    print('mean BGR for game / window',ref.mean((0,1,2)),observed.mean((0,1,2)))
    # A sparse search finds candidate references. Confirm with the whole crop.
    diff=np.array([np.abs(ref[:,::7,::8].astype('i2')-frame[::7,::8]).mean((1,2,3)) for frame in observed])
    best=diff.argmin(axis=1)
    mae=np.abs(observed.astype('i2')-ref[best]).mean(axis=(1,2,3))
    anchors=np.where(mae<0.6)[0]
    print('lowest MAE',np.percentile(mae,[0,10,25,50,75,90]),'anchors',len(anchors),'unique',len(set(best[anchors])))
    print('anchor gaps',np.unique(np.diff(anchors),return_counts=True))
    gray=observed.mean(axis=3)
    gray-=gray.mean(axis=(1,2))[:,None,None]
    results=[]
    for left,right in zip(anchors,anchors[1:]):
        if best[right]!=best[left]+1 or right<=left+1: continue
        total,dy,p=shift(gray[left],gray[right])
        if abs(total)<8 or abs(total)>140 or p<.025: continue
        for j in range(left+1,right):
            step,_,q=shift(gray[left],gray[j])
            rem,_,r=shift(gray[j],gray[right])
            results.append((int(real['id'][best[left]]),j-left,right-left,total,step,rem,step/total,p,q,r,mae[j]))
    if not results: return
    res=np.array(results)
    np.savetxt(path/'positions.tsv',res,fmt='%.7g',delimiter='\t',header='baseFrame sampleIndex captureGap real_dx intermediate_dx remaining_dx fraction corr_total corr_start corr_end nearest_MAE')
    good=(np.abs(res[:,4]+res[:,5]-res[:,3])<=4)&(res[:,8]>.025)&(res[:,9]>.025)
    print('moving intermediates',len(res),'consistent',good.sum(),'median fraction (all)',np.median(res[:,6]))
    print('zero displacement from both endpoints',np.sum((res[:,4]==0)&(res[:,5]==0)))
    # The capture samples at 60 Hz and skips frames. The time between two
    # references in captured samples is not necessarily the FG multiplier.
    for k in np.unique(res[:,2]):
        for n in range(1,int(k)):
            frac=res[good&(res[:,1]==n)&(res[:,2]==k),6]
            if len(frac): print('capture step',n,'/',int(k),'count',len(frac),'p10/median/p90',np.percentile(frac,[10,50,90]))

if __name__=='__main__': sample(Path(__file__).parent/sys.argv[1])
