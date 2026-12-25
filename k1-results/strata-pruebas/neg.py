import struct,sys
d=open(sys.argv[1],'rb').read();off=struct.unpack_from('<I',d,10)[0];w,h=struct.unpack_from('<ii',d,18);bpp=struct.unpack_from('<H',d,28)[0]//8
row=(w*bpp+3)&~3;n=0
for y in range(abs(h)):
    for x in range(w):
        p=off+y*row+x*bpp; n+=d[p]<6 and d[p+1]<6 and d[p+2]<6
print(n*1000//(w*abs(h)))
