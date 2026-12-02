#!/usr/bin/env python3
"""Standalone disposable registration probe. No other NVRM clients in this process."""
import ctypes as C
import os,sys
from pathlib import Path
from abi_support import ABI,BASE
from nvrm_runtime_probe import Stats,Version,require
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
    dup=resolve('dup',C.c_int,C.c_int)
    ioctl=resolve('ioctl',C.c_int,C.c_int,C.c_ulong,C.c_void_p)
    stat=lib.nvg_nvrm_stats;stat.argtypes=[C.POINTER(Stats)];stat.restype=C.c_int
    err=lib.nvg_errno_location;err.restype=C.POINTER(C.c_int)
    def errno():return err().contents.value
    def snapshot():
        s=Stats();require(stat(C.byref(s))==0,'stats');return s
    index=lib.nvg_guest_nvrm_index;index.argtypes=[C.c_int,C.POINTER(C.c_uint32)]
    fds=[];error=None;active=False;ci=C.c_uint32();di=C.c_uint32()
    try:
        require(lib.nvg_guest_empty()==1,'not empty')
        require(lib.nvg_nvrm_start_registration_probe()==0,'start refused');active=True
        c=op(b'/dev/nvidiactl',2);require(c>=3,'ctl open');fds.append(c)
        version=Version(50,0,b'')
        require(ioctl(c,0xc04846d2,C.byref(version))==0 and version.version==b'620.70.06','RM version mismatch')
        d=op(b'/dev/nvidia0',2);require(d>=3,'dev open');fds.append(d)
        require(index(c,C.byref(ci))==0 and index(d,C.byref(di))==0 and ci.value!=di.value,'indices')
        alias=dup(d);require(alias>=0,'dup');fds.append(alias)
        arg=C.c_int32(c)
        require(ioctl(alias,0xc00446c9,C.byref(arg))==0,'RM register refused errno='+str(errno()))
        require(arg.value==c,'guest fd overwritten')
        require(ioctl(d,0xc00446c9,C.byref(arg))==-1 and errno()==16,'repeat accepted')
        require(close(c)==0,'control close');fds.remove(c)
        require(snapshot().closed==0,'control not retained')
        require(close(d)==0,'device close');fds.remove(d)
        require(snapshot().closed==0,'device not retained')
        require(close(alias)==0,'alias close');fds.remove(alias)
        require(snapshot().closed==2 and lib.nvg_guest_empty()==1,'physical cleanup')
    except Exception as e:error=str(e)
    finally:
        for fd in reversed(fds):
            if close(fd):error=error or 'cleanup failed'
        if active and lib.nvg_nvrm_stop():error=error or 'stop failed'
    s=snapshot()
    if not error and (s.opened,s.closed,s.last_io_status)!=(2,2,0):error='physical counters'
    print('NVRM_RM_REGISTER_PROBE %s ctl_index=%d device_index=%d opened=%d closed=%d last_io=0x%x gpu_execution=false' %
          ('REFUSED' if error else 'PASS',ci.value,di.value,s.opened,s.closed,s.last_io_status))
    if error:print(error,file=sys.stderr)
    return 2 if error else 0
if __name__=='__main__':raise SystemExit(main())
