from analyze import *
cam={};stats={};fx={};after=Counter()
for l in open('bin/portable/probe.tsv'):
 r=l.split()
 if len(r)<3:continue
 n=int(r[1])
 if r[0]=='M' and r[3:4]==['1']:
  a=list(map(float,r[6:]))
  if valid(a) and a[72:74]==[1280.,720.] and a[42]==-1 and abs(a[33]/a[28]-32/9)<.01:
   cam[n]=a
 if r[0]=='S' and int(r[2])>1000:stats[n]=list(map(int,r[2:]))
 if r[0]=='D':
  if r[6]=='f14bb57cd5c9cb77':fx[n]=r
  elif n in fx:after[r[6]]+=1
print('Main camera frames',len(cam),'FXAA passes',len(fx),'full scene pairs',len(stats))
print('FXAA inputs and outputs',Counter(tuple(x for x in v[7:] if x[0] in 'CT') for v in fx.values()).most_common(2))
print('Post-FXAA shader counts',after.most_common(4))
print('Max |VP - P*V|',max(check(a) for a in cam.values()))
print('Frame | error vs n-1 | error vs n-2 | center XY motion, assumed NDC z=0.999')
for n,a in sorted(cam.items()):
 if n-1 not in cam:continue
 b=cam[n-1]
 if abs(a[0]-b[0])<.001:continue
 e1=err(a[96:112],b[12:28])
 e2=err(a[96:112],cam[n-2][12:28]) if n-2 in cam else None
 print(n,round(e1,6),None if e2 is None else round(e2,6),[round(v,4) for v in motion(mat(a[12:28]),mat(b[12:28]),2560,720,.999,5120,1440)])
print('Totals eligible, paired, changed, singleton',list(map(sum,zip(*stats.values()))))
for n in (5521,6001):print('Draws',n,stats.get(n))
for lag in (1,2):
 errors=[err(a[96:112],cam[n-lag][12:28]) for n,a in cam.items() if n-lag in cam and n//120*120+1 in stats]
 print('Lag',lag,'exact matches',errors.count(0),'of',len(errors),'max error',max(errors))

