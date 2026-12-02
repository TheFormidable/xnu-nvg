"""Verify a closed ELF namespace against actual RW image addresses."""
import ctypes as C
from elf_plan import require
def verify_registry(abi,images):
    lib=abi.lib
    reg=lib.nvg_link_register;reg.argtypes=[C.c_uint,C.c_char_p,C.c_char_p];reg.restype=C.c_int
    exp=lib.nvg_link_export_sized;exp.argtypes=[C.c_uint,C.c_char_p,C.c_char_p,C.c_size_t,C.c_size_t];exp.restype=C.c_int
    image=lib.nvg_link_image;image.argtypes=[C.c_uint,C.c_size_t,C.c_size_t,C.c_void_p,C.c_uint];image.restype=C.c_int
    class Info(C.Structure):
        _fields_=[('addr',C.c_size_t),('name',C.c_char_p),('phdr',C.c_void_p),('phnum',C.c_uint16)]
    class DlInfo(C.Structure):
        _fields_=[('fname',C.c_char_p),('fbase',C.c_void_p),('sname',C.c_char_p),('saddr',C.c_void_p)]
    CB=C.CFUNCTYPE(C.c_int,C.POINTER(Info),C.c_size_t,C.c_void_p)
    iterate=lib.nvg_dl_iterate_phdr;iterate.argtypes=[CB,C.c_void_p];iterate.restype=C.c_int
    addr=lib.nvg_dladdr;addr.argtypes=[C.c_void_p,C.POINTER(DlInfo)];addr.restype=C.c_int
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
            exports={}
            for name,entries in m.exports.items():
                if len(entries)!=1 or entries[0][1]!=1:continue
                v=entries[0][0]
                require(exp(m.module_id,name.encode(),b'',m.base+v,m.export_sizes[(name,v)])==0,"ELF export registration failed: "+name)
                exports[name]=m.base+v
            expected.append((m,soname,exports))
        require(freeze()==0,"ELF namespace freeze failed")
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
            require(close(handle)==0,"ELF namespace close failed")
            checks.append(dict(path=m.path.name,soname=soname,verified_exports=sorted(exports)))
        require(not op(b'nvg-nonexistent-fixture.so',2) and error() and not error(),"ELF missing module/error semantics")
        return dict(mode="closed_namespace_preflight",modules=checks,vendor_calls=0,program_headers_verified=True,address_lookup_verified=True,versioned_vendor_exports_supported=False)
    finally:
        reset()
