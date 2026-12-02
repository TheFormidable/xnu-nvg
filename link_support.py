"""Verify a closed ELF namespace against actual RW image addresses."""
import ctypes as C
from elf_plan import require
def register_abi_providers(abi,images):
    """Virtual providers expose only reviewed callable ABI addresses.
    They have no fabricated ELF headers or link_map. Unversioned lookup is
    enabled only where every registered version resolves identically."""
    from abi_support import BASE,DIRECT_ABI
    from native_bind import DIRECT
    from collections import defaultdict
    lib=abi.lib
    reg=lib.nvg_link_register;reg.argtypes=[C.c_uint,C.c_char_p,C.c_char_p];reg.restype=C.c_int
    exp=lib.nvg_link_export;exp.argtypes=[C.c_uint,C.c_char_p,C.c_char_p,C.c_size_t];exp.restype=C.c_int
    enable=lib.nvg_link_enable_worker_scope;enable.argtypes=[];enable.restype=C.c_int
    require(abi.guest_fd,'worker namespace needs guest descriptor ABI')
    providers=('libpthread.so.0','libc.so.6','libdl.so.2','libm.so.6','librt.so.1')
    used={m.module_id for m in images}
    slots=[i for i in range(1,129) if i not in used]
    require(len(slots)>=len(providers),'no registry slots for ABI providers')
    host=C.CDLL(None)
    entries=defaultdict(dict)
    for provider,version,name in sorted(abi.wrapped):
        if provider not in providers:continue
        address,_=abi.resolve(name,provider,version,host)
        require(address,'ABI dynamic address missing: '+name)
        entries[(provider,name)][version]=address
    for name in sorted(DIRECT|DIRECT_ABI):
        address,_=abi.resolve(name,'libc.so.6',BASE,host)
        if not address and name in DIRECT:
            fn=getattr(host,name,None)
            if fn is not None:address=C.cast(fn,C.c_void_p).value
        if address:entries[('libc.so.6',name)][BASE]=address
    # FILE data slots are the same Linux-compatible pointer slots already
    # bound by the relocator, not Darwin's own stdio globals.
    for name in ('stdin','stdout','stderr'):
        address,_=abi.resolve_data(name,'libc.so.6',BASE,8)
        require(address,'ABI stdio data slot missing')
        entries[('libc.so.6',name)][BASE]=address
    stats={}
    for provider,id in zip(providers,slots):
        require(reg(id,provider.encode(),provider.encode())==0,'ABI provider registration: '+provider)
        exact=defaults=0
        for (pr,name),versions in sorted(entries.items()):
            if pr!=provider:continue
            for version,address in sorted(versions.items()):
                require(exp(id,name.encode(),version.encode(),address)==0,'ABI dynamic version: '+name)
                exact+=1
            if len(set(versions.values()))==1:
                require(exp(id,name.encode(),b'',next(iter(versions.values())))==0,'ABI dynamic default: '+name)
                defaults+=1
        stats[provider]=dict(exact=exact,defaults=defaults)
    require(enable()==0,'worker global scope refused')
    return stats

