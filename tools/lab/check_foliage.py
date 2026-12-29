from flow import read, record, W,H
for frame,buf in read("bin/portable/flow-phase4.bin"):
    before=after=count=0
    for i,(x,y,z,ok,a,b,e0,e1,ec,*_) in enumerate(record.iter_unpack(buf)):
        u,v=(i%W)*8+4,(i//W)*8+4
        # Only compare available history. The archive lacks previous clip Z.
        if not (0<=u+round(a)<W*8 and 0<=v+round(b)<H*8):continue
        if abs(a)>512 or abs(b)>512:continue
        count+=1
        before+=e1
        after+=e1 if ok or x or y or a*a+b*b<256 else ec
    print(frame,count,round(before/count,6),round(after/count,6))


