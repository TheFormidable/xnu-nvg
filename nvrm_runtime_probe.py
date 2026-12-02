#!/usr/bin/env python3
"""Physical NVRM probe using resolved functions in the actual shared runtime.
No vendor ELF execution, no generic ioctl, no root."""
import ctypes as C
import os
from pathlib import Path
import sys
from abi_support import ABI,BASE

class Stats(C.Structure):
    _fields_=[(n,C.c_uint64) for n in
              'opened closed caps_ok open_failed close_failed caps_failed last_io_status'.split()]

class Version(C.Structure):
    _fields_=[('cmd',C.c_uint32),('reply',C.c_uint32),('version',C.c_char*64)]

class PCI(C.Structure):
    _fields_=[('domain',C.c_uint32),('bus',C.c_uint8),('slot',C.c_uint8),
              ('function',C.c_uint8),('pad',C.c_uint8),('vendor_id',C.c_uint16),('device_id',C.c_uint16)]
class Card(C.Structure):
    _fields_=[('valid',C.c_uint8),('pad0',C.c_uint8*3),('pci',PCI),
              ('gpu_id',C.c_uint32),('interrupt_line',C.c_uint16),('pad1',C.c_uint16),
              ('reg_address',C.c_uint64),('reg_size',C.c_uint64),
              ('fb_address',C.c_uint64),('fb_size',C.c_uint64),
              ('minor_number',C.c_uint32),('dev_name',C.c_uint8*10),('pad2',C.c_uint8*2)]
assert C.sizeof(Card)==72 and Card.reg_address.offset==24 and Card.minor_number.offset==56

def require(ok,message):
    if not ok:raise RuntimeError(message)