def verify_worker_scope(abi):
    lib=abi.lib
    op=lib.nvg_dlopen;op.argtypes=[C.c_char_p,C.c_int];op.restype=C.c_void_p
    sym=lib.nvg_dlsym;sym.argtypes=[C.c_void_p,C.c_char_p];sym.restype=C.c_void_p
    vsym=lib.nvg_dlvsym;vsym.argtypes=[C.c_void_p,C.c_char_p,C.c_char_p];vsym.restype=C.c_void_p
    close=lib.nvg_dlclose;close.argtypes=[C.c_void_p];close.restype=C.c_int
    err=lib.nvg_dlerror;err.argtypes=[];err.restype=C.c_char_p
    from abi_support import BASE
    host=C.CDLL(None)
    pthread=op(b'libpthread.so.0',0x101);main=op(None,0x101)
    require(pthread and main,'worker pthread/main handles missing')
    names=[(name,BASE) for name in ('pthread_once','pthread_self','pthread_equal','pthread_key_create','pthread_getspecific','pthread_setspecific','pthread_mutex_lock','pthread_attr_getstacksize','pthread_rwlock_tryrdlock','pthread_exit','pthread_getcpuclockid')]
    names += [('pthread_setname_np','GLIBC_2.12'),('pthread_setaffinity_np','GLIBC_2.3.4')]
    for name,version in names:
        address,_=abi.resolve(name,'libpthread.so.0',version,host)
        require(address and sym(pthread,name.encode())==address and vsym(pthread,name.encode(),version.encode())==address,
                'worker pthread dynamic lookup mismatch: '+name)
        require(sym(main,name.encode())==address and sym(None,name.encode())==address,'worker global lookup mismatch: '+name)
    require(not vsym(pthread,b'pthread_once',b'GLIBC_9.99') and err(),'worker unknown version accepted')
    require(not op(b'/usr/lib/libSystem.B.dylib',0x101) and err(),'worker native dylib path accepted')
    libc=op(b'libc.so.6',1)
    require(libc,'worker libc handle missing')
    for name,version in [('memalign',BASE),('clock_gettime','GLIBC_2.17')]:
        address,_=abi.resolve(name,'libc.so.6',version,host)
        require(address and sym(libc,name.encode())==address and vsym(libc,name.encode(),version.encode())==address,
                'worker libc dynamic lookup mismatch: '+name)
        require(sym(main,name.encode())==address and vsym(None,name.encode(),version.encode())==address,
                'worker global libc lookup mismatch: '+name)
    require(close(libc)==0,'worker libc close failed')
    require(close(main)==0 and close(pthread)==0,'worker handle cleanup')
    print('ELF_WORKER_DYNAMIC_ALLOC_CLOCK PASS memalign=1 clock_gettime_GLIBC_2.17=1',flush=True)
    print('ELF_WORKER_DYNAMIC_SCOPE PASS pthread=13 main=13 exact_versions=13',flush=True)

