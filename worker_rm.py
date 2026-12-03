"""Opt-in read-only physical RM preflight, before any vendor constructor.
No raw ioctl forwarding, GPU allocations, submission, or invented card data."""
import ctypes as C
from elf_plan import require
class Version(C.Structure):
    _fields_=[('cmd',C.c_uint32),('reply',C.c_uint32),('version',C.c_char*64)]
class PCI(C.Structure):
    _fields_=[('domain',C.c_uint32),('bus',C.c_uint8),('slot',C.c_uint8),
              ('function',C.c_uint8),('pad',C.c_uint8),('vendor',C.c_uint16),('device',C.c_uint16)]
class Card(C.Structure):
    _fields_=[('valid',C.c_uint8),('pad0',C.c_uint8*3),('pci',PCI),('gpu_id',C.c_uint32),
              ('irq',C.c_uint16),('pad1',C.c_uint16),('reg_address',C.c_uint64),('reg_size',C.c_uint64),
              ('fb_address',C.c_uint64),('fb_size',C.c_uint64),('minor',C.c_uint32),
              ('name',C.c_uint8*10),('pad2',C.c_uint8*2)]
class Stats(C.Structure):
    _fields_=[(n,C.c_uint64) for n in ('opened','closed','caps_ok','open_failed','close_failed','caps_failed','last_io_status')]
assert C.sizeof(Version)==72 and C.sizeof(Card)==72 and Card.minor.offset==56 and C.sizeof(Stats)==56
def fn(lib,name,args,result=C.c_int):
    f=getattr(lib,name);f.argtypes=args;f.restype=result;return f
def snapshot(lib):
    s=Stats()
    rc=fn(lib,'nvg_nvrm_stats',[C.POINTER(Stats)])(C.byref(s))
    require(rc==0,'RM stats refused: '+str(rc))
    return {name:getattr(s,name) for name,_ in s._fields_}
def start(abi,version,emit,roots=False):
    lib=abi.lib
    profile='root_registration' if roots else 'query_only'
    init=fn(lib,'nvg_nvrm_start_worker_roots' if roots else 'nvg_nvrm_start',[])
    rc=init()
    require(rc==0,'RM backend start refused: '+str(rc))
    opened=[]
    ge=fn(lib,'nvg_errno_location',[],C.POINTER(C.c_int))
    op=fn(lib,'nvg_guest_open_control',[C.c_char_p,C.c_int])
    close=fn(lib,'nvg_guest_close',[C.c_int])
    def checked(rc,label):
        require(rc==0,label+' refused: '+str(ge()[0]))
    def open_one(path):
        fd=op(path,0x80002)
        require(fd>=3,'RM open '+path.decode()+' refused: '+str(ge()[0]))
        opened.append(fd);return fd
    try:
        ctl=open_one(b'/dev/nvidiactl')
        v=Version(cmd=50)
        checked(fn(lib,'nvg_guest_version',[C.c_int,C.POINTER(Version)])(ctl,C.byref(v)),'RM version')
        actual=v.version.decode('ascii','replace')
        require(v.reply==1 and actual==version,'RM version mismatch: '+actual)
        card=Card()
        checked(fn(lib,'nvg_guest_card',[C.c_int,C.POINTER(Card),C.c_size_t])(ctl,C.byref(card),1),'RM card')
        caps=C.c_uint64()
        checked(fn(lib,'nvg_guest_caps',[C.c_int,C.POINTER(C.c_uint64)])(ctl,C.byref(caps)),'RM caps')
        require(card.valid==1 and card.pci.vendor==0x10de and card.pci.device and card.minor==0,'invalid physical card')
        device=open_one(b'/dev/nvidia0')
        index=C.c_uint32()
        checked(fn(lib,'nvg_guest_nvrm_index',[C.c_int,C.POINTER(C.c_uint32)])(device,C.byref(index)),'RM device index')
    except Exception:
        emit('rm_preflight_error',**snapshot(lib))
        raise
    finally:
        errors=[close(fd) for fd in reversed(opened)]
        require(not any(errors),'RM preflight close failed')
    stats=snapshot(lib)
    require(stats['opened']==stats['closed']==2 and stats['close_failed']==0,'RM preflight lifetime mismatch')
    rc=fn(lib,'nvg_worker_device_namespace_enable',[C.POINTER(Card)])(C.byref(card))
    require(rc==0,'virtual device namespace refused: '+str(rc))
    emit('rm_preflight',profile=profile,version=actual,pci_vendor=hex(card.pci.vendor),
         pci_device=hex(card.pci.device),gpu_id=card.gpu_id,minor=card.minor,caps=hex(caps.value),
         device_index=index.value,virtual_nodes=['/dev/nvidiactl','/dev/nvidia0'],**stats)

def finish(abi,emit):
    """Terminal only; never resume guest execution after cleanup."""
    lib=abi.lib
    before=snapshot(lib)
    rc=fn(lib,'nvg_guest_worker_close_rm',[])()
    stop=fn(lib,'nvg_nvrm_stop',[])() if rc==0 else None
    after=snapshot(lib)
    emit('rm_terminal_cleanup',cleanup_rc=rc,stop_rc=stop,
         open_before=before['opened']-before['closed'],**after)
    return rc==0 and stop==0 and after['opened']==after['closed'] and not after['close_failed']
