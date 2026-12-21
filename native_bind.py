#!/usr/bin/env python3
"""Native RW mapping and conservative glibc binding; default CLI never executes vendor code."""
import argparse
import ctypes
import json
import mmap
from pathlib import Path
import platform
import struct
from collections import Counter
from elf_plan import Image,require,unpack,MASK,combine_inventories

# C ABI functions with no OS-specific structs, flags, callbacks, or errno contract.
# Only the exact observed Linux version/provider is admitted.
DIRECT=set("memcpy memmove memset memcmp memchr strlen strcmp strncmp strcpy strncpy strcat strchr strrchr strstr".split())
WEAK=set("_ITM_deregisterTMCloneTable _ITM_registerTMCloneTable __gmon_start__ __cxa_finalize".split())
# Optional instrumentation symbols only. Never null a required import or
# an arbitrary weak import. This is the reviewed closed RW inventory scope.
WEAK_NULL=set("_ITM_deregisterTMCloneTable _ITM_registerTMCloneTable __gmon_start__ ZSTD_trace_compress_begin ZSTD_trace_compress_end ZSTD_trace_decompress_begin ZSTD_trace_decompress_end".split())
def weak_null_allowed(name,binding,symbol_type,defined,provider,version,relocation,addend):
    return (name in WEAK_NULL and binding==2 and symbol_type in (0,2)
            and not defined and provider is None and version is None
            and relocation==6 and addend==0)
def reviewed_morestack_zero(m,images,abi,worker_rw,name,binding,symbol_type,defined,provider,version,relocation,addend):
    # Standard ELF undefined weak GLOB_DAT semantics in this closed worker
    # namespace only; not an assertion that a subsequent call is safe.
    return (worker_rw and abi is not None and m.path.name=='libnvidia-gpucomp.so.'+(__import__('os').environ.get('NVG_DRIVER_VERSION') or __import__('driver_versions').DEFAULT_VERSION)
            and name=='__morestack' and binding==2 and symbol_type==0 and not defined
            and provider is None and version is None and relocation==6 and addend==0
            and not any(name in x.exports for x in images)
            and not any(n==name for _,_,n in abi.wrapped))
def versions(m):
    """GNU Verneed / Vernaux: identify the provider and version, not just its index."""
    n=m.tag(0x6fffffff,0); ptr=m.tag(0x6ffffffe,0)
    require(n<=4096 and (not n or ptr),"invalid DT_VERNEED")
    result={}
    for i in range(n):
        m.check(ptr,16)
        ver,count,file,aux,nxt=unpack('<HHIII',m.image,ptr)
        require(ver==1 and 0<count<=4096 and aux>=16,"invalid Verneed")
        provider=m.string(file); a=ptr+aux
        for j in range(count):
            m.check(a,16)
            h,flags,other,name,anext=unpack('<IHHII',m.image,a)
            key=other&0x7fff
            require(key>1 and key not in result,"duplicate/invalid version index")
            result[key]=(provider,m.string(name))
            if j+1<count: require(anext>=16,"invalid Vernaux chain");a+=anext
            else: require(anext==0,"unterminated Vernaux chain")
        if i+1<n: require(nxt>=16,"invalid Verneed chain");ptr+=nxt
        else: require(nxt==0,"unterminated Verneed chain")
    return result
def group(name,binding):
    if binding==2 and name in WEAK:return "weak_optional_unresolved"
    if name.startswith("pthread_"):return "pthread_layout_and_sync"
    if name.startswith("dl"):return "dynamic_linker"
    if name in ("__errno_location","syscall"):return "linux_errno_or_syscall"
    if name in ("open","open64","openat64","close","ioctl","fcntl","dup","read","write","mmap","mmap64","munmap","mlock","munlock","poll","ppoll","select","lseek","lseek64"):return "device_fd_memory"
    if name in ("socket","socketpair","accept","bind","connect","listen","recv","recvmsg","send","sendmsg","setsockopt","shutdown"):return "socket_abi"
    if "stat" in name or name in ("opendir","readdir","closedir","scandir","scandir64","alphasort","alphasort64","__xmknod"):return "filesystem_layout"
    if name.startswith("posix_spawn") or name=="waitpid":return "process_abi"
    if name in DIRECT:return "direct_symbol_unavailable"
    return "libc_review"
