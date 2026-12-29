"""Analyze BOTW diagnostic samples. No third-party modules."""
from collections import Counter,defaultdict
from pathlib import Path
import math,sys,statistics
def mat(a):return [a[i:i+4] for i in range(0,16,4)]
def tr(a):return list(map(list,zip(*a)))
def mul(a,b):return [[sum(x*y for x,y in zip(row,col)) for col in tr(b)] for row in a]
def err(a,b):return max(abs(x-y) for x,y in zip(a,b))
def identity(n):return [[float(i==j) for j in range(n)] for i in range(n)]
def inverse(a):
 n=len(a)
 m=[list(x)+y for x,y in zip(a,identity(n))]
 for i in range(n):
  k=max(range(i,n),key=lambda r:abs(m[r][i]))
  m[i],m[k]=m[k],m[i]
  if abs(m[i][i])<1e-12:raise ValueError('singular')
  m[i]=[x/m[i][i] for x in m[i]]
  for k in range(n):
   if k!=i:m[k]=[x-m[k][i]*y for x,y in zip(m[k],m[i])]
 return [x[n:] for x in m]
def motion(cur,prev,x,y,z,w,h):
 # Row-major view-projection, NDC depth as provided, top-left screen origin.
 a=mul(prev,inverse(cur))
 v=[row[0] for row in mul(a,[[2*x/w-1],[1-2*y/h],[z],[1]])]
 if v[3]<=1e-8:return None
 return ((v[0]/v[3]+1)*w/2-x,(1-v[1]/v[3])*h/2-y)
def valid(a):
 if len(a)!=140 or not all(map(math.isfinite,a[:56])):return False
 r=[a[i:i+3] for i in (0,4,8)]
 return max(err(x,y) for x,y in zip(mul(r,tr(r)),identity(3)))<.002 and abs(a[28])>.01 and abs(a[33])>.01
def check(a):
 v=mat(a[:12]+[0,0,0,1])
 p=mat(a[28:44])
 vp=mat(a[12:28])
 return max(err(x,y) for x,y in zip(mul(p,v),vp))
def analyze(path):
 stats=[]; frames=defaultdict(list); draws=Counter(); depth=Counter(); aa=[]; slots=Counter()
 with open(path) as f:
  for line in f:
   r=line.split()
   if len(r)<3:continue
   n=int(r[1])
   if r[0]=='D' and len(r)>=7:
    draws[n]+=1
    if r[6].zfill(16) in ['0f2b9ee517917425','f14bb57cd5c9cb77']:aa.append(line.strip())
    if r[3:5]==['5120','1440']:
     depth.update(k for k in r[7:] if k.startswith('Z'))
   if r[0]=='S' and len(r)==6:stats.append(list(map(int,r[1:])))
   if r[0]=='M' and len(r)==146:
    a=list(map(float,r[6:]))
    slots[(r[3],r[5],valid(a))]+=1
    if valid(a):frames[n].append(a)
 print('draws',sum(draws.values()),'frames',len(draws),'depth',depth.most_common(4))
 print('fxaa',len(aa),aa[-1:] or '-')
 print('samples',slots.most_common(8),'camera frames',len(frames))
 print('last draw pairs: frame eligible matched changed singleton',stats[-4:])
 now=[row for row in stats if row[1]>100]
 if now:print('pooled match fraction',sum(row[2] for row in now)/sum(row[1] for row in now))
 allcams=[]; matches=[]; moved=[]; seen=set()
 for n,cams in sorted(frames.items()):
  for a in cams:
   if not (abs(abs(a[42])-1)<0.001 and abs(a[43])<0.001):continue
   allcams.append(a)
   prev=frames.get(n-1,[])
   if not prev:continue
   e=min(err(x[12:28],a[96:112]) for x in prev)
   if e<.0001 and any(a[96:112]):
    matches.append(n)
    if err(a[12:28],a[96:112])>1e-5:moved.append((n,a))
 print('perspective',len(allcams),'previous VP matches',len(matches),'moving',len(moved))
 if allcams:
  a=allcams[-1]
  print('last V P VP',a[:44],'params',a[56:84],'previous VP',a[96:112])
  print('VP=P*V median max error',statistics.median(map(check,allcams)))
 if moved:
  n,a=moved[-1]
  print('last moving frame',n,'center sample in pixels (assumed NDC 0.5)',motion(mat(a[12:28]),mat(a[96:112]),2560,720,.5,5120,1440))
if __name__=='__main__':
 m=identity(4)
 assert math.hypot(*motion(m,m,128,74,.75,5120,1440))<1e-9
 prev=identity(4);prev[0][3]=.125
 assert motion(m,prev,2560,720,.5,5120,1440)==(320.,0.)
 if '--test' in sys.argv:print('Identity and translation passed')
 else:analyze(sys.argv[1] if len(sys.argv)>1 else 'bin/portable/probe.tsv')
