#!/usr/bin/env python3
"""Execute ONLY a fixed, in-memory generated x86-64 ELF fixture, never a vendor file.

Tests ELF parsing, actual relocation, W^X mapping, System V AMD64 calls and
the TLS runtime from ELF machine code. No arbitrary executable input accepted.
"""
import ctypes as C
import mmap
import platform
import struct
import sys
import tempfile
import threading
from pathlib import Path
from elf_plan import Image,require
from tls_support import TLSRuntime

def fixture():
    b=bytearray(0x3000)
    def put(fmt,off,*args):struct.pack_into(fmt,b,off,*args)
    b[:16]=b'\x7fELF\x02\x01\x01'+bytes(9)
    put('<HHIQQQIHHHHHH',16,3,62,1,0,64,0x400,0,64,56,5,64,2,0)
    for i,(typ,flags,off,size,ms,align) in enumerate([
        (1,4,0,0x1000,0x1000,0x1000),
        (1,5,0x1000,0x1000,0x1000,0x1000),
        (1,6,0x2000,0x1000,0x1000,0x1000),
        (2,6,0x2100,8*16,8*16,8),
        (7,4,0x2200,8,64,64)]):
        put('<IIQQQQQQ',64+i*56,typ,flags,off,off,off,size,ms,align)
    names=b'\0value\0__tls_get_addr\0fixture\0'
    b[0x600:0x600+len(names)]=names
    put('<IIQQQQIIQQ',0x440,0,11,2,0x680,0x680,96,0,2,8,24)
    put('<IBBHQQ',0x698,1,6,0,1,4,4)
    put('<IBBHQQ',0x6b0,7,0x12,0,0,0,0)
    put('<IBBHQQ',0x6c8,22,0x12,0,1,0x1000,0)
    for i,(dst,typ,sym) in enumerate([(0x2000,16,1),(0x2008,17,1),(0x2020,7,2)]):
        put('<QQq',0x700+24*i,dst,(sym<<32)|typ,0)
    for i,(tag,v) in enumerate([(5,0x600),(10,len(names)),(6,0x680),(11,24),(7,0x700),(8,72),(9,24),(0,0)]):
        put('<qQ',0x2100+16*i,tag,v)
    put('<I',0x2204,7)
    # sub rsp,8; lea rdi,[rip+TLS index]; call [rip+GOT]; add rsp,8;
    # test rax,rax; jz failure; add dword [rax],1; mov eax,[rax]; ret;
    # failure: mov eax,-1; ret.
    code=(b'\x48\x83\xec\x08\x48\x8d\x3d'+struct.pack('<i',0x2000-0x100b)
          +b'\xff\x15'+struct.pack('<i',0x2020-0x1011)
          +b'\x48\x83\xc4\x08\x48\x85\xc0\x74\x06\x83\x00\x01\x8b\x00\xc3\xb8\xff\xff\xff\xff\xc3')
    b[0x1000:0x1000+len(code)]=code
    return b

def run():
    require(platform.machine()=='x86_64' and mmap.PAGESIZE==4096,"requires x86-64 4 KiB pages")
    path=Path(__file__).resolve().parent/'build'/('libnvg_tls.dylib' if sys.platform=='darwin' else 'libnvg_tls.so')
    runtime=TLSRuntime(path)
    with tempfile.TemporaryDirectory() as d:
        p=Path(d)/'fixed-fixture.so';p.write_bytes(fixture())
        m=Image(p,0);m.module_id=1
        with mmap.mmap(-1,m.span,flags=mmap.MAP_PRIVATE|mmap.MAP_ANON,prot=mmap.PROT_READ|mmap.PROT_WRITE) as buf:
            m.base=C.addressof(C.c_char.from_buffer(buf))
            plan=m.plan([m])
            require(plan['applied_simulated']==2 and len(plan['pending'])==1,"unexpected fixture relocations")
            pending=plan['pending'][0]
            require(pending['symbol']=='__tls_get_addr' and pending['target']=='0x2020' and pending['type']==7,"unexpected import")
            runtime.register(m);runtime.freeze();runtime.verify(m)
            struct.pack_into('<Q',m.image,0x2020,runtime.address)
            buf[:]=m.image
            libc=C.CDLL(None,use_errno=True)
            protect=libc.mprotect;protect.argtypes=[C.c_void_p,C.c_size_t,C.c_int];protect.restype=C.c_int
            # Do not grant executable permission to any vendor image or writable page.
            require(protect(m.base,4096,mmap.PROT_READ)==0,"mprotect metadata failed")
            require(protect(m.base+4096,4096,mmap.PROT_READ|mmap.PROT_EXEC)==0,
                    f"mprotect fixture RX refused (errno {C.get_errno()}); no protection changes requested")
            call=C.CFUNCTYPE(C.c_int)(m.base+4096)
            require([call(),call()]==[8,9],"main fixture results")
            results=[]
            def worker():results.extend([call(),call()])
            t=threading.Thread(target=worker);t.start();t.join()
            require(results==[8,9] and call()==10,"ELF TLS thread isolation")
            del call
    print("ELF_EXEC_FIXTURE PASS: RX code, RW data, DTPMOD64, DTPOFF64, native TLS call, independent threads; vendor_execution=false")
if __name__=='__main__':run()
