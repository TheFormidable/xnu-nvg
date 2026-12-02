"""Opt-in x86-64 import-entry tracing in disposable ELF workers.
No vendor text patch, no API result replacement. The stubs save flags/RAX/RDX,
record an entry with lock xadd, restore state and tail-jump to the original.
No calls from the stub, no vector register changes, no extra argument handling.
"""
import ctypes as C
import mmap
import struct
from elf_plan import require,PAGE
CAPACITY=262144
def stub(counter,records,capacity,index,target):
    require(0<index<2**31 and 0<capacity<2**31,'trace bounds')
    q=lambda x:struct.pack('<Q',x)
    i=lambda x:struct.pack('<I',x)
    # pushfq; push rax; push rdx; movabs rax,counter; mov edx,1;
    # lock xadd [rax],rdx; cmp rdx,capacity; jae restore.
    prefix=bytes.fromhex('9c505248b8')+q(counter)+bytes.fromhex('ba01000000f0480fc1104881fa')+i(capacity)
    # RDX=unique index; compute record, copy original return PC, publish ID last.
    body=(bytes.fromhex('48b8')+q(records)+bytes.fromhex('48c1e2044801d0488b5424184889500848c700')+i(index))
    return prefix+bytes((0x73,len(body)))+body+bytes.fromhex('5a589dff2500000000')+q(target)
class Trace:
    def __init__(self,targets,capacity=CAPACITY):
        require(0<len(targets)<=8192,'trace target count')
        require(0<capacity<=CAPACITY,'trace capacity')
        self.targets=list(targets);self.capacity=capacity
        self.counter=C.c_uint64()
        self.records=(C.c_uint64*(capacity*2))()
        code=[stub(C.addressof(self.counter),C.addressof(self.records),capacity,i+1,t)
              for i,t in enumerate(targets)]
        size=(sum(map(len,code))+PAGE-1)&~(PAGE-1)
        self.mapping=mmap.mmap(-1,size,flags=mmap.MAP_PRIVATE|mmap.MAP_ANON,prot=mmap.PROT_READ|mmap.PROT_WRITE)
        base=C.addressof(C.c_char.from_buffer(self.mapping));self.addresses=[]
        off=0
        for blob in code:
            self.addresses.append(base+off);self.mapping[off:off+len(blob)]=blob;off+=len(blob)
        protect=C.CDLL(None,use_errno=True).mprotect
        protect.argtypes=[C.c_void_p,C.c_size_t,C.c_int];protect.restype=C.c_int
        require(protect(base,size,mmap.PROT_READ|mmap.PROT_EXEC)==0,'trace RX protection refused')
    def install(self,slots):
        require(len(slots)==len(self.addresses),'trace slots mismatch')
        for slot,target in zip(slots,self.targets):
            require(C.c_uint64.from_address(slot).value==target,'trace slot changed')
        for slot,address in zip(slots,self.addresses):C.c_uint64.from_address(slot).value=address
    def snapshot(self):
        n=self.counter.value;limit=min(n,self.capacity)
        # Unique index per entry. A concurrent unfinished entry has ID zero.
        return n,[(i,self.records[2*i],self.records[2*i+1]) for i in range(limit) if self.records[2*i]]
def setup(images,bindings,emit):
    slots=[];targets=[];labels=[]
    for m,row in zip(images,bindings):
        require(row['path']==m.path.name,'trace module mismatch')
        types={dst:typ for dst,typ,si,add in m.relocations()}
        for bound in row['host_bound']:
            dst=int(bound['target'],16)
            if types.get(dst)!=7:continue
            m.check(dst,8,2)
            addr=m.base+dst
            target=C.c_uint64.from_address(addr).value
            require(target!=0,'null bound function')
            slots.append(addr);targets.append(target)
            labels.append(dict(module=m.path.name,symbol=bound['symbol'],provider=bound['provider'],target=hex(dst)))
    trace=Trace(targets);trace.install(slots)
    emit('import_trace_plan',slots=len(slots),capacity=trace.capacity,entry_only=True)
    return trace,labels
def report(state,images,emit):
    from collections import Counter
    trace,labels=state
    n,entries=trace.snapshot()
    def owner(pc):
        for m in images:
            if m.contains(pc-m.base,1,1):return m.path.name,hex(pc-m.base)
        return None,None
    counts=Counter(labels[idx-1]['symbol'] for _,idx,_ in entries)
    emit('import_trace_summary',total=n,recorded=len(entries),overflow=n>trace.capacity,counts=dict(counts))
    for seq,idx,pc in entries[-384:]:
        mod,off=owner(pc)
        emit('import_trace_entry',seq=seq,**labels[idx-1],caller_module=mod,caller_offset=off)
def code_windows(images,emit):
    # Read-only bounded bytes from already verified image, not an ELF upload.
    for m in images:
        if m.path.name.startswith('libnvidia-eglcore.so.'):
            start=0x97c750;n=512
            if m.contains(start,n,1):
                emit('code_window',module=m.path.name,offset=hex(start),bytes=m.image[start:start+n].hex())
