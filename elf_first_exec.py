#!/usr/bin/env python3
"""Experimental disposable ELF worker, no RM backend. Fixed entrypoints only.
The default binder stays RW-only. Do not run as root or in a host application."""
import argparse,ctypes as C,json,mmap,os,platform,resource,subprocess,sys,struct,re
from pathlib import Path
from elf_plan import Image,require,combine_inventories,PAGE
from elf_exec_preflight import HOST,page_permissions
from native_bind import native_bind
from pending_diagnostic import CORE,COMP,install_guards
import os as _os
from driver_versions import DEFAULT_VERSION as _DV
VERSION=_os.environ.get('NVG_DRIVER_VERSION') or _DV   # the pinned release being built
GLSI='libnvidia-glsi.so.'+VERSION
EGL='libEGL_nvidia.so.'+VERSION
MODES=('glsi-init','egl-init','egl-negotiate','egl-gipa','egl-enumerate-version')
PROBE_MODE='egl-instance'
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
def execution_order(images,mode,full=False,with_spirv=False):
    require(not with_spirv or (full and mode==PROBE_MODE),'SPIR-V closure requires strict instance mode')
    target=GLSI if mode=='glsi-init' else EGL
    order=closure(images,target)
    if full:
        require(mode in (*MODES[2:],PROBE_MODE),'full closure is ICD-only')
        # EGLCORE is a reviewed extra root from the observed dlopen.
        for name in closure(images,CORE):
            if name not in order:order.append(name)
        expected={GLSI,EGL,CORE,COMP}
        if with_spirv:
            for name in closure(images,SPIRV):
                if name not in order:order.append(name)
            expected.add(SPIRV)
        require(set(order)==expected,'unexpected full closure: '+str(order))
    else:
        require(set(order)<={GLSI,EGL},'closure exceeds first-stage allowlist: '+str(order))
    return order
def strict_bindings(bindings):
    counts=[(r['path'],len(r['pending'])) for r in bindings]
    require(all(n==0 for _,n in counts),'unresolved closure imports: '+str(counts))
    return dict(host=sum(len(r['host_bound']) for r in bindings),
                weak=sum(len(r['weak_null']) for r in bindings),pending=0,
                guard_targets=0)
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
class VkApplicationInfo(C.Structure):
    _fields_=[('sType',C.c_uint32),('pNext',C.c_void_p),('pApplicationName',C.c_char_p),
              ('applicationVersion',C.c_uint32),('pEngineName',C.c_char_p),
              ('engineVersion',C.c_uint32),('apiVersion',C.c_uint32)]
class VkInstanceCreateInfo(C.Structure):
    _fields_=[('sType',C.c_uint32),('pNext',C.c_void_p),('flags',C.c_uint32),
              ('pApplicationInfo',C.POINTER(VkApplicationInfo)),('enabledLayerCount',C.c_uint32),
              ('ppEnabledLayerNames',C.c_void_p),('enabledExtensionCount',C.c_uint32),
              ('ppEnabledExtensionNames',C.c_void_p)]
# Vulkan 1.0 LP64 ABI: all optional extensions/features disabled.
U=C.c_uint32
Q=C.c_uint64
P=C.c_void_p
I=C.c_int32
class VkQueueFamilyProperties(C.Structure):
    _fields_=[('queueFlags',U),('queueCount',U),('timestampValidBits',U),('minImageTransferGranularity',U*3)]
class VkMemoryType(C.Structure):
    _fields_=[('propertyFlags',U),('heapIndex',U)]
class VkMemoryHeap(C.Structure):
    _fields_=[('size',Q),('flags',U)]
class VkPhysicalDeviceMemoryProperties(C.Structure):
    _fields_=[('memoryTypeCount',U),('memoryTypes',VkMemoryType*32),('memoryHeapCount',U),('memoryHeaps',VkMemoryHeap*16)]
class VkDeviceQueueCreateInfo(C.Structure):
    _fields_=[('sType',U),('pNext',P),('flags',U),('queueFamilyIndex',U),('queueCount',U),('pQueuePriorities',C.POINTER(C.c_float))]
class VkDeviceCreateInfo(C.Structure):
    _fields_=[('sType',U),('pNext',P),('flags',U),('queueCreateInfoCount',U),('pQueueCreateInfos',C.POINTER(VkDeviceQueueCreateInfo)),('enabledLayerCount',U),('ppEnabledLayerNames',P),('enabledExtensionCount',U),('ppEnabledExtensionNames',P),('pEnabledFeatures',P)]
class VkBufferCreateInfo(C.Structure):
    _fields_=[('sType',U),('pNext',P),('flags',U),('size',Q),('usage',U),('sharingMode',U),('queueFamilyIndexCount',U),('pQueueFamilyIndices',P)]
class VkMemoryRequirements(C.Structure):
    _fields_=[('size',Q),('alignment',Q),('memoryTypeBits',U)]
class VkMemoryAllocateInfo(C.Structure):
    _fields_=[('sType',U),('pNext',P),('allocationSize',Q),('memoryTypeIndex',U)]
class VkCommandPoolCreateInfo(C.Structure):
    _fields_=[('sType',U),('pNext',P),('flags',U),('queueFamilyIndex',U)]
