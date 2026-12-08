#!/usr/bin/env python3
"""Stage 146: name every VkBool32 of the probe's FEATURES lines, from the vulkan_core.h it was built with."""
import os,re,sys
H=os.environ.get('NVG_VULKAN_HEADER',str(__import__('pathlib').Path(__file__).resolve().parents[1] / 'vendor-local/Vulkan-Headers/include/vulkan/vulkan_core.h'))
src=open(H).read()
def fields(name):
    m=re.search(r'typedef struct %s \{(.*?)\} %s;'%(name,name),src,re.S)
    if not m:return None
    out=[]
    for line in m.group(1).split(';'):
        line=line.strip()
        if not line:continue
        t,n=line.rsplit(None,1)
        out.append((t.split()[-1],n))
    return out
for line in open(sys.argv[1]):
    if line.startswith('DEVICE_EXTENSION '):print(line.strip());continue
    if not line.startswith('FEATURES '):continue
    _,name,bits=line.split()
    f=fields(name)
    if f is None:print('%s: no declaration in header'%name);continue
    bools=[n for t,n in f if t=='VkBool32']
    if len(bools)!=len(bits):print('%s: %d bits, header has %d VkBool32 fields'%(name,len(bits),len(bools)));continue
    on=[n for n,b in zip(bools,bits) if b=='1'];off=[n for n,b in zip(bools,bits) if b=='0']
    print('%s on(%d): %s'%(name,len(on),' '.join(on)))
    print('%s off(%d): %s'%(name,len(off),' '.join(off) or '-'))
