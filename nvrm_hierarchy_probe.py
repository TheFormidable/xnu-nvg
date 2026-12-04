#!/usr/bin/env python3
"""Disposable, unprivileged RM root allocation/free probe. No vendor execution."""
import ctypes as C
import os,sys
from pathlib import Path
from abi_support import ABI,BASE
from nvrm_runtime_probe import Stats,Version,Card,require
class Alloc(C.Structure):
    _fields_=[('root',C.c_uint32),('parent',C.c_uint32),('object',C.c_uint32),('cls',C.c_uint32),
              ('params',C.c_uint64),('size',C.c_uint32),('status',C.c_uint32)]
class Free(C.Structure):
    _fields_=[(n,C.c_uint32) for n in ('root','parent','object','status')]
assert C.sizeof(Alloc)==32 and C.sizeof(Free)==16
class Info(C.Structure):
    _fields_=[(n,C.c_uint32) for n in ('gpu_id','flags','device','subdevice','sli','board','instance')]+[('numa',C.c_int32)]
class Control(C.Structure):
    _fields_=[(n,C.c_uint32) for n in ('client','object','cmd','flags')]+[('params',C.c_uint64),('size',C.c_uint32),('status',C.c_uint32)]
class Device(C.Structure):
    _fields_=[(n,C.c_uint32) for n in ('device','share','target_client','target_device','flags','pad')]+[(n,C.c_uint64) for n in ('va_size','va_start','va_limit')]+[('va_mode',C.c_uint32),('pad2',C.c_uint32)]
assert C.sizeof(Info)==32 and C.sizeof(Control)==32 and C.sizeof(Device)==56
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
    handles=[];info=Info();dev=Alloc();sub=Alloc();gfd=-1;gopen=0
    alloc=Alloc(cls=0x41,status=0xffffffff);release=Free(status=0xffffffff)
    try:
        require(lib.nvg_guest_empty()==1,'namespace not empty')
        require(lib.nvg_nvrm_start_hierarchy_probe()==0,'start refused');active=True
        fd=op(b'/dev/nvidiactl',2);require(fd>=3,'open refused')
        # K1: the RM allocates a device only for a process that has the GPU open (nv_is_gpu_accessible), as on Linux
        gfd=op(b'/dev/nvidia0',2);require(gfd>=3,'gpu open refused errno='+str(errno()));gopen=1
        version=Version(50,0,b'')
        require(ioctl(fd,0xc04846d2,C.byref(version))==0 and version.version==b'620.70.06','RM mismatch')
        require(ioctl(fd,0xc020462b,C.byref(alloc))==0,'alloc transport errno='+str(errno()))
        require(alloc.status==0 and alloc.object!=0,'RM alloc status=0x%x'%alloc.status)
        created=1;handles.append((alloc.object,0))
        card=Card()
        require(ioctl(fd,0xc04846c8,C.byref(card))==0 and card.valid==1,'card query')
        info=Info(gpu_id=card.gpu_id)
        q=Control(client=alloc.object,object=alloc.object,cmd=0x205,params=C.addressof(info),size=C.sizeof(info),status=0xffffffff)
        require(ioctl(fd,0xc020462a,C.byref(q))==0,'GPU ID query transport errno='+str(errno()))
        require(q.status==0,'GPU ID query RM status=0x%x'%q.status)
        d=Device(device=info.device,share=alloc.object)
        dev=Alloc(root=alloc.object,parent=alloc.object,cls=0x80,params=C.addressof(d),size=C.sizeof(d),status=0xffffffff)
        require(ioctl(fd,0xc020462b,C.byref(dev))==0,'device alloc transport errno='+str(errno()))
        require(dev.status==0 and dev.object,'device RM status=0x%x'%dev.status)
        created+=1;handles.append((dev.object,alloc.object))
        s=C.c_uint32(info.subdevice)
        sub=Alloc(root=alloc.object,parent=dev.object,cls=0x2080,params=C.addressof(s),size=C.sizeof(s),status=0xffffffff)
        require(ioctl(fd,0xc020462b,C.byref(sub))==0,'subdevice alloc transport errno='+str(errno()))
        require(sub.status==0 and sub.object,'subdevice RM status=0x%x'%sub.status)
        created+=1;handles.append((sub.object,dev.object))
    except Exception as exc:error=str(exc)
    finally:
        for obj,parent in reversed(handles):
            release=Free(root=alloc.object,parent=parent,object=obj,status=0xffffffff)
            if ioctl(fd,0xc0104629,C.byref(release)) or release.status:
                error=error or 'free failed handle=0x%x status=0x%x errno=%d'%(obj,release.status,errno())
                break
            freed+=1
        if gfd>=0 and close(gfd):error=error or 'gpu close failed'
        if fd>=0 and close(fd):error=error or 'close failed'
        if active and lib.nvg_nvrm_stop():error=error or 'stop failed'
    s=Stats()
    require(stat(C.byref(s))==0,'stats failed')
    if not error and (s.opened-gopen,s.closed-gopen,s.last_io_status,lib.nvg_guest_empty())!=(1,1,0,1):
        error='physical counters'
    if not error and (created,freed)!=(3,3):error='incomplete hierarchy'
    print('NVRM_RM_HIERARCHY_PROBE %s root=0x%x device=0x%x subdevice=0x%x device_instance=%d subdevice_instance=%d created=%d freed=%d opened=%d closed=%d last_io=0x%x gpu_execution=false' %
          ('REFUSED' if error else 'PASS',alloc.object,dev.object,sub.object,info.device,info.subdevice,created,freed,s.opened,s.closed,s.last_io_status))
    if error:print(error,file=sys.stderr)
    return 2 if error else 0
if __name__=='__main__':raise SystemExit(main())
