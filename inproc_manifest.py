#!/usr/bin/env python3
"""Stage 145: build the in-process link manifest of the reviewed five-module closure: which
symbol binds to what. This tool runs the very same resolution rules
(elf_plan.Image.plan, native_bind.versions/weak rules, abi_support.ABI with the
guest+worker profile, link_support's registry and ABI providers) but records
every result symbolically (module+offset, nvg_* export name, host libc name,
stdio slot, TLS constant) instead of as addresses of this Python process.

native/inproc/nvg_loader.c executes the manifest inside an ordinary macOS
process (the Metal plugin's process). It re-parses every module, re-checks its
SHA-256, re-derives every relocation from the ELF tables and refuses any
relocation that is not described identically here. Nothing here executes
vendor code. No vendor bytes are written to the manifest, only offsets, names
and hashes.
"""
import argparse,hashlib,json,struct,sys
from driver_versions import resolve_driver_version
from collections import defaultdict
from pathlib import Path
from elf_plan import Image,require,combine_inventories
from elf_exec_preflight import HOST,page_permissions
from native_bind import versions,DIRECT,weak_null_allowed
import abi_support
from abi_support import BASE,DIRECT_ABI,GUEST_WRAPPED,WORKER_WRAPPED,WEAK_REVIEWED
from abi_support import OPTIONAL_WRAPPED,OPTIONAL_DATA,OPTIONAL_DIRECT,OPTIONAL_WEAK,OPTIONAL_RUNTIME_LOOKUP,OPTIONAL_WEAK_UNVERSIONED

VERSION=resolve_driver_version()
FORMAT=1
SHIFT=40
PROVIDERS=('libpthread.so.0','libc.so.6','libdl.so.2','libm.so.6','librt.so.1')
WRAPPED={**GUEST_WRAPPED,**WORKER_WRAPPED}

OPTIONAL_WEAK_NULL=set('_ITM_RU1 _ITM_RU8 _ITM_addUserCommitAction _ITM_memcpyRnWt _ITM_memcpyRtWn _ZGTtnam _ZGTtdlPv __cxa_pure_virtual'.split())
OPTIONAL_WEAK_NULL|={'strtof128','strfromf128','_ZN9__gnu_cxx21zoneinfo_dir_overrideEv'}   # libstdc++'s optional hooks
OPTIONAL_WEAK_NULL.add('acc_get_device_type')   # CUPTI's OpenACC hook: no OpenACC runtime here
OPTIONAL_WEAK_NULL.add('_ZTH16cufft_status_tls')   # cuFFT's TLS init hook, defined nowhere
# libnvrtc's weak references to its builtins library, which it dlopen()s and reads with dlsym: unbound (0) at load, as in glibc
OPTIONAL_WEAK_NULL|=set('__nvrtc_builtins__12_9_getBuiltinHeader __nvrtc_builtins__12_9_getArchBuiltins'.split())
def resolve_name(name,provider,version,binding,optional=False):
    """Symbolic twin of abi_support.ABI.resolve (guest_fd + isolated_worker).
    optional=True adds the Stage 146 tables used only by an optional module."""
    if optional and binding==2 and provider is None and version is None and name in OPTIONAL_WEAK_UNVERSIONED:
        return ('N',OPTIONAL_WEAK_UNVERSIONED[name])
    if binding!=1 and not (binding==2 and version==BASE and ((provider=='libpthread.so.0' and name in WEAK_REVIEWED) or (provider=='libc.so.6' and name=='__cxa_finalize'))) \
       and not (optional and binding==2 and provider in ('libpthread.so.0','libc.so.6') and name in OPTIONAL_WEAK):
        return None
    t=WRAPPED.get((provider,version,name))
    if t is None and optional:t=OPTIONAL_WRAPPED.get((provider,version,name))
    # glibc 2.34 moved libpthread, librt and libdl into libc.so.6 with the same symbol versions: a library linked
    # against it (the CUDA toolkit's) names libc.so.6 as the provider of the very functions bridged above.
    if t is None and optional and provider=='libc.so.6':
        for old in ('libpthread.so.0','librt.so.1','libdl.so.2'):
            t=WRAPPED.get((old,version,name)) or OPTIONAL_WRAPPED.get((old,version,name))
            if t is not None:break
    if t is not None:return ('N',t)
    if provider=='libc.so.6' and version==BASE and (name in DIRECT_ABI or (optional and name in OPTIONAL_DIRECT)):return ('H',name)
    # memcpy@GLIBC_2.14 is plain ISO memcpy (2.2.5's was overlap tolerant); the host's is the same contract
    if optional and binding==1 and (provider,version,name)==('libc.so.6','GLIBC_2.14','memcpy'):return ('H',name)
    return None