class VkCommandBufferAllocateInfo(C.Structure):
    _fields_=[('sType',U),('pNext',P),('commandPool',Q),('level',U),('commandBufferCount',U)]
class VkCommandBufferBeginInfo(C.Structure):
    _fields_=[('sType',U),('pNext',P),('flags',U),('pInheritanceInfo',P)]
class VkFenceCreateInfo(C.Structure):
    _fields_=[('sType',U),('pNext',P),('flags',U)]
class VkMemoryBarrier(C.Structure):
    _fields_=[('sType',U),('pNext',P),('srcAccessMask',U),('dstAccessMask',U)]
class VkSubmitInfo(C.Structure):
    _fields_=[('sType',U),('pNext',P),('waitSemaphoreCount',U),('pWaitSemaphores',P),('pWaitDstStageMask',P),('commandBufferCount',U),('pCommandBuffers',C.POINTER(P)),('signalSemaphoreCount',U),('pSignalSemaphores',P)]
DEVICE_LAYOUTS=((VkQueueFamilyProperties,24),(VkMemoryType,8),(VkMemoryHeap,16),
    (VkPhysicalDeviceMemoryProperties,520),(VkDeviceQueueCreateInfo,40),(VkDeviceCreateInfo,72),
    (VkBufferCreateInfo,56),(VkMemoryRequirements,24),(VkMemoryAllocateInfo,32),
    (VkCommandPoolCreateInfo,24),(VkCommandBufferAllocateInfo,32),(VkCommandBufferBeginInfo,32),
    (VkFenceCreateInfo,24),(VkMemoryBarrier,24),(VkSubmitInfo,72))
def device_layout_gate():
    for typ,size in DEVICE_LAYOUTS:require(C.sizeof(typ)==size,'Vulkan LP64 layout: '+typ.__name__)
    require(VkPhysicalDeviceMemoryProperties.memoryHeaps.offset==264 and VkSubmitInfo.pCommandBuffers.offset==48,'Vulkan LP64 offsets')
def select_probe_queue(families):
    # Vulkan 1.0 fill requires a graphics or compute-capable family.
    return next((i for i,q in enumerate(families) if q.queueCount and q.queueFlags&3),None)
def select_probe_memory(props,bits,size):
    require(1<=props.memoryTypeCount<=32 and 1<=props.memoryHeapCount<=16,'invalid Vulkan memory counts')
    for i in range(props.memoryTypeCount):
        t=props.memoryTypes[i]
        if bits&(1<<i) and t.propertyFlags&6==6 and t.heapIndex<props.memoryHeapCount and props.memoryHeaps[t.heapIndex].size>=size:
            return i
    return None
