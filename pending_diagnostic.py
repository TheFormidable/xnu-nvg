"""Opt-in fail-stop experiment. Pending relocations stay pending in reports."""
import ctypes as C
import struct
from elf_plan import require
import os as _os
from driver_versions import DEFAULT_VERSION as _DV
VERSION=_os.environ.get('NVG_DRIVER_VERSION') or _DV   # the pinned release being built
CORE='libnvidia-eglcore.so.'+VERSION
COMP='libnvidia-gpucomp.so.'+VERSION
BASE='GLIBC_2.2.5'
EXPECTED={
    CORE:{('backtrace','libc.so.6',BASE),('gnu_get_libc_version','libc.so.6',BASE),
          ('lockf','libc.so.6',BASE),('sched_getaffinity','libc.so.6','GLIBC_2.3.4')},
    COMP:{('execv','libc.so.6',BASE),('execve','libc.so.6',BASE),
          ('fork','libpthread.so.0',BASE),('mallinfo','libc.so.6',BASE),
          ('sched_getaffinity','libc.so.6','GLIBC_2.3.4')},
}
def classify(module,p,addend):
    name=p['symbol']; key=(name,p['provider'],p['version'])
    require(not p['defined'] and addend==0,'diagnostic requires undefined zero-addend import')
    if module==COMP and key==('__morestack',None,None):
        require(p['type']==6 and p['binding']==2 and p['symbol_type']==0,'unexpected morestack relocation')
        return 'undefined_weak_zero'
    require(key in EXPECTED.get(module,set()) and p['type']==7 and p['binding']==1 and p['symbol_type']==2,
            'unreviewed diagnostic relocation: '+str((module,key)))
    return 'fail_stop'
def install_guards(abi,images,rows,emit):
    """Validate the entire plan before writing any slot, while all images are RW.
    Do not remove pending entries or register guards as dynamic exports."""
    require(len(images)==len(rows),'diagnostic row mismatch')
    plans=[];seen=set()
    for m,row in zip(images,rows):
        require(row['path']==m.path.name,'diagnostic module mismatch')
        pending=row['pending']
        if not pending:continue
        targets={int(p['target'],16) for p in pending}
        addends={dst:add for dst,typ,si,add in m.relocations() if dst in targets}
        for p in pending:
            dst=int(p['target'],16);key=(m.path.name,p['symbol'])
            require(key not in seen,'duplicate diagnostic import')
            seen.add(key)
            require(dst in addends and dst%8==0,'missing relocation metadata')
            m.check(dst,8,2)
            policy=classify(m.path.name,p,addends[dst])
            if policy=='undefined_weak_zero':
                require(not any(p['symbol'] in x.exports for x in images),'weak symbol has an ELF provider')
                require(not any(name==p['symbol'] for _,_,name in abi.wrapped),'weak symbol has an ABI provider')
                address=0
            else:
                address=C.cast(getattr(abi.lib,'nvg_pending_guard_'+p['symbol']),C.c_void_p).value
                require(address,'missing fail-stop target')
            plans.append((m,dst,p,policy,address))
    require(len(plans)==sum(len(r['pending']) for r in rows),'diagnostic accounting mismatch')
    for m,dst,p,policy,address in plans:
        C.c_uint64.from_address(m.base+dst).value=address
        struct.pack_into('<Q',m.image,dst,address)
        require(C.c_uint64.from_address(m.base+dst).value==address,'diagnostic readback')
        emit('pending_relocation',module=m.path.name,symbol=p['symbol'],provider=p['provider'],
             version=p['version'],target=p['target'],policy=policy,abi_implemented=False)
    emit('pending_guard_plan',pending=len(plans),fail_stop=sum(x[3]=='fail_stop' for x in plans),
         weak_zero=sum(x[3]=='undefined_weak_zero' for x in plans),diagnostic_only=True)
    return len(plans)
