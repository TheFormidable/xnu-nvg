"""Opt-in GNU-style dynamic metadata normalization for the execution worker.
Relocation plans and ELF disk contents remain untouched."""
import ctypes as C
import struct
from elf_plan import require
# Selected by glibc elf/get-dynamic-info.h on x86-64 with writable .dynamic.
POINTER_TAGS={3,4,5,6,7,23,0x6ffffef5,0x6ffffff0}
def pointer_plan(m):
    dyn=[struct.unpack_from('<IIQQQQQQ',m.phdr_bytes,i*56) for i in range(m.phnum)
         if struct.unpack_from('<I',m.phdr_bytes,i*56)[0]==2]
    require(len(dyn)==1,'expected single PT_DYNAMIC')
    _,flags,_,start,_,size,_,_=dyn[0]
    require(size%16==0 and size<=65536,'invalid dynamic table size')
    if not flags&2:return []
    m.check(start,size,2)
    result=[];seen=set();terminated=False
    for off in range(start,start+size,16):
        tag,value=struct.unpack_from('<qQ',m.image,off)
        if tag==0:terminated=True;break
        if tag not in POINTER_TAGS:continue
        require(tag not in seen,'duplicate pointer tag')
        seen.add(tag)
        require(m.tag(tag)==value,'dynamic pointer already adjusted or changed')
        if tag==7 and value==0:continue
        m.check(value,1,4)
        require(0<m.base+value<1<<64,'dynamic address overflow')
        result.append((off+8,tag,value,m.base+value))
    require(terminated,'missing DT_NULL')
    return result
def normalize(images,emit):
    plans=[(m,pointer_plan(m)) for m in images]
    for m,plan in plans:
        for off,tag,old,new in plan:
            require(C.c_uint64.from_address(m.base+off).value==old,'dynamic mapped value mismatch')
    for m,plan in plans:
        for off,tag,old,new in plan:
            C.c_uint64.from_address(m.base+off).value=new
            require(C.c_uint64.from_address(m.base+off).value==new,'dynamic pointer readback')
        emit('dynamic_metadata',module=m.path.name,adjusted=[dict(tag=hex(tag),relative=hex(old),absolute=hex(new)) for _,tag,old,new in plan])