def device_probe(resolve,instance,physical,mapped,fill=False):
    device_layout_gate()
    def global_fn(name,ret,*types):
        return C.CFUNCTYPE(ret,*types)(resolve(instance,name))
    def checked(name,rc,**data):
        emit(name+'_return',vk_result=rc,**data)
        require(rc==0,name+' returned '+str(rc))
    # Only read the fixed prefix of VkPhysicalDeviceProperties; the full
    # Vulkan 1.0 struct fits within this aligned, zero-initialized storage.
    raw=(Q*512)()
    global_fn('vkGetPhysicalDeviceProperties',None,P,P)(physical,C.byref(raw))
    api,driver,vendor,pci,kind=struct.unpack_from('<5I',bytes(raw))
    name=bytes(raw)[20:276].split(b'\0',1)[0].decode('utf-8','replace')
    emit('physical_properties',api_version=api,driver_version=driver,vendor_id=hex(vendor),device_id=hex(pci),device_type=kind,name=name)
    require(vendor==0x10de and pci==0x2d83,'unreviewed physical GPU identity')
    getq=global_fn('vkGetPhysicalDeviceQueueFamilyProperties',None,P,C.POINTER(U),C.POINTER(VkQueueFamilyProperties))
    count=U();getq(physical,C.byref(count),None)
    require(1<=count.value<=64,'invalid queue family count')
    capacity=count.value;families=(VkQueueFamilyProperties*capacity)()
    getq(physical,C.byref(count),families)
    require(1<=count.value<=capacity,'queue family count changed')
    emit('queue_families',families=[dict(index=i,flags=q.queueFlags,count=q.queueCount) for i,q in enumerate(families[:count.value])])
    family=select_probe_queue(families[:count.value]);require(family is not None,'no graphics/compute queue')
    props=VkPhysicalDeviceMemoryProperties()
    global_fn('vkGetPhysicalDeviceMemoryProperties',None,P,C.POINTER(VkPhysicalDeviceMemoryProperties))(physical,C.byref(props))
    require(1<=props.memoryTypeCount<=32 and 1<=props.memoryHeapCount<=16,'invalid memory properties')
    emit('memory_properties',types=[dict(index=i,flags=t.propertyFlags,heap=t.heapIndex) for i,t in enumerate(props.memoryTypes[:props.memoryTypeCount])],heaps=[dict(size=h.size,flags=h.flags) for h in props.memoryHeaps[:props.memoryHeapCount]])
    gdpa=global_fn('vkGetDeviceProcAddr',P,P,C.c_char_p)
    create=global_fn('vkCreateDevice',I,P,C.POINTER(VkDeviceCreateInfo),P,C.POINTER(P))
    # Resolve the instance-level destroy before creation so a failed device
    # dispatch lookup never loses the only valid teardown function.
    destroy=global_fn('vkDestroyDevice',None,P,P)
    priority=C.c_float(1.0)
    qinfo=VkDeviceQueueCreateInfo(sType=2,queueFamilyIndex=family,queueCount=1,pQueuePriorities=C.pointer(priority))
    info=VkDeviceCreateInfo(sType=3,queueCreateInfoCount=1,pQueueCreateInfos=C.pointer(qinfo))
    device=P()
    emit('create_device_enter',family=family)
    checked('create_device',create(physical,C.byref(info),None,C.byref(device)),device_present=bool(device.value))
    require(device.value,'null VkDevice')
    def dev_fn(name,ret,*types):
        address=gdpa(device,name.encode())
        owner=next((m for m in mapped if address and m.contains(address-m.base,1,1)),None)
        emit('device_proc',name=name,module=owner.path.name if owner else None,offset=hex(address-owner.base) if owner else None)
        require(owner is not None,'unresolved device Vulkan entry '+name)
        return C.CFUNCTYPE(ret,*types)(address)
    cleanup=[]
    try:
        queue=P();dev_fn('vkGetDeviceQueue',None,P,U,U,C.POINTER(P))(device,family,0,C.byref(queue))
        emit('device_queue_return',queue_present=bool(queue.value),family=family)
        require(queue.value,'null VkQueue')
        destroy_buffer=dev_fn('vkDestroyBuffer',None,P,Q,P)
        create_buffer=dev_fn('vkCreateBuffer',I,P,C.POINTER(VkBufferCreateInfo),P,C.POINTER(Q))
        get_requirements=dev_fn('vkGetBufferMemoryRequirements',None,P,Q,C.POINTER(VkMemoryRequirements))
        free_memory=dev_fn('vkFreeMemory',None,P,Q,P)
        alloc=dev_fn('vkAllocateMemory',I,P,C.POINTER(VkMemoryAllocateInfo),P,C.POINTER(Q))
        bind=dev_fn('vkBindBufferMemory',I,P,Q,Q,Q)
        mapmem=dev_fn('vkMapMemory',I,P,Q,Q,Q,U,C.POINTER(P))
        unmap=dev_fn('vkUnmapMemory',None,P,Q)
        buf=Q();mem=Q();size=4096
        bi=VkBufferCreateInfo(sType=12,size=size,usage=3,sharingMode=0)
        checked('create_buffer',create_buffer(device,C.byref(bi),None,C.byref(buf)),buffer_present=bool(buf.value))
        require(buf.value,'null VkBuffer')
        cleanup.append(lambda:destroy_buffer(device,buf,None))
        req=VkMemoryRequirements();get_requirements(device,buf,C.byref(req))
        emit('buffer_requirements',size=req.size,alignment=req.alignment,memory_type_bits=hex(req.memoryTypeBits))
        require(size<=req.size<=16*1024*1024 and req.alignment and not req.alignment&(req.alignment-1),'unsupported buffer requirements')
        index=select_probe_memory(props,req.memoryTypeBits,req.size)
        require(index is not None,'no compatible host-visible coherent memory')
        ai=VkMemoryAllocateInfo(sType=5,allocationSize=req.size,memoryTypeIndex=index)
        checked('allocate_memory',alloc(device,C.byref(ai),None,C.byref(mem)),memory_present=bool(mem.value),memory_type=index)
        require(mem.value,'null VkDeviceMemory')
        # Reverse cleanup: unmap, destroy bound buffer, then free memory.
        cleanup.insert(0,lambda:free_memory(device,mem,None))
        checked('bind_buffer_memory',bind(device,buf,mem,0))
        ptr=P()
        checked('map_memory',mapmem(device,mem,0,size,0,C.byref(ptr)),pointer_present=bool(ptr.value))
        require(ptr.value,'null mapped pointer')
        cleanup.append(lambda:unmap(device,mem))
        C.memset(ptr,0xa5,size)
        require(C.string_at(ptr,size)==b'\xa5'*size,'CPU mapping readback mismatch')
        emit('cpu_mapping_verified',bytes=size,gpu_execution=False)
        if not fill:return False
        destroy_pool=dev_fn('vkDestroyCommandPool',None,P,Q,P)
        create_pool=dev_fn('vkCreateCommandPool',I,P,C.POINTER(VkCommandPoolCreateInfo),P,C.POINTER(Q))
        alloc_cmd=dev_fn('vkAllocateCommandBuffers',I,P,C.POINTER(VkCommandBufferAllocateInfo),C.POINTER(P))
        begin=dev_fn('vkBeginCommandBuffer',I,P,C.POINTER(VkCommandBufferBeginInfo))
        end=dev_fn('vkEndCommandBuffer',I,P)
        cmd_fill=dev_fn('vkCmdFillBuffer',None,P,Q,Q,Q,U)
        barrier=dev_fn('vkCmdPipelineBarrier',None,P,U,U,U,U,C.POINTER(VkMemoryBarrier),U,P,U,P)
        create_fence=dev_fn('vkCreateFence',I,P,C.POINTER(VkFenceCreateInfo),P,C.POINTER(Q))
        destroy_fence=dev_fn('vkDestroyFence',None,P,Q,P)
        submit=dev_fn('vkQueueSubmit',I,P,U,C.POINTER(VkSubmitInfo),Q)
        wait=dev_fn('vkWaitForFences',I,P,U,C.POINTER(Q),U,Q)
        pool=Q();pi=VkCommandPoolCreateInfo(sType=39,queueFamilyIndex=family)
        checked('create_command_pool',create_pool(device,C.byref(pi),None,C.byref(pool)))
        require(pool.value,'null command pool')
        cleanup.append(lambda:destroy_pool(device,pool,None))
        cmd=P();ci=VkCommandBufferAllocateInfo(sType=40,commandPool=pool.value,level=0,commandBufferCount=1)
        checked('allocate_command_buffer',alloc_cmd(device,C.byref(ci),C.byref(cmd)))
        require(cmd.value,'null command buffer')
        begin_info=VkCommandBufferBeginInfo(sType=42,flags=1)
        checked('begin_command_buffer',begin(cmd,C.byref(begin_info)))
        pattern=0x13579bdf
        cmd_fill(cmd,buf,0,size,pattern)
        # Transfer write -> host read, before fence signal.
        mb=VkMemoryBarrier(sType=46,srcAccessMask=0x1000,dstAccessMask=0x2000)
        barrier(cmd,0x1000,0x4000,0,1,C.byref(mb),0,None,0,None)
        checked('end_command_buffer',end(cmd))
        fence=Q();fi=VkFenceCreateInfo(sType=8)
        checked('create_fence',create_fence(device,C.byref(fi),None,C.byref(fence)))
        require(fence.value,'null fence')
        cleanup.append(lambda:destroy_fence(device,fence,None))
        si=VkSubmitInfo(sType=4,commandBufferCount=1,pCommandBuffers=C.pointer(cmd))
        emit('queue_submit_enter',bytes=size,pattern=hex(pattern))
        rc=submit(queue,1,C.byref(si),fence)
        emit('queue_submit_return',vk_result=rc)
        # On submission failure or an unsignaled fence, never free possibly
        # in-flight objects or retry. Terminal process exit only.
        if rc:
            emit('submission_uncertain',vk_result=rc);os._exit(3)
        rc=wait(device,1,C.byref(fence),1,5_000_000_000)
        emit('fence_wait_return',vk_result=rc)
        if rc:
            emit('submission_uncertain',vk_result=rc);os._exit(3)
        words=struct.unpack('<1024I',C.string_at(ptr,size))
        matched=sum(w==pattern for w in words)
        emit('gpu_fill_readback',words=1024,matched=matched,expected=hex(pattern),gpu_execution=matched==1024)
        require(matched==1024,'GPU fill readback mismatch')
        return True
    finally:
        for release in reversed(cleanup):release()
        destroy(device,None)
        emit('destroy_device_return')

