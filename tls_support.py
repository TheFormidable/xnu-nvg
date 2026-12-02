"""Register relocated TLS templates in a standalone native runtime."""
import ctypes as C
import threading
from pathlib import Path
from elf_plan import require
class Index(C.Structure):
    _fields_=[("module",C.c_uint64),("offset",C.c_uint64)]
class TLSRuntime:
    def __init__(self,path):
        self.lib=C.CDLL(str(Path(path).resolve(strict=True)))
        self.lib.nvg_tls_register.argtypes=[C.c_uint,C.c_void_p,C.c_size_t,C.c_size_t,C.c_size_t]
        self.lib.nvg_tls_register.restype=C.c_int
        self.lib.nvg_tls_freeze.argtypes=[]
        self.lib.nvg_tls_freeze.restype=C.c_int
        self.lib.nvg_tls_get_addr.argtypes=[C.POINTER(Index)]
        self.lib.nvg_tls_get_addr.restype=C.c_void_p
        self.address=C.cast(self.lib.nvg_tls_get_addr,C.c_void_p).value
    def register(self,m):
        t=m.tls
        require(t is not None,"no TLS template")
        data=bytes(m.image[t['vaddr']:t['vaddr']+t['filesz']])
        buf=C.create_string_buffer(data)
        rc=self.lib.nvg_tls_register(m.module_id,buf,t['filesz'],t['memsz'],t['alignment'])
        require(rc==0,f"TLS registration {m.path.name}: {rc}")
    def freeze(self):
        require(self.lib.nvg_tls_freeze()==0,"TLS freeze failed")
    def get(self,module,offset=0):
        return self.lib.nvg_tls_get_addr(C.byref(Index(module,offset)))
    def verify(self,m):
        t=m.tls
        expected=bytes(m.image[t['vaddr']:t['vaddr']+t['filesz']])+bytes(t['memsz']-t['filesz'])
        a=self.get(m.module_id)
        require(a and a%t['alignment']==0 and C.string_at(a,t['memsz'])==expected,"main TLS template mismatch")
        results=[]
        def worker():
            b=self.get(m.module_id)
            results.append(bool(b and b!=a and b%t['alignment']==0 and C.string_at(b,t['memsz'])==expected))
        thread=threading.Thread(target=worker);thread.start();thread.join()
        require(results==[True],"TLS worker mismatch")
        require(not self.get(m.module_id,t['memsz']),"TLS bounds check failed")
        return dict(path=m.path.name,module_id=m.module_id,filesz=t['filesz'],memsz=t['memsz'],alignment=t['alignment'],independent_thread_template=True)