def resolve_data(name,provider,version,size,binding,optional=False):
    if optional and binding==1 and (provider,version,name) in OPTIONAL_DATA:return ('N',OPTIONAL_DATA[(provider,version,name)])
    if binding!=1 or provider!='libc.so.6' or version!=BASE or size not in (0,8) or name not in ('stdin','stdout','stderr'):
        return None
    return ('S',('stdin','stdout','stderr').index(name))

def module_lines(m,images,summary,sym_ref,optional=False):
    """Every manifest line of one module: M/P/L/X/R/C/E (shared by base and optional manifests)."""
    lines=[]
    init=m.tag(12,0)
    if init:m.check(init,1,1)
    # DT_INIT_ARRAY: optional modules only (Stage 149, the NGX probe's C++ constructors). Every slot must hold an
    # R_X86_64_RELATIVE relocation to code of the module itself; the loader runs DT_INIT, then the slots in order,
    # as glibc does. No DT_PREINIT_ARRAY, no slot left to another relocation kind.
    initarr=m.tag(25,0);initsz=m.tag(27,0)
    require(not initsz or optional,'init arrays require later review: '+m.path.name)
    require(not m.tag(32,0) and not m.tag(33,0),'preinit arrays: '+m.path.name)
    init_slots=[]
    if initsz:
        require(initsz%8==0 and 0<initsz//8<=65536 and initarr%8==0,'init array size/alignment: '+m.path.name)
        m.check(initarr,initsz)
        rel8={dst:add for dst,typ,si,add in m.relocations() if typ==8}
        rel8.update({dst:m.symbol(si)[5]+add for dst,typ,si,add in m.relocations() if typ==1 and si and m.symbol(si)[4]})
        other={dst for dst,typ,si,add in m.relocations() if typ not in (1,8)}
        for k in range(initsz//8):
            d=initarr+8*k
            require(d in rel8 and d not in other,'init array slot %d without a RELATIVE relocation: %s'%(k,m.path.name))
            m.check(rel8[d],1,1);init_slots.append(rel8[d])
    soname=m.string(m.tag(14)) if 14 in m.tags else m.path.name
    dyn=[struct.unpack_from('<IIQQQQQQ',m.phdr_bytes,i*56)[3] for i in range(m.phnum) if struct.unpack_from('<I',m.phdr_bytes,i*56)[0]==2]
    require(len(dyn)==1,'dynamic segment')
    t=m.tls or dict(vaddr=0,filesz=0,memsz=0,alignment=0)
    lines.append('M %d %s %s %s %d %d %d %d %d %d %d %d'%(m.module_id,m.path.name,soname,m.sha256,m.span,init,dyn[0],m.phnum,
                 t['vaddr'],t['filesz'],t['memsz'],t['alignment']))
    if init_slots:lines.append('Y %d %d %d'%(m.module_id,initarr,len(init_slots)))
    lines.append('P %d %s'%(m.module_id,m.phdr_bytes.hex()))
    for va,end,fl,off,fs in m.loads:lines.append('L %d %d %d %d %d %d'%(m.module_id,va,end-va,off,fs,fl))
    flags,conflicts,_,_,_,_=page_permissions(m)
    require(not conflicts,'W^X conflict '+m.path.name)
    regions=[]
    for p in range(0,m.span,4096):
        f=flags.get(p,0)
        prot=(1 if f&4 else 0)|(2 if f&2 else 0)|(4 if f&1 else 0)
        if regions and regions[-1][2]==prot:regions[-1][1]+=4096
        else:regions.append([p,4096,prot])
    for s,n,prot in regions:lines.append('X %d %d %d %d'%(m.module_id,s,n,prot))
    # Relocations: snapshot of every record, then the plan.
    version_map=versions(m)
    metadata={}
    relative=0;count=0
    for dst,typ,si,add in m.relocations():
        count+=1
        if typ==8:relative+=1;continue
        metadata[dst]=(typ,si,add)
    plan=m.plan(images)
    pending={int(p['target'],16):p for p in plan['pending']}
    tls_values={int(t['target'],16):t['value'] for t in plan['tls_relocations']}
    stats=defaultdict(int)
    for dst,(typ,si,add) in sorted(metadata.items()):
        name,bind,st,vis,ndx,val,size,vi=m.symbol(si)
        provider,version=version_map.get(vi,(None,None))
        # glibc's stack protector reads its guard from the thread control block at %fs:0x28. Darwin x86-64 gives
        # user code no FS base, so an optional module that imports __stack_chk_fail gets those reads served by
        # native/fs_guard.c (the loader registers its image); the library itself is not changed.
        if dst in tls_values:
            kind=('D' if typ==16 else 'O');ref=(tls_values[dst],0)
        elif dst not in pending:
            value=struct.unpack_from('<Q',m.image,dst)[0]
            mod,off=sym_ref(value);kind='I';ref=(mod,off)
        else:
            ref=None
            if typ in (1,6,7) and not ndx and bind==1 and st in (0,2) and name in DIRECT and (provider,version)==('libc.so.6',BASE):
                kind='H';ref=(name,)
            if ref is None and typ in (1,6,7) and not ndx and bind in (1,2) and st in (0,2):
                r=resolve_name(name,provider,version,bind,optional)
                if r:kind,ref=r[0],(r[1],)
            if ref is None and typ==6 and not ndx and st==1 and add==0:
                r=resolve_data(name,provider,version,size,bind,optional)
                if r:kind,ref=r[0],(r[1],)
            if ref is None and weak_null_allowed(name,bind,st,ndx,provider,version,typ,add):
                kind='Z';ref=(0,)
            # Optional module only: the weak hooks a statically linked libstdc++ leaves undefined (libitm's
            # transactional-memory entry points, __cxa_pure_virtual). glibc's ld.so binds them to 0 when no loaded
            # object defines them, and none does here (no libitm, no libstdc++.so in the namespace).
            if ref is None and optional and name in OPTIONAL_WEAK_NULL and bind==2 and st in (0,2) and not ndx \
               and provider is None and version is None and typ in (1,6,7) and add==0 \
               and not any(name in x.exports for x in images if x is not m):
                kind='Z';ref=(0,)
            if ref is None and m.path.name=='libnvidia-gpucomp.so.'+VERSION and name=='__morestack' and bind==2 and st==0 and not ndx \
               and provider is None and version is None and typ==6 and add==0 and not any(name in x.exports for x in images) \
               and not any(n==name for _,_,n in WRAPPED):
                kind='Z';ref=(0,)
            if ref is None and name=='__tls_get_addr' and typ in (6,7) and not ndx and bind==1 and st in (0,2) \
               and (provider,version)==('ld-linux-x86-64.so.2','GLIBC_2.3'):
                kind='T';ref=(0,)
            # Optional module only: a defined, global, default-visibility symbol the module references through
            # its own GOT/data (NVML's nvmlDeviceGetGpuOperationMode...). ELF lets an earlier module of the
            # global scope interpose it; here none can: no other module of the namespace exports the name and
            # no bridge provides it, so the reference binds to the module's own definition.
            if ref is None and optional and si and ndx and ndx<0xff00 and bind==1 and vis==0 and st in (1,2) and typ in (1,6,7) \
               and m.contains(val,1) and (typ==1 or add==0) \
               and not any(name in x.exports for x in images if x is not m and x.path.name not in OPTIONAL_NEEDS.get(m.path.name,[])) \
               and not any(n==name for _,_,n in WRAPPED) and not any(n==name for _,_,n in OPTIONAL_WRAPPED):
                kind='I';ref=(m.module_id,val+(add if typ==1 else 0))
            # ...and their own exported thread-local variables (libstdc++: std::__once_callable)
            if ref is None and optional and m.module_id>=51 and si and ndx and ndx<0xff00 and st==6 and typ in (16,17):
                kind,ref=('D',(m.module_id,0)) if typ==16 else ('O',(val+add,0))
            # The toolkit's C++ libraries (ids 51 and up): a definition of the module's own that the rule above leaves
            # out (weak or STB_GNU_UNIQUE vague linkage, or a name an earlier module also has) binds to itself, which is
            # where the search order of a dlopen()ed library looks first after the global scope; bridged names above win.
            if ref is None and optional and m.module_id>=51 and si and ndx and ndx<0xff00 and bind in (1,2,10) and st in (0,1,2) \
               and typ in (1,6,7) and m.contains(val,1) and (typ==1 or add==0):
                kind='I';ref=(m.module_id,val+(add if typ==1 else 0))
            # Optional module that needs another optional module (OPTIONAL_NEEDS): an import versioned by that
            # module (provider = its file name) binds to its default-version definition, as ld.so binds it.
            if ref is None and optional and not ndx and bind in (1,2) and st in (0,1,2,6) and typ in (1,6,7,16,17) and (typ in (1,17) or add==0):
                for x in images:
                    if x is m or provider not in (x.path.name,None) or x.path.name not in OPTIONAL_NEEDS.get(m.path.name,[]):continue
                    if st==6 and typ in (16,17):   # the dependency's thread-local variable: its module id, or its offset there
                        val2=x.tls_definition(name)
                        if val2 is not None:kind,ref=('D',(x.module_id,0)) if typ==16 else ('O',(val2+add,0))
                        continue
                    found=x.default_exports.get(name) or x.exports.get(name) or []
                    if len(found)==1 and st!=6 and typ in (1,6,7):
                        kind='I';ref=(x.module_id,found[0][0]+(add if typ==1 else 0))
            require(ref is not None,'unresolved import %s %s %s in %s'%(name,provider,version,m.path.name))
        stats[kind]+=1
        symname=name if si else '-'
        if kind=='I':arg='%d %d'%ref
        elif kind in ('N','H'):arg=ref[0]
        else:arg=str(ref[0])
        lines.append('R %d %d %d %d %s %s %s'%(m.module_id,dst,typ,add,symname,kind,arg))
    lines.append('C %d %d %d'%(m.module_id,count,relative))
    # Link registry (link_support.verify_registry).
    records={}
    for i in range(1,m.nsym):
        name,bind,st,vis,ndx,val,size,vi=m.symbol(i)
        # Optional module: a definition under one of the module's own version nodes that is its default version
        # (versym hidden bit clear, "name@@VERSION") is what glibc's dlsym(handle, name) returns, so it is exported
        # by plain name too (the CUDA toolkit versions every entry point as libcudart.so.12, libnvrtc.so.12...).
        default_version=optional and vi>1 and m.versym and not struct.unpack_from('<H',m.image,m.versym+i*2)[0]&0x8000
        if ndx and ndx<0xff00 and bind==1 and st in (0,1,2) and vis in (0,3) and (vi<=1 or default_version):
            records.setdefault((name,val),[]).append(m.symtab+i*24)
    exports=0
    listed=dict(m.exports)
    if optional:
        for name,entries in m.default_exports.items():listed.setdefault(name,entries)
    for name,entries in sorted(listed.items()):
        if len(entries)!=1 or entries[0][1]!=1:continue
        v=entries[0][0]
        matches=records.get((name,v),[])
        require(len(matches)==1,'ELF symbol metadata '+name)
        lines.append('E %d %s %d %d %d'%(m.module_id,name,v,m.export_sizes[(name,v)],matches[0]));exports+=1
    summary['modules'].append(dict(id=m.module_id,name=m.path.name,soname=soname,sha256=m.sha256,span=m.span,init=hex(init),
                                   relocations=count,relative=relative,symbolic=dict(stats),exports=exports,tls=bool(m.tls)))
    for k,v in stats.items():summary['totals'][k]+=v
    return lines

def build(root,inventory,order):
    rows={}
    for row in inventory['elf']['libraries']:rows[Path(row['path']).name]=row
    images=[]
    for i,name in enumerate(order):
        row=rows[name]
        p=(root/row['path']).resolve(strict=True)
        require(p.is_relative_to(root),'path escapes root')
        m=Image(p,(i+1)<<SHIFT)
        require(m.sha256==row['sha256'],'hash mismatch '+name)
        require(m.span<(1<<SHIFT),'module too large for symbolic base')
        m.module_id=i+1;images.append(m)
    lines=['NVGM %d %s %d'%(FORMAT,VERSION,len(images))]
    summary=dict(format=FORMAT,driver=VERSION,modules=[],totals=defaultdict(int))
    def sym_ref(value):
        mod=value>>SHIFT;off=value&((1<<SHIFT)-1)
        require(1<=mod<=len(images) and off<images[mod-1].span,'symbolic value outside modules')
        return mod,off
    for m in images:lines+=module_lines(m,images,summary,sym_ref)
    # ABI providers (link_support.register_abi_providers), symbolic.
    entries=defaultdict(dict)
    for provider,version,name in sorted(WRAPPED):
        if provider not in PROVIDERS:continue
        r=resolve_name(name,provider,version,1)
        require(r,'ABI dynamic address missing: '+name)
        entries[(provider,name)][version]=r
    for name in sorted(DIRECT|DIRECT_ABI):
        r=resolve_name(name,'libc.so.6',BASE,1) or (('H',name) if name in DIRECT else None)
        if r:entries[('libc.so.6',name)][BASE]=r
    for name in ('stdin','stdout','stderr'):
        entries[('libc.so.6',name)][BASE]=('S',('stdin','stdout','stderr').index(name))
    used={m.module_id for m in images}
    slots=[i for i in range(1,129) if i not in used]
    for provider,slot in zip(PROVIDERS,slots):
        lines.append('Q %d %s'%(slot,provider))
        for (pr,name),vers in sorted(entries.items()):
            if pr!=provider:continue
            for version,(kind,target) in sorted(vers.items()):
                lines.append('A %d %s %s %s %s'%(slot,name,version,kind,target))
            if len(set(vers.values()))==1:
                kind,target=next(iter(vers.values()))
                lines.append('A %d %s - %s %s'%(slot,name,kind,target))
    egl=next(m for m in images if m.path.name=='libEGL_nvidia.so.'+VERSION)
    def export(name):
        e=egl.exports.get(name,[])
        require(len(e)==1 and e[0][1]==1,'ICD export absent: '+name)
        egl.check(e[0][0],1,1);return e[0][0]
    lines.append('ICD %d %d %d'%(egl.module_id,export('vk_icdGetInstanceProcAddr'),export('vk_icdNegotiateLoaderICDInterfaceVersion')))
    body='\n'.join(lines)+'\n'
    digest=hashlib.sha256(body.encode()).hexdigest()
    summary['totals']=dict(summary['totals']);summary['manifest_sha256']=digest;summary['order']=order
    return body+'END %s\n'%digest,summary

# Reviewed optional modules and their fixed ids, above the base modules (1..5) and their ABI
# provider slots (6..10). Ids are stable: they are the modules' TLS ids as well.
OPTIONAL_ALLOWED={'libcuda.so.'+VERSION:32,'libnvidia-rtcore.so.'+VERSION:33,'libnvoptix.so.'+VERSION:42,'libnvidia-ptxjitcompiler.so.'+VERSION:34,
                  'libnvidia-ngx.so.'+VERSION:35,'libnvidia-ngx-dlss.so.310.9.16':36,
                  # Stage 149 test probe (native/ngx, cloud build: DLSS SDK 310.9.16 libnvsdk_ngx.a + static libstdc++),
                  # copied into the driver root only for NGX rounds; id 37 is our own NVML.
                  'libnvg_ngx_probe.so':38,
                  # Stage 149: DLSS SDK 310.9.16 snippets for Ray Reconstruction (dlssd) and Frame Generation (dlssg),
                  # and the driver's own builtin Ray Reconstruction snippet.
                  'libnvidia-ngx-dlssd.so.310.9.16':39,'libnvidia-ngx-dlssg.so.310.9.16':40,
                  'libnvidia-ngx-builtin-dlssd.so.310.9.0':41,
                  # CUDA toolkit 12.9 (NVIDIA's redistributable runtime libraries, shipped apart from the driver; copied
                  # into the driver root): the CUDA runtime that compiled CUDA programs link.
                  'libcudart.so.12':43,
                  # NVRTC: CUDA C++ compiled to PTX at run time; it dlopen()s its builtins library (headers as data)
                  'libnvrtc.so.12':44,'libnvrtc-builtins.so.12.9':45,
                  # cuBLAS and the library it is built on (DT_NEEDED: OPTIONAL_NEEDS)
                  'libcublas.so.12':46,'libcublasLt.so.12':47,
                  # NVIDIA's NVML (built with the stack protector: native/fs_guard.c). When present it serves
                  # libnvidia-ml.so.1 instead of our own NVML (id 37).
                  'libnvidia-ml.so.'+VERSION:48,
                  # CUDA build tools' libraries (fat binaries and the device linker): what a CUDA compiler driver
                  # needs to turn PTX into the image a program registers with the runtime.
                  'libnvfatbin.so.12':49,'libnvJitLink.so.12':50,
                  # The rest of the CUDA toolkit's libraries (FFT, random numbers, sparse and dense solvers, images, JPEG).
                  'libcufft.so.11':51,'libcufftw.so.11':52,'libcurand.so.10':53,'libcusparse.so.12':54,
                  'libcusolver.so.11':55,'libcusolverMg.so.11':56,
                  'libnppc.so.12':57,'libnppial.so.12':58,'libnppicc.so.12':59,'libnppidei.so.12':60,'libnppif.so.12':61,
                  'libnppig.so.12':62,'libnppim.so.12':63,'libnppist.so.12':64,'libnppisu.so.12':65,'libnppitc.so.12':66,
                  'libnpps.so.12':67,'libnvjpeg.so.12':68,
                  # cuDNN 9 and its engines
                  'libcudnn.so.9':69,'libcudnn_graph.so.9':70,'libcudnn_ops.so.9':71,'libcudnn_cnn.so.9':72,
                  'libcudnn_adv.so.9':73,'libcudnn_ext.so.9':74,'libcudnn_engines_precompiled.so.9':75,
                  'libcudnn_engines_runtime_compiled.so.9':76,'libcudnn_engines_tensor_ir.so.9':77,'libcudnn_heuristic.so.9':78,
                  # Not NVIDIA's: the C++ runtime, libgcc's helpers and zlib those libraries are linked against
                  # (conda-forge builds, fetched by tools/cuda-toolkit.sh like the rest).
                  'libstdc++.so.6':79,'libgcc_s.so.1':80,'libz.so.1':81,
                  # CUPTI: CUDA activity and callback tracing for profilers (not its hardware-metrics libraries, nvperf).
                  # One of the two releases tools/cuda-toolkit.sh fetches: 13.0.85, or 12.9.79 (NVG_TOOLKIT_CUPTI=12)
                  'libcupti.so.12':82,'libcupti.so.13':82,
                  # The driver's implicit Vulkan layer VK_LAYER_NV_present (Smooth Motion); it needs CUDA (OPTIONAL_NEEDS)
                  'libnvidia-present.so.'+VERSION:83,
                  # The driver's video APIs (NVDEC, NVENC, Optical Flow) and OpenCL: NVIDIA's ICD and its own ICD loader
                  'libnvcuvid.so.'+VERSION:89,'libnvidia-encode.so.'+VERSION:90,'libnvidia-opticalflow.so.'+VERSION:91,
                  'libnvidia-opencl.so.'+VERSION:92,'libOpenCL.so.1.0.0':93,
                  # NVAPI: voltage and V/F reads for NVMetrics (read probe tools/nvapi)
                  'libnvidia-api.so.1':84,
                  # NVIDIA's NVVM compiler: the OpenCL ICD dlopen()s it to build a program (clBuildProgram: -11 without it)
                  'libnvidia-nvvm.so.'+VERSION:94}
# An optional module whose DT_NEEDED names another optional module: its imports bind to that module's exports, as
# ld.so binds them. The manifest records the dependency with its SHA-256 (line N) and the loader maps it first.
OPTIONAL_NEEDS={'libnvidia-present.so.'+VERSION:['libcuda.so.'+VERSION],
                'libnvidia-encode.so.'+VERSION:['libnvcuvid.so.'+VERSION],
                'libnvidia-opticalflow.so.'+VERSION:['libnvcuvid.so.'+VERSION],
                'libcublas.so.12':['libcublasLt.so.12'],
                'libcufftw.so.11':['libcufft.so.11'],
                'libcusparse.so.12':['libnvJitLink.so.12'],
                'libcusolver.so.11':['libnvJitLink.so.12','libcusparse.so.12','libcublas.so.12','libcublasLt.so.12'],
                'libcusolverMg.so.11':['libnvJitLink.so.12','libcublas.so.12','libcublasLt.so.12','libstdc++.so.6'],
                **{'libnpp%s.so.12'%n:['libnppc.so.12'] for n in 'ial icc idei if ig im ist isu itc s'.split()},
                'libstdc++.so.6':['libgcc_s.so.1'],
                'libnvidia-api.so.1':['libstdc++.so.6'],
                **{'libcudnn%s.so.9'%n:['libstdc++.so.6']+d for n,d in {
                    '':[],'_graph':['libz.so.1'],'_ext':['libz.so.1'],
                    '_ops':['libcudnn_graph.so.9','libz.so.1'],
                    '_cnn':['libcudnn_ops.so.9','libcudnn_graph.so.9','libz.so.1'],
                    '_adv':['libcudnn_ops.so.9','libcudnn_graph.so.9','libz.so.1'],
                    '_engines_precompiled':['libcudnn_graph.so.9','libz.so.1'],
                    '_engines_runtime_compiled':['libcudnn_graph.so.9','libz.so.1'],
                    '_engines_tensor_ir':['libcudnn_graph.so.9','libz.so.1'],
                    '_heuristic':['libcudnn_graph.so.9','libz.so.1']}.items()}}

def build_optional(root,base_manifest,name):
    """Stage 146: manifest of one optional module, loaded only when the vendor closure dlopen()s it.
    It is bound to the exact base manifest (its SHA-256 is in the header) and reuses the base
    modules' symbolic bases, so a relocation into the base closure resolves to the same module.
    Same rules as the base, plus OPTIONAL_WRAPPED/OPTIONAL_DATA/OPTIONAL_DIRECT for its own imports."""
    require(name in OPTIONAL_ALLOWED,'optional module not reviewed: '+name)
    text=Path(base_manifest).read_text()
    body,_,end=text.rpartition('END ')
    digest=hashlib.sha256(body.encode()).hexdigest()
    require(end.strip()==digest,'base manifest digest')
    base=[l.split() for l in body.splitlines() if l.startswith('M ')]
    images=[]
    for row in base:
        mid=int(row[1]);m=Image((root/row[2]).resolve(strict=True),mid<<SHIFT)
        require(m.sha256==row[4],'base module changed: '+row[2])
        m.module_id=mid;images.append(m)
    path=(root/name).resolve(strict=True);require(path.is_relative_to(root),'path escapes root')
    oid=OPTIONAL_ALLOWED[name]
    opt=Image(path,oid<<SHIFT);opt.module_id=oid
    # dynamic TLS only (DTPMOD64/DTPOFF64 through __tls_get_addr): the template is registered late
    require(opt.span<(1<<SHIFT),'module too large for symbolic base')
    needs=[]
    for dep in OPTIONAL_NEEDS.get(name,[]):
        dp=(root/dep).resolve(strict=True);require(dp.is_relative_to(root),'path escapes root')
        d=Image(dp,OPTIONAL_ALLOWED[dep]<<SHIFT);d.module_id=OPTIONAL_ALLOWED[dep]
        require(d.span<(1<<SHIFT),'module too large for symbolic base')
        images.append(d);needs.append(d)
    ids={m.module_id:m for m in images+[opt]}
    def sym_ref(value):
        mod=value>>SHIFT;off=value&((1<<SHIFT)-1)
        require(mod in ids and off<ids[mod].span,'symbolic value outside modules')
        return mod,off
    summary=dict(format=FORMAT,driver=VERSION,base_manifest_sha256=digest,modules=[],totals=defaultdict(int))
    lines=['NVGO %d %s %s %d'%(FORMAT,VERSION,digest,oid)]+module_lines(opt,images+[opt],summary,sym_ref,optional=True)
    lines+=['N %d %d %s'%(oid,d.module_id,d.sha256) for d in needs]
    # run-time dlvsym names (abi_support.OPTIONAL_RUNTIME_LOOKUP): each must appear in the image with its version
    raw=path.read_bytes()
    for provider,version,sym in OPTIONAL_RUNTIME_LOOKUP.get(name.split('.so')[0],[]):
        require(b'\0'+sym.encode()+b'\0' in raw and b'\0'+version.encode()+b'\0' in raw,'runtime lookup not in image: '+sym)
        target=OPTIONAL_WRAPPED.get((provider,version,sym));require(target,'runtime lookup without bridge: '+sym)
        lines.append('V %d %s %s N %s'%(oid,sym,version,target))
    summary['runtime_lookups']=len(OPTIONAL_RUNTIME_LOOKUP.get(name.split('.so')[0],[]))
    out='\n'.join(lines)+'\n'
    sha=hashlib.sha256(out.encode()).hexdigest()
    summary['totals']=dict(summary['totals']);summary['manifest_sha256']=sha
    return out+'END %s\n'%sha,summary

# The base closure in constructor order: libEGL_nvidia and its DT_NEEDED, then eglcore (and gpucomp) and glvkspirv,
# which the driver dlopen()s.
GLSI='libnvidia-glsi.so.'+VERSION
EGL='libEGL_nvidia.so.'+VERSION
CORE='libnvidia-eglcore.so.'+VERSION
COMP='libnvidia-gpucomp.so.'+VERSION
SPIRV='libnvidia-glvkspirv.so.'+VERSION
def closure(images,target):
    by={m.path.name:m for m in images}
    order=[];active=set();done=set()
    def visit(name):
        require(name in by,'missing module '+name)
        if name in done:return
        require(name not in active,'dependency cycle '+name)
        active.add(name)
        for dep in by[name].needed:
            if dep not in HOST:visit(dep)
        active.remove(name);done.add(name);order.append(name)
    visit(target)
    return order
def execution_order(images):
    order=closure(images,EGL)
    for target in (CORE,SPIRV):
        for name in closure(images,target):
            if name not in order:order.append(name)
    require(set(order)=={GLSI,EGL,CORE,COMP,SPIRV},'unexpected full closure: '+str(order))
    return order
def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('--driver-dir',default='vendor-local/'+VERSION)
    p.add_argument('--inventory',default='icd-report.json')
    p.add_argument('--extra-inventory',action='append',default=None)
    p.add_argument('--output',default=None)
    p.add_argument('--optional',help='build the optional manifest of this module instead (Stage 146)')
    p.add_argument('--base-manifest',default='build/nvg-closure-%s.manifest'%VERSION)
    a=p.parse_args()
    if a.optional:
        try:
            body,summary=build_optional(Path(a.driver_dir).resolve(strict=True),a.base_manifest,a.optional)
        except (ValueError,OSError,KeyError,struct.error) as exc:
            print('INPROC_OPTIONAL_MANIFEST REFUSED',exc);return 2
        out=Path(a.output or 'build/nvg-optional-%s.manifest'%a.optional.split('.so')[0]);out.parent.mkdir(parents=True,exist_ok=True)
        out.write_text(body);Path(str(out)+'.json').write_text(json.dumps(summary,indent=2)+'\n')
        print('INPROC_OPTIONAL_MANIFEST PASS module=%s sha256=%s base=%s totals=%s'%(a.optional,summary['manifest_sha256'],summary['base_manifest_sha256'][:16],json.dumps(summary['totals'],sort_keys=True)))
        return 0
    if a.output is None:a.output='build/nvg-closure-%s.manifest'%VERSION
    if a.extra_inventory is None:a.extra_inventory=['eglcore-report.json','glvkspirv-report.json']
    root=Path(a.driver_dir).resolve(strict=True)
    inv=combine_inventories(json.loads(Path(a.inventory).read_text()),[json.loads(Path(x).read_text()) for x in a.extra_inventory])
    images=[]
    for row in inv['elf']['libraries']:
        path=(root/row['path']).resolve(strict=True)
        images.append(Image(path,0))
    order=execution_order(images)
    try:
        body,summary=build(root,inv,order)
    except (ValueError,OSError,KeyError,struct.error) as exc:
        print('INPROC_MANIFEST REFUSED',exc);return 2
    out=Path(a.output);out.parent.mkdir(parents=True,exist_ok=True)
    out.write_text(body)
    Path(str(out)+'.json').write_text(json.dumps(summary,indent=2)+'\n')
    print('INPROC_MANIFEST PASS modules=%d sha256=%s totals=%s'%(len(summary['modules']),summary['manifest_sha256'],json.dumps(summary['totals'],sort_keys=True)))
    return 0
if __name__=='__main__':raise SystemExit(main())
