"""Verify a closed ELF namespace against actual RW image addresses."""
import ctypes as C
from elf_plan import require
def verify_registry(abi,images):
    lib=abi.lib
    reg=lib.nvg_link_register;reg.argtypes=[C.c_uint,C.c_char_p,C.c_char_p];reg.restype=C.c_int
    exp=lib.nvg_link_export;exp.argtypes=[C.c_uint,C.c_char_p,C.c_char_p,C.c_size_t];exp.restype=C.c_int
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
            exports={}
            for name,entries in m.exports.items():
                if len(entries)!=1 or entries[0][1]!=1:continue
                v=entries[0][0]
                require(exp(m.module_id,name.encode(),b'',m.base+v)==0,"ELF export registration failed: "+name)
                exports[name]=m.base+v
            expected.append((m,soname,exports))
        require(freeze()==0,"ELF namespace freeze failed")
        checks=[]
        for m,soname,exports in expected:
            handle=op(soname.encode(),2)
            require(handle,"ELF namespace lookup failed")
            for name,address in exports.items():
                require(sym(handle,name.encode())==address,"ELF export readback: "+name)
            require(close(handle)==0,"ELF namespace close failed")
            checks.append(dict(path=m.path.name,soname=soname,verified_exports=sorted(exports)))
        require(not op(b'nvg-nonexistent-fixture.so',2) and error() and not error(),"ELF missing module/error semantics")
        return dict(mode="closed_namespace_preflight",modules=checks,vendor_calls=0,versioned_vendor_exports_supported=False)
    finally:
        reset()
