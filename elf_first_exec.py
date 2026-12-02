#!/usr/bin/env python3
"""Experimental disposable ELF worker, no RM backend. Fixed entrypoints only.
The default binder stays RW-only. Do not run as root or in a host application."""
import argparse,ctypes as C,json,mmap,os,platform,resource,subprocess,sys
from pathlib import Path
from elf_plan import Image,require,combine_inventories,PAGE
from elf_exec_preflight import HOST,page_permissions
from native_bind import native_bind
VERSION='620.70.06'
GLSI='libnvidia-glsi.so.'+VERSION
EGL='libEGL_nvidia.so.'+VERSION
MODES=('glsi-init','egl-init','egl-negotiate')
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
def protections(m):
    flags,conflicts,_,_,_,_=page_permissions(m)
    require(not conflicts,'W^X conflict '+m.path.name)
    require(m.span%PAGE==0,'unaligned image')
    require(all(0<=p<m.span and p%PAGE==0 and f&3!=3 for p,f in flags.items()),'invalid page permissions')
    result=[]
    for p in range(0,m.span,PAGE):
        f=flags.get(p,0)
        native=(mmap.PROT_READ if f&4 else 0)|(mmap.PROT_WRITE if f&2 else 0)|(mmap.PROT_EXEC if f&1 else 0)
        if result and result[-1][2]==native:
            start,n,prot=result[-1];result[-1]=(start,n+PAGE,prot)
        else:result.append((p,PAGE,native))
    return result
def emit(event,**data):
    print('NVG_EXEC '+json.dumps(dict(event=event,**data),sort_keys=True),flush=True)
def run_child(args):
    require(sys.platform=='darwin' and platform.machine()=='x86_64','Intel macOS worker only')
    require(os.getuid()!=0 and os.geteuid()!=0,'refuse privileged worker')
    require(mmap.PAGESIZE==PAGE,'unsupported host page size')
    resource.setrlimit(resource.RLIMIT_CORE,(0,0))
    root=Path(args.driver_dir).resolve(strict=True)
    inv=combine_inventories(json.loads(Path(args.inventory).read_text()),[json.loads(Path(x).read_text()) for x in args.extra_inventory])
    images=[];rows={}
    for row in inv['elf']['libraries']:
        path=(root/row['path']).resolve(strict=True)
        require(path.is_relative_to(root),'path escapes root')
        m=Image(path,0);require(m.sha256==row['sha256'],'hash mismatch '+path.name)
        require(m.path.name not in rows,'duplicate basename')
        images.append(m);rows[m.path.name]=row
    target=GLSI if args.mode=='glsi-init' else EGL
    order=closure(images,target)
    # Only fully resolved known initial test modules. No implicit dlopen of
    # GPUCOMP/EGLCORE, no lazy unresolved stubs, no arbitrary export names.
    require(set(order)<={GLSI,EGL},'closure exceeds first-stage allowlist: '+str(order))
    chosen=dict(inv);chosen['elf']=dict(inv['elf'],libraries=[rows[x] for x in order])
    emit('closure',mode=args.mode,modules=order)
    def execute(abi,mapped,bindings):
        require([m.path.name for m in mapped]==order,'mapped order mismatch')
        require(all(not r['pending'] for r in bindings),'unresolved closure imports: '+str([(r['path'],len(r['pending'])) for r in bindings]))
        jobs=[]
        for m in mapped:
            # First run supports DT_INIT only. Refuse unknown init-array ABI.
            require(not m.tag(27,0),'init arrays require later review')
            init=m.tag(12,0)
            if init:m.check(init,1,1);jobs.append((m,m.base+init))
        negotiation=None
        if args.mode=='egl-negotiate':
            m=mapped[-1];entries=m.exports.get('vk_icdNegotiateLoaderICDInterfaceVersion',[])
            require(len(entries)==1 and entries[0][1]==1,'ICD negotiation export absent')
            v=entries[0][0];m.check(v,1,1);negotiation=m.base+v
        # Prepare all protections before changing any mapping.
        plans=[(m,protections(m)) for m in mapped]
        protect=C.CDLL(None,use_errno=True).mprotect
        protect.argtypes=[C.c_void_p,C.c_size_t,C.c_int];protect.restype=C.c_int
        for m,regions in plans:
            for start,size,prot in regions:
                require(protect(m.base+start,size,prot)==0,'mprotect '+m.path.name+': '+str(C.get_errno()))
            emit('protected',module=m.path.name,regions=len(regions),wx=False)
        # glibc shared-object DT_INIT is invoked with argc/argv/envp.
        # Fixed minimal argv/envp: no inherited sensitive environment strings.
        argv=(C.c_char_p*2)(b'xnu-nvg-first-exec',None)
        env=(C.c_char_p*1)(None)
        initfn=C.CFUNCTYPE(None,C.c_int,C.POINTER(C.c_char_p),C.POINTER(C.c_char_p))
        completed=[]
        for m,address in jobs:
            emit('init_enter',module=m.path.name,offset=hex(address-m.base))
            initfn(address)(1,argv,env)
            completed.append(m.path.name)
            emit('init_return',module=m.path.name)
        version=None
        if negotiation is not None:
            v=C.c_uint32(5)
            emit('negotiate_enter',requested=v.value)
            rc=C.CFUNCTYPE(C.c_int32,C.POINTER(C.c_uint32))(negotiation)(C.byref(v))
            emit('negotiate_return',vk_result=rc,version=v.value)
            if rc!=0 or not 1<=v.value<=5:
                emit('result',status='NEGOTIATION_REFUSED',constructors_returned=completed,driver_execution=bool(completed),gpu_execution=False)
                os._exit(2)
            version=v.value
        # No dlclose/reset/unmap/destructor guesses after proprietary code.
        # Process exit reclaims mappings and any worker-owned resources.
        emit('result',status='PASS',constructors_returned=completed,driver_execution=bool(completed or negotiation is not None),gpu_execution=False,icd_version=version)
        os._exit(0)
    native_bind(root,chosen,tls_runtime=Path(args.tls_runtime),abi_runtime=Path(args.abi_runtime),guest_fd=True,worker_rw=True,on_ready=execute)
    raise ValueError('execution callback unexpectedly returned')