def instance_probe(gipa,mapped,probe_device=False,fill=False,refresh_io=None,extra=None):
    require(C.sizeof(VkApplicationInfo)==48 and C.sizeof(VkInstanceCreateInfo)==64,'Vulkan LP64 layout')
    call=C.CFUNCTYPE(C.c_void_p,C.c_void_p,C.c_char_p)(gipa)
    def resolve(instance,name):
        address=call(instance,name.encode())
        owner=next((m for m in mapped if address and m.contains(address-m.base,1,1)),None)
        emit('instance_proc',name=name,module=owner.path.name if owner else None,
             offset=hex(address-owner.base) if owner else None)
        require(owner is not None,'unresolved executable Vulkan entry '+name)
        return address
    create=C.CFUNCTYPE(C.c_int32,C.POINTER(VkInstanceCreateInfo),C.c_void_p,C.POINTER(C.c_void_p))(resolve(None,'vkCreateInstance'))
    app=VkApplicationInfo(sType=0,pApplicationName=b'xnu-nvg-instance',apiVersion=1<<22)
    info=VkInstanceCreateInfo(sType=1,pApplicationInfo=C.pointer(app))
    instance=C.c_void_p()
    emit('create_instance_enter',api_version=app.apiVersion)
    rc=create(C.byref(info),None,C.byref(instance))
    emit('create_instance_return',vk_result=rc,instance_present=bool(instance.value))
    if rc or not instance.value:return False,0,False
    destroy=C.CFUNCTYPE(None,C.c_void_p,C.c_void_p)(resolve(instance,'vkDestroyInstance'))
    try:
        enum=C.CFUNCTYPE(C.c_int32,C.c_void_p,C.POINTER(C.c_uint32),C.POINTER(C.c_void_p))(resolve(instance,'vkEnumeratePhysicalDevices'))
        count=C.c_uint32()
        rc=enum(instance,C.byref(count),None)
        emit('physical_count_return',vk_result=rc,count=count.value)
        if rc or not 1<=count.value<=8:return False,0,False
        capacity=count.value;devices=(C.c_void_p*capacity)()
        rc=enum(instance,C.byref(count),devices)
        valid=rc==0 and 1<=count.value<=capacity and all(devices[i] for i in range(min(count.value,capacity)))
        emit('physical_devices_return',vk_result=rc,count=count.value,handles_valid=bool(valid))
        if not valid:return False,0,False
        gpu=False
        if probe_device:
            require(count.value==1,'device probe requires exactly one GPU')
            try:
                if refresh_io:refresh_io('device')
                gpu=device_probe(resolve,instance,devices[0],mapped,fill)
                if extra is not None and gpu and not extra(resolve,instance,devices[0]):
                    emit('stage144_not_passed')
                    return False,count.value,gpu
            except (ValueError,OSError) as exc:
                emit('device_probe_refused',reason=str(exc))
                return False,count.value,False
        return True,count.value,gpu
    finally:
        destroy(instance,None)
        emit('destroy_instance_return')