def native_bind(root,inventory,host=None,tls_runtime=None,abi_runtime=None,guest_fd=False,worker_rw=False,on_ready=None):
    require(platform.machine().lower() in ("x86_64","amd64"),"requires x86-64 process")
    require(inventory['elf']['stage']=='STATIC_ONLY',"invalid inventory")
    host=host or ctypes.CDLL(None)
    from abi_support import ABI
    require(not guest_fd or abi_runtime is not None,'guest fd profile needs ABI runtime')
    require(not worker_rw or (guest_fd and abi_runtime is not None),'worker RW profile requires guest fd and runtime')
    abi=ABI(abi_runtime,guest_fd=guest_fd,isolated_worker=worker_rw) if abi_runtime is not None else None
    require(on_ready is None or (worker_rw and guest_fd and abi_runtime and tls_runtime),'execution callback requires complete worker runtime')
    mappings=[];images=[];rows=[];total=0
    stdio_ready=False;stdio_files=[]
    try:
        if guest_fd:
            import tempfile
            for _ in range(2):stdio_files.append(tempfile.TemporaryFile())
            # The explicit child is normally launched with stderr captured
            # by its parent. Preserve genuine vendor diagnostics on abort.
            # RW-only profiles keep all stdio private. No terminal/device import.
            import os,stat
            if on_ready is not None and (stat.S_ISFIFO(os.fstat(2).st_mode) or stat.S_ISREG(os.fstat(2).st_mode)):
                stdio_files.append(os.fdopen(os.dup(2),'wb',buffering=0))
            else:stdio_files.append(tempfile.TemporaryFile())
            init=abi.lib.nvg_guest_stdio_init
            init.argtypes=[ctypes.c_int]*3;init.restype=ctypes.c_int
            require(init(*(f.fileno() for f in stdio_files))==0,'guest stdio setup refused')
            stdio_ready=True
            for i,name in enumerate(('stdin','stdout','stderr')):
                slot,_=abi.resolve_data(name,'libc.so.6','GLIBC_2.2.5',8)
                require(slot and ctypes.c_void_p.from_address(slot).value,'guest stdio slot missing')
                fileno=abi.lib.nvg_guest_fileno;fileno.argtypes=[ctypes.c_void_p];fileno.restype=ctypes.c_int
                require(fileno(ctypes.c_void_p.from_address(slot).value)==i,'guest standard descriptor mismatch')
        for entry in inventory['elf']['libraries']:
            p=(root/entry['path']).resolve(strict=True)
            require(p.is_relative_to(root),"path escapes root")
            m=Image(p,0)
            require(m.sha256==entry['sha256'],"hash mismatch: "+p.name)
            total+=m.span;require(total<=512*1024**2,"mapping budget exceeded")
            buf=mmap.mmap(-1,m.span,flags=mmap.MAP_PRIVATE|mmap.MAP_ANON,prot=mmap.PROT_READ|mmap.PROT_WRITE)
            mappings.append(buf);m.base=ctypes.addressof(ctypes.c_char.from_buffer(buf))
            m.module_id=len(images)+1;images.append(m)
        require(0<len(images)<=128,"invalid image count")
        for m,buf in zip(images,mappings):
            version_map=versions(m)
            # Capture symbol type and addend before the relocation pass.
            metadata={dst:(m.symbol(si),add) for dst,typ,si,add in m.relocations() if typ in (1,6,7,16,17)}
            plan=m.plan(images)
            bound=[];remaining=[];weak_null=[]
            for item in plan['pending']:
                dst=int(item['target'],16);sym,add=metadata[dst]
                name,bind,typ,vis,ndx,val,size,idx=sym
                provider,version=version_map.get(idx,(None,None))
                item.update(provider=provider,version=version,symbol_type=typ)
                address=None;backend='host_libc'
                if item['type'] in (1,6,7) and not ndx and bind==1 and typ in (0,2) and name in DIRECT and (provider,version)==("libc.so.6","GLIBC_2.2.5"):
                    fn=getattr(host,name,None)
                    if fn is not None:address=ctypes.cast(fn,ctypes.c_void_p).value
                if address is None and abi is not None and item['type'] in (1,6,7) and not ndx and bind in (1,2) and typ in (0,2):
                    address,backend=abi.resolve(name,provider,version,host,binding=bind)
                if address is None and abi is not None and item['type']==6 and not ndx and typ==1 and add==0:
                    address,backend=abi.resolve_data(name,provider,version,size,binding=bind)
                if address is None and (weak_null_allowed(name,bind,typ,ndx,provider,version,item['type'],add) or reviewed_morestack_zero(m,images,abi,worker_rw,name,bind,typ,ndx,provider,version,item['type'],add)):
                    struct.pack_into('<Q',m.image,dst,0)
                    weak_null.append(dict(symbol=name,target=item['target'],backend='elf_undefined_weak_zero'))
                    continue
                if address:
                    value=address+(add if item['type']==1 else 0)
                    require(0<=value<=MASK,"host relocation overflow")
                    struct.pack_into('<Q',m.image,dst,value)
                    bound.append(dict(symbol=name,provider=provider,version=version,target=item['target'],backend=backend))
                else:
                    item['category']='tls_runtime_or_scope' if item['type'] in (16,17) or name=='__tls_get_addr' else group(name,bind);remaining.append(item)
            buf[:]=m.image
            # Verify actual mapped memory; not merely the intermediate bytearray.
            for b in bound:
                dst=int(b['target'],16)
                require(buf[dst:dst+8]==m.image[dst:dst+8],"native mapping readback mismatch")
            for b in weak_null:
                require(struct.unpack_from('<Q',buf,int(b['target'],16))[0]==0,'weak null readback mismatch')
            for t in plan['tls_relocations']:
                require(struct.unpack_from('<Q',buf,int(t['target'],16))[0]==t['value'],"TLS relocation readback mismatch")
            for dst,typ,si,add in m.relocations():
                if typ==8:
                    require(struct.unpack_from('<Q',buf,dst)[0]==m.base+add,"native relative relocation mismatch")
            rows.append(dict(path=m.path.name,sha256=m.sha256,mapped_bytes=m.span,internal_relocations=plan['applied_simulated'],
                             host_bound=bound,weak_null=weak_null,pending=remaining,constructors=plan['constructors'],protection="RW_NO_EXEC",
                             tls=plan['tls'],tls_relocations=plan['tls_relocations'],
                             dynamic_library_name_hints=plan['dynamic_library_name_hints']))
        tls_report=None
        if tls_runtime is not None:
            from tls_support import TLSRuntime
            runtime=TLSRuntime(tls_runtime)
            for m,row in zip(images,rows):
                if not m.tls: continue
                t=m.tls; start=t['vaddr'];end=start+t['filesz']
                require(not any(int(p['target'],16)<end and int(p['target'],16)+8>start for p in row['pending']),
                        "unresolved TLS template relocation: "+m.path.name)
                runtime.register(m)
            runtime.freeze()
            checks=[runtime.verify(m) for m in images if m.tls]
            for m,buf,row in zip(images,mappings,rows):
                remaining=[]
                for p in row['pending']:
                    if (p['symbol']=='__tls_get_addr' and p['type'] in (6,7)
                        and not p['defined'] and p['binding']==1 and p['symbol_type'] in (0,2)
                        and (p['provider'],p['version'])==('ld-linux-x86-64.so.2','GLIBC_2.3')):
                        dst=int(p['target'],16)
                        struct.pack_into('<Q',buf,dst,runtime.address)
                        require(struct.unpack_from('<Q',buf,dst)[0]==runtime.address,"TLS binding readback")
                        row['host_bound'].append(dict(symbol=p['symbol'],provider=p['provider'],version=p['version'],target=p['target'],backend='nvg_tls_get_addr'))
                    else:remaining.append(p)
                row['pending']=remaining
            tls_report=dict(templates=checks,host_pointer_bindings_only=True,vendor_calls=0)
        from link_support import verify_registry
        link_report=verify_registry(abi,images,on_ready=(lambda: on_ready(abi,images,rows)) if on_ready is not None else None) if abi is not None else None
        pending=[p for row in rows for p in row['pending']]
        return dict(stage="NATIVE_RW_BINDINGS_ONLY",driver_execution=False,gpu_execution=False,constructors_executed=False,
                    images=rows,descriptor_profile='guest_worker_rw' if worker_rw else 'guest' if guest_fd else 'legacy_native',guest_stdio_preflight=stdio_ready,tls_runtime=tls_report,link_registry=link_report,abi_runtime=bool(abi),total_internal=sum(r['internal_relocations'] for r in rows),
                    total_host_bound=sum(len(r['host_bound']) for r in rows),total_weak_null=sum(len(r['weak_null']) for r in rows),total_pending=len(pending),
                    pending_categories=dict(Counter(x['category'] for x in pending)),
                    note="Actual process mappings and host pointers, readback verified. Mappings released before report; no vendor code executable. Host bindings are not yet runtime-tested in vendor code.")
    finally:
        try:
            if stdio_ready:
                require(abi.lib.nvg_guest_stdio_shutdown()==0,'guest stdio teardown refused')
                require(abi.lib.nvg_guest_empty()==1,'guest descriptor leak')
        finally:
            for f in stdio_files:f.close()
            for b in mappings:b.close()