def main():
    if sys.platform!='darwin' or os.geteuid()==0:
        print('Requires unprivileged Intel macOS',file=sys.stderr)
        return 2
    path=Path(__file__).resolve().parent/'build/libnvg_abi.dylib'
    a=ABI(path,guest_fd=True);lib=a.lib;host=C.CDLL(None)
    def resolved(name,ret,*args):
        addr,backend=a.resolve(name,'libc.so.6',BASE,host)
        require(addr and backend.startswith('linux_abi:nvg_guest_'),name+' not guest resolved')
        return C.CFUNCTYPE(ret,*args)(addr)
    op=resolved('open',C.c_int,C.c_char_p,C.c_int)
    dup=resolved('dup',C.c_int,C.c_int)
    close=resolved('close',C.c_int,C.c_int)
    read=resolved('read',C.c_ssize_t,C.c_int,C.c_void_p,C.c_size_t)
    ioctl=resolved('ioctl',C.c_int,C.c_int,C.c_ulong,C.c_void_p)
    version=Version(50,0,b'')
    cards=(Card*32)()
    start=lib.nvg_nvrm_start;start.argtypes=[];start.restype=C.c_int
    stop=lib.nvg_nvrm_stop;stop.argtypes=[];stop.restype=C.c_int
    stat=lib.nvg_nvrm_stats;stat.argtypes=[C.POINTER(Stats)];stat.restype=C.c_int
    caps=lib.nvg_guest_caps;caps.argtypes=[C.c_int,C.POINTER(C.c_uint64)];caps.restype=C.c_int
    err=lib.nvg_errno_location;err.argtypes=[];err.restype=C.POINTER(C.c_int)
    def errno():return err().contents.value
    def snapshot():
        s=Stats();require(stat(C.byref(s))==0,'stats failed');return s
    fds=set();started=False;first=C.c_uint64();second=C.c_uint64()
    error=None
    ctl_index=C.c_uint32();dev_index=C.c_uint32();alias_index=C.c_uint32()
    index=lib.nvg_guest_nvrm_index;index.argtypes=[C.c_int,C.POINTER(C.c_uint32)];index.restype=C.c_int
    try:
        require(lib.nvg_guest_empty()==1,'guest descriptors not empty')
        require(op(b'/dev/nvidiactl',2)==-1 and errno()==19,'backend unexpectedly active')
        require(start()==0,'backend start failed')
        started=True
        require(start()==16,'duplicate start not refused')
        require(snapshot().opened==0,'start opened hardware implicitly')
        require(op(b'/dev/nvidia1',2)==-1 and errno()==19,'unsupported device fd not refused')
        require(op(b'/dev/nvidiactl',0)==-1 and errno()==22,'read-only control not refused')
        fd=op(b'/dev/nvidiactl',2)
        require(fd>=3,'resolved open refused: '+str(errno()));fds.add(fd)
        require(caps(fd,C.byref(first))==0,'physical caps failed: '+str(errno()))
        alias=dup(fd);require(alias>=0 and alias!=fd,'resolved dup failed');fds.add(alias)
        require(stop()==16,'live connection shutdown not refused')
        require(close(fd)==0,'resolved close failed');fds.remove(fd)
        require(snapshot().closed==0,'alias did not retain connection')
        require(caps(fd,C.byref(second))==-1 and errno()==9,'stale guest descriptor accepted')
        require(caps(alias,C.byref(second))==0 and first.value==second.value,'alias caps mismatch')
        require(ioctl(alias,0xc04846d3,C.byref(version))==-1 and errno()==25,'unknown ioctl not refused')
        require(ioctl(alias,0xc04846d2,C.byref(version))==0,'RM version query refused: '+str(errno()))
        require(version.reply==1,'RM version reply not recognized')
        require(version.version==b'620.70.06','RM version mismatch: '+repr(version.version))
        require(ioctl(alias,0xc00046c8|(C.sizeof(cards)<<16),C.byref(cards))==0,
                'RM card query refused: '+str(errno()))
        require(cards[0].valid==1 and cards[0].pci.vendor_id==0x10de and cards[0].pci.device_id,
                'invalid physical card identity')
        require(all(bytes(c)==bytes(Card()) for c in cards[1:]),'unexpected extra card records')
        byte=C.c_char()
        require(read(alias,C.byref(byte),1)==-1 and errno()==95,'control read not refused')
        require(index(alias,C.byref(ctl_index))==0,'control index failed')
        dev=op(b'/dev/nvidia0',2)
        require(dev>=3,'device open refused: '+str(errno()));fds.add(dev)
        require(index(dev,C.byref(dev_index))==0,'device index failed')
        require(ctl_index.value!=dev_index.value,'physical clients share index')
        require(ioctl(dev,0xc04846d2,C.byref(version))==-1 and errno()==25,'device version accepted')
        require(ioctl(dev,0xc00446c9,None)==-1 and errno()==14,'null register argument accepted')
        da=dup(dev);require(da>=0 and da!=dev,'device dup failed');fds.add(da)
        require(close(dev)==0,'device original close failed');fds.remove(dev)
        require(index(da,C.byref(alias_index))==0 and alias_index.value==dev_index.value,'device alias identity changed')
        require(snapshot().closed==0,'device alias lost physical client')
        require(close(da)==0,'device final close failed');fds.remove(da)
        require(snapshot().closed==1,'device physical close count mismatch')
        require(close(alias)==0,'final close failed');fds.remove(alias)
        require(lib.nvg_guest_empty()==1,'guest fd leak')
    except Exception as e:error=str(e)
    finally:
        for fd in fds:
            if close(fd)!=0:error=error or 'cleanup close failed'
        if started:
            rc=stop()
            if rc:error=error or 'backend stop failed: '+str(rc)
    s=snapshot()
    if not error and (s.opened,s.closed,s.caps_ok,s.open_failed,s.close_failed,s.caps_failed)!=(2,2,2,0,0,0):
        error='unexpected physical counters'
    print('NVRM_RUNTIME_PROBE %s caps=0x%x opened=%d closed=%d caps_ok=%d last_io=0x%x gpu_execution=false' %
          ('REFUSED' if error else 'PASS',first.value,s.opened,s.closed,s.caps_ok,s.last_io_status))
    print('NVRM_RM_VERSION_PROBE %s version=%r reply=%d gpu_execution=false' %
          ('REFUSED' if error else 'PASS',version.version,version.reply))
    card=cards[0]
    print('NVRM_RM_CARD_PROBE %s pci=%04x:%02x:%02x.%x vendor=0x%04x device=0x%04x gpu_id=0x%x minor=%d reg_bytes=%d fb_bar_bytes=%d gpu_execution=false' %
          ('REFUSED' if error else 'PASS',card.pci.domain,card.pci.bus,card.pci.slot,
           card.pci.function,card.pci.vendor_id,card.pci.device_id,card.gpu_id,
           card.minor_number,card.reg_size,card.fb_size))
    print('NVRM_RM_DEVICE_PROBE %s ctl_index=%d device_index=%d alias_index=%d register_fd=unsupported gpu_execution=false' %
          ('REFUSED' if error else 'PASS',ctl_index.value,dev_index.value,alias_index.value))
    if error:print(error,file=sys.stderr)
    return 2 if error else 0
if __name__=='__main__':raise SystemExit(main())