def run_child(args):
    require(sys.platform=='darwin' and platform.machine()=='x86_64','Intel macOS worker only')
    require(os.getuid()!=0 and os.geteuid()!=0,'refuse privileged worker')
    require(mmap.PAGESIZE==PAGE,'unsupported host page size')
    resource.setrlimit(resource.RLIMIT_CORE,(0,0))
    require(args.metadata=='baseline' or args.full_diagnostic,'metadata experiments require full diagnostic')
    require(not args.trace_imports or args.full_diagnostic or args.full_closure,'import tracing requires full closure')
    require(not args.trace_io or args.full_closure,'IO trace requires strict full closure')
    require(not args.rm_query or args.full_closure,'RM query backend requires strict full closure')
    require(not args.rm_roots or args.rm_query,'RM root profile requires --rm-query')
    require(args.mode!=PROBE_MODE or (args.full_closure and args.rm_roots),'instance probe requires strict closure and RM roots')
    root=Path(args.driver_dir).resolve(strict=True)
    inv=combine_inventories(json.loads(Path(args.inventory).read_text()),[json.loads(Path(x).read_text()) for x in args.extra_inventory])
    images=[];rows={}
    for row in inv['elf']['libraries']:
        path=(root/row['path']).resolve(strict=True)
        require(path.is_relative_to(root),'path escapes root')
        m=Image(path,0);require(m.sha256==row['sha256'],'hash mismatch '+path.name)
        require(m.path.name not in rows,'duplicate basename')
        images.append(m);rows[m.path.name]=row
    require(not args.with_spirv or (args.full_closure and args.rm_roots and args.mode==PROBE_MODE),'SPIR-V requires strict instance and RM roots')
    order=execution_order(images,args.mode,args.full_diagnostic or args.full_closure,args.with_spirv)
    if args.with_spirv:
        compiler=next(m for m in images if m.path.name==SPIRV)
        require(compiler.string(compiler.tag(14))==SPIRV,'SPIR-V SONAME mismatch')
        emit('spirv_closure',module=SPIRV,sha256=compiler.sha256,span=compiler.span,needed=compiler.needed,init=hex(compiler.tag(12,0)),init_array_bytes=compiler.tag(27,0))
    chosen=dict(inv);chosen['elf']=dict(inv['elf'],libraries=[rows[x] for x in order])
    emit('closure',mode=args.mode,modules=order,diagnostic_only=args.full_diagnostic,strict_full_closure=args.full_closure)
    from pthread_inventory import candidates
    for row in candidates([m for m in images if m.path.name in order]):
        emit('pthread_candidates',**row)
    def execute(abi,mapped,bindings):
        require([m.path.name for m in mapped]==order,'mapped order mismatch')
        if args.full_diagnostic:
            install_guards(abi,mapped,bindings,emit)
        else:
            emit('strict_bindings',**strict_bindings(bindings))
        if args.metadata in ('dynamic','both'):
            from loader_metadata import normalize
            normalize(mapped,emit)
        if args.metadata in ('path','both'):
            from link_support import set_worker_paths
            set_worker_paths(abi,mapped)
            emit('loader_paths',modules=[m.path.name for m in mapped])
        trace_state=None
        if args.trace_imports:
            from import_trace import setup,code_windows
            trace_state=setup(mapped,bindings,emit)
            code_windows(mapped,emit)
        compiler_trace=None
        if args.trace_compiler:
            from compiler_boundary import setup as setup_compiler_trace
            compiler_trace=setup_compiler_trace(mapped,emit)
        def flush_import_trace():
            if args.rm_query:
                from worker_rm import snapshot
                emit('rm_observed',profile='root_registration' if args.rm_roots else 'query_only',**snapshot(abi.lib))
            if trace_state is not None:
                from import_trace import report
                report(trace_state,mapped,emit)
            if args.trace_compiler:
                from compiler_boundary import report as report_compiler_trace
                report_compiler_trace(compiler_trace,mapped,emit)
            if args.rm_query:
                from worker_rm import finish
                if not finish(abi,emit):emit('rm_cleanup_warning',terminal_only=True)
        jobs=[]
        for m in mapped:
            # First run supports DT_INIT only. Refuse unknown init-array ABI.
            require(not m.tag(27,0),'init arrays require later review')
            init=m.tag(12,0)
            if init:m.check(init,1,1);jobs.append((m,m.base+init))
        negotiation=None;gipa=None
        if args.mode=='egl-negotiate':
            symbol='vk_icdNegotiateLoaderICDInterfaceVersion'
        elif args.mode in ('egl-gipa','egl-enumerate-version',PROBE_MODE):
            symbol='vk_icdGetInstanceProcAddr'
        else:symbol=None
        if symbol:
            m=next(m for m in mapped if m.path.name==EGL);entries=m.exports.get(symbol,[])
            require(len(entries)==1 and entries[0][1]==1,'ICD export absent: '+symbol)
            v=entries[0][0];m.check(v,1,1)
            emit('entrypoint',module=m.path.name,symbol=symbol,offset=hex(v),bytes=m.image[v:v+48].hex())
            if args.mode=='egl-negotiate':negotiation=m.base+v
            else:gipa=m.base+v
            if args.mode==PROBE_MODE:
                entries=m.exports.get('vk_icdNegotiateLoaderICDInterfaceVersion',[])
                require(len(entries)==1 and entries[0][1]==1,'ICD negotiation export absent')
                n=entries[0][0];m.check(n,1,1);negotiation=m.base+n
        install=abi.lib.nvg_worker_fault_install
        install.argtypes=[];install.restype=C.c_int
        require(install()==0,'native fault handler install refused')
        trace=abi.lib.nvg_link_trace_enable;trace.argtypes=[];trace.restype=None;trace()
        locale_trace=abi.lib.nvg_locale_trace_enable;locale_trace.argtypes=[];locale_trace.restype=None;locale_trace()
        # Prepare all protections before changing any mapping.
        plans=[(m,protections(m)) for m in mapped]
        protect=C.CDLL(None,use_errno=True).mprotect
        protect.argtypes=[C.c_void_p,C.c_size_t,C.c_int];protect.restype=C.c_int
        for m,regions in plans:
            for start,size,prot in regions:
                require(protect(m.base+start,size,prot)==0,'mprotect '+m.path.name+': '+str(C.get_errno()))
            emit('protected',module=m.path.name,regions=len(regions),wx=False,base=hex(m.base),span=hex(m.span))
        # glibc shared-object DT_INIT is invoked with argc/argv/envp.
        # Fixed minimal argv/envp: no inherited sensitive environment strings.
        argv=(C.c_char_p*2)(b'xnu-nvg-first-exec',None)
        env=(C.c_char_p*1)(None)
        initfn=C.CFUNCTYPE(None,C.c_int,C.POINTER(C.c_char_p),C.POINTER(C.c_char_p))
        if args.rm_query:
            from worker_rm import start
            start(abi,VERSION,emit,roots=args.rm_roots)
        completed=[]
        for m,address in jobs:
            emit('init_enter',module=m.path.name,offset=hex(address-m.base))
            initfn(address)(1,argv,env)
            completed.append(m.path.name)
            emit('init_return',module=m.path.name)
        def refresh_io(phase):
            for name in ('fs','path','consumer','stdio','syscall','device','ioctl'):
                enable=getattr(abi.lib,'nvg_'+name+'_trace_enable')
                enable.argtypes=[];enable.restype=None;enable()
            emit('io_trace_enabled',phase=phase,after_constructors=True,max_per_category=512)
        if args.trace_io:refresh_io('negotiate')
        version=None
        if negotiation is not None:
            v=C.c_uint32(args.icd_version)
            emit('negotiate_enter',requested=v.value)
            rc=C.CFUNCTYPE(C.c_int32,C.POINTER(C.c_uint32))(negotiation)(C.byref(v))
            emit('negotiate_return',vk_result=rc,version=v.value)
            if args.mode!=PROBE_MODE or rc!=0 or not 1<=v.value<=args.icd_version:flush_import_trace()
            if rc!=0 or not 1<=v.value<=args.icd_version:
                emit('result',status='NEGOTIATION_REFUSED',constructors_returned=completed,driver_execution=bool(completed),gpu_execution=False)
                os._exit(2)
            version=v.value
        api_version=None
        physical_count=0;gpu_execution=False
        if args.mode==PROBE_MODE:
            try:
                if args.trace_io:refresh_io('instance')
                extra=None
                if args.cycles or args.graphics_probe:
                    from vk_graphics import run_stage144
                    extra=lambda r,i,p:run_stage144(r,i,p,mapped,abi,emit,cycles=args.cycles,graphics=args.graphics_probe,out_dir=args.render_dir)
                ok,physical_count,gpu_execution=instance_probe(gipa,mapped,args.device_probe,args.fill_probe,refresh_io if args.trace_io else None,extra)
            except (ValueError,OSError) as exc:
                emit('instance_probe_refused',reason=str(exc));ok=False
            flush_import_trace()
            if not ok:
                emit('result',status='DEVICE_PROBE_REFUSED' if args.device_probe else 'INSTANCE_OR_PHYSICAL_REFUSED',constructors_returned=completed,driver_execution=True,gpu_execution=False,icd_version=version,physical_count=physical_count);os._exit(2)
        elif gipa is not None:
            call=C.CFUNCTYPE(C.c_void_p,C.c_void_p,C.c_char_p)(gipa)
            name=b'vkEnumerateInstanceVersion' if args.mode=='egl-enumerate-version' else b'vkCreateInstance'
            emit('gipa_enter',name=name.decode())
            address=call(None,name)
            owner=next((m for m in mapped if address and m.contains(address-m.base,1,1)),None)
            emit('gipa_return',name=name.decode(),address=hex(address or 0),module=owner.path.name if owner else None,offset=hex(address-owner.base) if owner else None)
            if args.mode=='egl-gipa' or not owner:flush_import_trace()
            if not owner:
                emit('result',status='GIPA_REFUSED',constructors_returned=completed,driver_execution=True,gpu_execution=False);os._exit(2)
            if args.mode=='egl-enumerate-version':
                v=C.c_uint32(0)
                emit('enumerate_version_enter')
                rc=C.CFUNCTYPE(C.c_int32,C.POINTER(C.c_uint32))(address)(C.byref(v))
                emit('enumerate_version_return',vk_result=rc,api_version=v.value)
                flush_import_trace()
                if rc or not v.value:
                    emit('result',status='VERSION_REFUSED',constructors_returned=completed,driver_execution=True,gpu_execution=False);os._exit(2)
                api_version=v.value
        # No dlclose/reset/unmap/destructor guesses after proprietary code.
        # Process exit reclaims mappings and any worker-owned resources.
        emit('result',status='PASS',constructors_returned=completed,driver_execution=bool(completed or negotiation is not None),gpu_execution=gpu_execution,icd_version=version,api_version=api_version,physical_count=physical_count,device_probe=args.device_probe,fill_probe=args.fill_probe)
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
    p.add_argument('--mode',choices=(*MODES,PROBE_MODE))
    p.add_argument('--with-spirv',action='store_true',help='explicit five-module instance closure, strict imports and constructor gates')
    p.add_argument('--device-probe',action='store_true',help='create device, queue, buffer, allocate/bind/map coherent memory')
    p.add_argument('--fill-probe',action='store_true',help='explicitly submit one bounded 4KiB GPU fill after device probe; save work first')
    p.add_argument('--cycles',type=int,default=0,help='Stage 144: N VkDevice create/transfer/destroy cycles after the fill probe')
    p.add_argument('--graphics-probe',action='store_true',help='Stage 144: offscreen triangle render through the NVIDIA pipeline compiler')
    p.add_argument('--render-dir',default='render-out')
    p.add_argument('--timeout',type=int,default=0,help='worker timeout seconds (default 90 + 6 per cycle + 60 graphics)')
    p.add_argument('--icd-version',type=int,choices=(1,2,3,4,5,6,7),default=5)
    scope=p.add_mutually_exclusive_group()
    scope.add_argument('--full-diagnostic',action='store_true',help='legacy four-module diagnostic with reviewed pending guards')
    scope.add_argument('--full-closure',action='store_true',help='preload four reviewed modules; refuse every pending import, no guards')
    p.add_argument('--metadata',choices=('baseline','dynamic','path','both'),default='baseline')
    p.add_argument('--trace-imports',action='store_true',help='record bound JUMP_SLOT entries in the disposable diagnostic worker')
    p.add_argument('--trace-compiler',action='store_true',help='research: count verified NVIDIA intermodule JUMP_SLOT calls')
    p.add_argument('--trace-io',action='store_true',help='bounded path, syscall and explicit vsnprintf diagnostics after constructors')
    p.add_argument('--rm-query',action='store_true',help='enable real query-only NVRM backend after physical version/card validation')
    p.add_argument('--rm-roots',action='store_true',help='opt-in root allocation/free and owned device registration in addition to --rm-query; no child objects or GPU submission')
    p.add_argument('--child',action='store_true')
    a=p.parse_args()
    if a.trace_compiler and not (a.full_closure and a.with_spirv and a.rm_roots and a.rm_query):p.error('--trace-compiler requires strict five-module worker and RM roots')
    if a.fill_probe and not a.device_probe:p.error('--fill-probe requires --device-probe')
    if (a.cycles or a.graphics_probe) and not a.fill_probe:p.error('--cycles/--graphics-probe require --fill-probe (Stage 142 reference first)')
    if not 0<=a.cycles<=1000:p.error('--cycles must be 0..1000')
    if a.device_probe and not (a.mode==PROBE_MODE and a.with_spirv and a.full_closure and a.rm_query and a.rm_roots):p.error('--device-probe requires strict five-module instance mode and RM roots')
    if a.extra_inventory is None:a.extra_inventory=['eglcore-report.json']
    if a.with_spirv:
        if not (a.mode==PROBE_MODE and a.full_closure and a.rm_roots and a.rm_query):p.error('--with-spirv requires --mode egl-instance --full-closure --rm-query --rm-roots')
        if 'glvkspirv-report.json' not in a.extra_inventory:a.extra_inventory.append('glvkspirv-report.json')
    if a.child:
        try:
            require(a.mode is not None,'child requires mode')
            run_child(a)
        except (ValueError,OSError,KeyError,TypeError) as exc:
            emit('refused',reason=str(exc));return 2
    require(sys.platform=='darwin' and os.getuid()!=0 and os.geteuid()!=0,'non-root macOS only')
    if a.full_diagnostic and a.output=='elf-first-exec.json':
        a.output='elf-full-diagnostic'+('' if a.metadata=='baseline' else '-'+a.metadata)+'.json'
    if a.full_closure and a.output=='elf-first-exec.json':
        a.output='elf-full-closure.json'
    if a.trace_imports and a.output in ('elf-full-closure.json','elf-full-diagnostic.json','elf-full-diagnostic-dynamic.json','elf-full-diagnostic-path.json','elf-full-diagnostic-both.json'):
        a.output=a.output[:-5]+'-trace.json'
    if a.trace_io and a.output in ('elf-full-closure.json','elf-full-closure-trace.json'):
        a.output=a.output[:-5]+'-io.json'
    if a.rm_query and a.output.startswith('elf-full-closure') and a.output.endswith('.json'):
        a.output=a.output[:-5]+'-rm.json'
    if a.rm_roots and a.output.startswith('elf-full-closure') and a.output.endswith('.json'):
        a.output=a.output[:-5]+'-roots.json'
    report=[]
    for mode in ([a.mode] if a.mode else (MODES[2:] if a.full_diagnostic or a.full_closure else MODES)):
        cmd=[sys.executable,str(Path(__file__).resolve()),'--child','--mode',mode,'--driver-dir',a.driver_dir,'--inventory',a.inventory,'--tls-runtime',a.tls_runtime,'--abi-runtime',a.abi_runtime,'--icd-version',str(a.icd_version)]
        if a.full_diagnostic:cmd+=['--full-diagnostic','--metadata',a.metadata]
        if a.full_closure:cmd+=['--full-closure']
        if a.trace_imports:cmd+=['--trace-imports']
        if a.trace_compiler:cmd+=['--trace-compiler']
        if a.trace_io:cmd+=['--trace-io']
        if a.rm_query:cmd+=['--rm-query']
        if a.rm_roots:cmd+=['--rm-roots']
        if a.with_spirv:cmd+=['--with-spirv']
        if a.device_probe:cmd+=['--device-probe']
        if a.fill_probe:cmd+=['--fill-probe']
        if a.cycles:cmd+=['--cycles',str(a.cycles)]
        if a.graphics_probe:cmd+=['--graphics-probe','--render-dir',str(Path(a.render_dir).resolve())]
        for extra in a.extra_inventory:cmd+=['--extra-inventory',extra]
        try:
            proc=subprocess.run(cmd,stdout=subprocess.PIPE,stderr=subprocess.STDOUT,text=True,errors='replace',timeout=a.timeout or (90+6*a.cycles+(60 if a.graphics_probe else 0)),env=dict(os.environ,LC_ALL='C',LANG='C'))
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
        faults=[]
        for line in output.splitlines():
            if line.startswith('NVG_FAULT '):
                values={k:int(v,16) for k,v in re.findall(r'(\w+)=(0x[0-9a-f]+)',line)}
                for event in events:
                    if event.get('event')!='protected':continue
                    base=int(event['base'],16);span=int(event['span'],16)
                    rip=values.get('rip',0)
                    if base<=rip<base+span:
                        off=rip-base;values.update(module=event['module'],offset=hex(off))
                        path=Path(a.driver_dir)/event['module']
                        m=Image(path,0)
                        if m.contains(off,1,1):
                            values['instruction_window']=m.image[max(0,off-16):off+32].hex()
                            values['instruction_offset_in_window']=min(off,16)
                        break
                faults.append(values)
                print('ELF_FAULT_DETAIL '+json.dumps(values,sort_keys=True),flush=True)
        success=rc==0 and any(e.get('event')=='result' and e.get('status')=='PASS' and e.get('driver_execution') for e in events)
        hits=[match.group(1) for line in output.splitlines()
              if (match:=re.fullmatch(r'NVG_PENDING_CALL symbol=([A-Za-z0-9_]+)',line))]
        label='ELF_FULL_CLOSURE' if a.full_closure else 'ELF_FULL_DIAGNOSTIC' if a.full_diagnostic else 'ELF_FIRST_EXEC'
        status='RETURNED' if a.full_diagnostic and success else 'PASS' if success else 'PENDING_CALL' if rc==86 and hits else 'NOT_PASS'
        print('%s %s mode=%s returncode=%s'%(label,status,mode,rc),flush=True)
        report.append(dict(mode=mode,strict_full_closure=a.full_closure,trace_imports=a.trace_imports,trace_io=a.trace_io,rm_query=a.rm_query,rm_roots=a.rm_roots,metadata=a.metadata,returncode=rc,passed=success,diagnostic_only=a.full_diagnostic,pending_calls=hits,events=events,faults=faults,output=output))
        Path(a.output).write_text(json.dumps(dict(stage=label,diagnostic_only=a.full_diagnostic,runs=report),indent=2)+'\n')
    return 0 if all(x['passed'] for x in report) else 2
if __name__=='__main__':raise SystemExit(main())