def verify_registry(abi,images,on_ready=None):
    lib=abi.lib
    reg=lib.nvg_link_register;reg.argtypes=[C.c_uint,C.c_char_p,C.c_char_p];reg.restype=C.c_int
    exp=lib.nvg_link_export_sized;exp.argtypes=[C.c_uint,C.c_char_p,C.c_char_p,C.c_size_t,C.c_size_t];exp.restype=C.c_int
    image=lib.nvg_link_image;image.argtypes=[C.c_uint,C.c_size_t,C.c_size_t,C.c_void_p,C.c_uint];image.restype=C.c_int
    dynamic=lib.nvg_link_dynamic;dynamic.argtypes=[C.c_uint,C.c_size_t];dynamic.restype=C.c_int
    record=lib.nvg_link_symbol_record;record.argtypes=[C.c_uint,C.c_char_p,C.c_size_t,C.c_size_t];record.restype=C.c_int
    class LinkMap(C.Structure):
        _fields_=[('addr',C.c_size_t),('name',C.c_char_p),('dynamic',C.c_void_p),('next',C.c_void_p),('prev',C.c_void_p)]
    class Info(C.Structure):
        _fields_=[('addr',C.c_size_t),('name',C.c_char_p),('phdr',C.c_void_p),('phnum',C.c_uint16)]
    class DlInfo(C.Structure):
        _fields_=[('fname',C.c_char_p),('fbase',C.c_void_p),('sname',C.c_char_p),('saddr',C.c_void_p)]
    CB=C.CFUNCTYPE(C.c_int,C.POINTER(Info),C.c_size_t,C.c_void_p)
    iterate=lib.nvg_dl_iterate_phdr;iterate.argtypes=[CB,C.c_void_p];iterate.restype=C.c_int
    addr=lib.nvg_dladdr;addr.argtypes=[C.c_void_p,C.POINTER(DlInfo)];addr.restype=C.c_int
    addr1=lib.nvg_dladdr1;addr1.argtypes=[C.c_void_p,C.POINTER(DlInfo),C.POINTER(C.c_void_p),C.c_int];addr1.restype=C.c_int
    freeze=lib.nvg_link_freeze;freeze.argtypes=[];freeze.restype=C.c_int
    reset=lib.nvg_link_reset;reset.argtypes=[];reset.restype=None
    op=lib.nvg_dlopen;op.argtypes=[C.c_char_p,C.c_int];op.restype=C.c_void_p
    sym=lib.nvg_dlsym;sym.argtypes=[C.c_void_p,C.c_char_p];sym.restype=C.c_void_p
    close=lib.nvg_dlclose;close.argtypes=[C.c_void_p];close.restype=C.c_int
    error=lib.nvg_dlerror;error.argtypes=[];error.restype=C.c_char_p
    expected=[]
    try:
        for m in images:
            soname=m.string(m.tag(14)) if 14 in m.tags else m.path.name
            require(reg(m.module_id,m.path.name.encode(),soname.encode())==0,"ELF module registration failed: "+m.path.name)
            table=C.create_string_buffer(m.phdr_bytes)
            require(image(m.module_id,m.base,m.span,table,m.phnum)==0,'ELF image metadata refused: '+m.path.name)
            import struct
            dyn=[struct.unpack_from('<IIQQQQQQ',m.phdr_bytes,i*56)[3] for i in range(m.phnum) if struct.unpack_from('<I',m.phdr_bytes,i*56)[0]==2]
            require(len(dyn)==1 and dynamic(m.module_id,m.base+dyn[0])==0,'ELF dynamic metadata refused')
            records={}
            for i in range(1,m.nsym):
                name,bind,typ,vis,ndx,val,size,version=m.symbol(i)
                if ndx and ndx<0xff00 and bind==1 and typ in (0,1,2) and vis in (0,3) and version<=1:
                    records.setdefault((name,val),[]).append(m.base+m.symtab+i*24)
            exports={}
            for name,entries in m.exports.items():
                if len(entries)!=1 or entries[0][1]!=1:continue
                v=entries[0][0]
                require(exp(m.module_id,name.encode(),b'',m.base+v,m.export_sizes[(name,v)])==0,"ELF export registration failed: "+name)
                matches=records.get((name,v),[])
                require(len(matches)==1 and record(m.module_id,name.encode(),m.base+v,matches[0])==0,'ELF symbol metadata refused: '+name)
                exports[name]=m.base+v
            expected.append((m,soname,exports))
        provider_stats=register_abi_providers(abi,images) if on_ready is not None else None
        require(freeze()==0,"ELF namespace freeze failed")
        if provider_stats is not None:
            verify_worker_scope(abi)
            import json
            print("ELF_WORKER_ABI_PROVIDERS "+json.dumps(provider_stats,sort_keys=True),flush=True)
        seen=[]
        @CB
        def visit(p,n,_):
            if n!=C.sizeof(Info):return -1
            info=p.contents
            if not info.phdr or not info.phnum:return -1
            seen.append((info.addr,info.name,C.string_at(info.phdr,info.phnum*56)))
            return 0
        require(iterate(visit,None)==0,'ELF program header iteration refused')
        require(seen==[(m.base,m.path.name.encode(),m.phdr_bytes) for m,_,_ in expected],
                'ELF program header metadata mismatch')
        checks=[]
        for m,soname,exports in expected:
            handle=op(soname.encode(),2)
            require(handle,"ELF namespace lookup failed")
            for name,address in exports.items():
                require(sym(handle,name.encode())==address,"ELF export readback: "+name)
            for start,end,flags,off,filesz in m.loads:
                info=DlInfo()
                require(addr(m.base+start,C.byref(info))==1 and info.fname==m.path.name.encode(),
                        'ELF address lookup failed: '+m.path.name)
            extra=C.c_void_p()
            require(addr1(m.base+m.loads[0][0],C.byref(info),C.byref(extra),2)==1 and extra.value,'ELF link_map lookup refused')
            lm=LinkMap.from_address(extra.value)
            require(lm.addr==m.base and lm.name==m.path.name.encode() and lm.dynamic,'ELF link_map identity mismatch')
            for name,address in list(exports.items())[:8]:
                require(addr1(address,C.byref(info),C.byref(extra),1)==1,'ELF symbol record lookup refused')
                if extra.value:
                    require(m.base+m.symtab<=extra.value<m.base+m.symtab+m.nsym*24,'ELF symbol record outside table')
            require(close(handle)==0,"ELF namespace close failed")
            checks.append(dict(path=m.path.name,soname=soname,verified_exports=sorted(exports)))
        require(not op(b'nvg-nonexistent-fixture.so',2) and error() and not error(),"ELF missing module/error semantics")
        if on_ready is not None:on_ready()
        return dict(mode="closed_namespace_preflight",modules=checks,vendor_calls=0,program_headers_verified=True,address_lookup_verified=True,dladdr1_metadata_verified=True,versioned_vendor_exports_supported=False)
    finally:
        reset()

def set_worker_paths(abi,images):
    """Expose verified actual local ELF paths only in the explicit experiment."""
    import os
    fn=abi.lib.nvg_link_worker_path
    fn.argtypes=[C.c_uint,C.c_char_p];fn.restype=C.c_int
    for m in images:
        path=os.fsencode(m.path.resolve(strict=True))
        require(fn(m.module_id,path)==0,'worker module path refused: '+m.path.name)
