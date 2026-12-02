#!/usr/bin/env python3
"""Disposable, unprivileged RM root allocation/free probe. No vendor execution."""
import ctypes as C
import os,sys
from pathlib import Path
from abi_support import ABI,BASE
from nvrm_runtime_probe import Stats,Version,require
class Alloc(C.Structure):
    _fields_=[('root',C.c_uint32),('parent',C.c_uint32),('object',C.c_uint32),('cls',C.c_uint32),
              ('params',C.c_uint64),('size',C.c_uint32),('status',C.c_uint32)]
class Free(C.Structure):
    _fields_=[(n,C.c_uint32) for n in ('root','parent','object','status')]
assert C.sizeof(Alloc)==32 and C.sizeof(Free)==16
def main():
    if sys.platform!='darwin' or os.geteuid()==0:return 2
    a=ABI(Path(__file__).resolve().parent/'build/libnvg_abi.dylib',guest_fd=True)
    lib=a.lib;host=C.CDLL(None)
    def resolve(name,ret,*args):
        addr,why=a.resolve(name,'libc.so.6',BASE,host)
        require(addr and why.startswith('linux_abi:nvg_guest_'),name)
        return C.CFUNCTYPE(ret,*args)(addr)
    op=resolve('open',C.c_int,C.c_char_p,C.c_int)
    close=resolve('close',C.c_int,C.c_int)
    ioctl=resolve('ioctl',C.c_int,C.c_int,C.c_ulong,C.c_void_p)
    err=lib.nvg_errno_location;err.restype=C.POINTER(C.c_int)
    stat=lib.nvg_nvrm_stats;stat.argtypes=[C.POINTER(Stats)];stat.restype=C.c_int
    def errno():return err().contents.value
    active=False;fd=-1;error=None;created=freed=0
    alloc=Alloc(cls=0x41,status=0xffffffff);release=Free(status=0xffffffff)
    try:
        require(lib.nvg_guest_empty()==1,'namespace not empty')
        require(lib.nvg_nvrm_start_root_probe()==0,'start refused');active=True
        fd=op(b'/dev/nvidiactl',2);require(fd>=3,'open refused')
        version=Version(50,0,b'')
        require(ioctl(fd,0xc04846d2,C.byref(version))==0 and version.version==b'620.70.06','RM mismatch')
        require(ioctl(fd,0xc020462b,C.byref(alloc))==0,'alloc transport errno='+str(errno()))
        require(alloc.status==0 and alloc.object!=0,'RM alloc status=0x%x'%alloc.status)
        created=1
        release=Free(root=alloc.object,object=alloc.object,status=0xffffffff)
        require(ioctl(fd,0xc0104629,C.byref(release))==0,'free transport errno='+str(errno()))
        require(release.status==0,'RM free status=0x%x'%release.status);freed=1
    except Exception as exc:error=str(exc)
    finally:
        if fd>=0 and close(fd):error=error or 'close failed'
        if active and lib.nvg_nvrm_stop():error=error or 'stop failed'
    s=Stats()
    require(stat(C.byref(s))==0,'stats failed')
    if not error and (s.opened,s.closed,s.last_io_status,lib.nvg_guest_empty())!=(1,1,0,1):
        error='physical counters'
    print('NVRM_RM_ROOT_PROBE %s handle=0x%x alloc_status=0x%x free_status=0x%x created=%d freed=%d opened=%d closed=%d last_io=0x%x gpu_execution=false' %
          ('REFUSED' if error else 'PASS',alloc.object,alloc.status,release.status,created,freed,s.opened,s.closed,s.last_io_status))
    if error:print(error,file=sys.stderr)
    return 2 if error else 0
if __name__=='__main__':raise SystemExit(main())