def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('--driver-dir',type=Path,required=True);p.add_argument('--inventory',type=Path,required=True);p.add_argument('--tls-runtime',type=Path);p.add_argument('--abi-runtime',type=Path);p.add_argument('--extra-inventory',type=Path,action='append',default=[]);p.add_argument('--output',type=Path,default=Path('native-bind.json'));p.add_argument('--guest-fd',action='store_true',help='experimental unified guest descriptor profile, RW only');p.add_argument('--worker-rw',action='store_true',help='disposable CLI process; map RW only, include reviewed worker termination addresses');a=p.parse_args()
    try: result=native_bind(a.driver_dir.resolve(strict=True),combine_inventories(json.loads(a.inventory.read_text()),[json.loads(x.read_text()) for x in a.extra_inventory]),tls_runtime=a.tls_runtime,abi_runtime=a.abi_runtime,guest_fd=a.guest_fd,worker_rw=a.worker_rw)
    except (ValueError,OSError,KeyError,TypeError,struct.error) as e:result=dict(stage="REFUSED",error=str(e),driver_execution=False,gpu_execution=False)
    a.output.write_text(json.dumps(result,indent=2)+'\n')
    if result['stage']=="REFUSED":print("REFUSED:",result['error']);return 2
    print("NATIVE_RW_BINDINGS_ONLY: internal=%d host=%d pending=%d" %(result['total_internal'],result['total_host_bound'],result['total_pending']))
    print('ELF_REVIEWED_WEAK_NULL count=%d'%result['total_weak_null'])
    if a.worker_rw:print('WORKER_RW_BINDINGS_ONLY pending=%d (no execution)'%result['total_pending'])
    if a.guest_fd:
        # Exact outstanding relocation inventory, not a claim these are all required at runtime.
        from collections import Counter
        groups=Counter((row['path'],str(item.get('symbol','')),str(item.get('provider','')),str(item.get('version','')),str(item.get('category','')),str(item.get('type','')),str(item.get('binding','')),str(item.get('symbol_type',''))) for row in result['images'] for item in row['pending'])
        print('GUEST_ABI_PENDING_INVENTORY count=%d unique=%d'%(result['total_pending'],len(groups)))
        for (module,symbol,provider,version,category,kind,binding,symbol_type),count in sorted(groups.items()):
            print('ABI_PENDING module=%s symbol=%s provider=%s version=%s category=%s relocation=%s binding=%s symbol_type=%s count=%d'%(module,symbol,provider,version,category,kind,binding,symbol_type,count))
    return 0
if __name__=='__main__':raise SystemExit(main())
