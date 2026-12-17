import struct,sys
kc,bid,out=sys.argv[1:4]
d=bytearray(open(kc,'rb').read())
magic,cpu,_,ft,ncmds,szcmds=struct.unpack_from('<IiiIII',d,0)
p=32;ents=[]
for _ in range(ncmds):
    cmd,cs=struct.unpack_from('<II',d,p)
    if cmd==0x80000035:
        vm,fo,eid=struct.unpack_from('<QQI',d,p+8); n=d[p+eid:d.index(b'\0',p+eid)].decode(); ents.append((n,vm,fo))
    p+=cs
if bid=='list':
    [print(e) for e in ents]; sys.exit()
e=[x for x in ents if x[0]==bid][0]; fo=e[2]
_,_,_,_,n2,s2=struct.unpack_from('<IiiIII',d,fo)
hdr=d[fo:fo+32+s2]
print('entry',e,'lc size',hex(s2),'kc lc size',hex(szcmds))
d[0:len(hdr)]=hdr
open(out,'wb').write(d)