def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('--driver-dir',default='vendor-local/'+VERSION)
    p.add_argument('--inventory',default='icd-report.json')
    p.add_argument('--extra-inventory',action='append',default=None)
    p.add_argument('--tls-runtime',default='build/libnvg_tls.dylib')
    p.add_argument('--abi-runtime',default='build/libnvg_abi.dylib')
    p.add_argument('--output',default='elf-first-exec.json')
    p.add_argument('--mode',choices=MODES)
    p.add_argument('--child',action='store_true')
    a=p.parse_args()
    if a.extra_inventory is None:a.extra_inventory=['eglcore-report.json']
    if a.child:
        try:
            require(a.mode is not None,'child requires mode')
            run_child(a)
        except (ValueError,OSError,KeyError,TypeError) as exc:
            emit('refused',reason=str(exc));return 2
    require(sys.platform=='darwin' and os.getuid()!=0 and os.geteuid()!=0,'non-root macOS only')
    report=[]
    for mode in ([a.mode] if a.mode else MODES):
        cmd=[sys.executable,str(Path(__file__).resolve()),'--child','--mode',mode,'--driver-dir',a.driver_dir,'--inventory',a.inventory,'--tls-runtime',a.tls_runtime,'--abi-runtime',a.abi_runtime]
        for extra in a.extra_inventory:cmd+=['--extra-inventory',extra]
        try:
            proc=subprocess.run(cmd,stdout=subprocess.PIPE,stderr=subprocess.STDOUT,text=True,errors='replace',timeout=90)
            output=proc.stdout;rc=proc.returncode
        except subprocess.TimeoutExpired as exc:
            output=exc.stdout or b''
            if isinstance(output,bytes):output=output.decode('utf-8','replace')
            rc=None
        print(output,end='' if output.endswith('\n') else '\n',flush=True)
        events=[]
        for line in output.splitlines():
            if line.startswith('NVG_EXEC '):
                try:events.append(json.loads(line[9:]))
                except ValueError:pass
        success=rc==0 and any(e.get('event')=='result' and e.get('status')=='PASS' and e.get('driver_execution') for e in events)
        print('ELF_FIRST_EXEC %s mode=%s returncode=%s'%('PASS' if success else 'NOT_PASS',mode,rc),flush=True)
        report.append(dict(mode=mode,returncode=rc,passed=success,events=events,output=output))
        Path(a.output).write_text(json.dumps(dict(stage='ELF_FIRST_EXEC',runs=report),indent=2)+'\n')
    return 0 if all(x['passed'] for x in report) else 2
if __name__=='__main__':raise SystemExit(main())
