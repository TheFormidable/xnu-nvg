"""Stage 144: VkDevice lifecycle cycles and offscreen graphics gates on the
proprietary NVIDIA ICD. Runs only inside the strict disposable worker, after
the Stage 142 fill probe. Every Vulkan result is recorded; no capability,
GPU execution, fence or RM result is simulated. On any submission or fence
failure the worker never frees possibly in-flight objects: terminal exit."""
import ctypes as C,os,struct,time,zlib
from pathlib import Path
from elf_plan import require
import spirv_asm

U=C.c_uint32;Q=C.c_uint64;P=C.c_void_p;I=C.c_int32;F=C.c_float;Z=C.c_size_t
VK_ERROR_DEVICE_LOST=-4
def S(name,fields):return type(name,(C.Structure,),{'_fields_':fields})
DeviceQueueCreateInfo=S('DeviceQueueCreateInfo',[('sType',U),('pNext',P),('flags',U),('queueFamilyIndex',U),('queueCount',U),('pQueuePriorities',C.POINTER(F))])
DeviceCreateInfo=S('DeviceCreateInfo',[('sType',U),('pNext',P),('flags',U),('queueCreateInfoCount',U),('pQueueCreateInfos',C.POINTER(DeviceQueueCreateInfo)),('enabledLayerCount',U),('ppEnabledLayerNames',P),('enabledExtensionCount',U),('ppEnabledExtensionNames',P),('pEnabledFeatures',P)])
BufferCreateInfo=S('BufferCreateInfo',[('sType',U),('pNext',P),('flags',U),('size',Q),('usage',U),('sharingMode',U),('queueFamilyIndexCount',U),('pQueueFamilyIndices',P)])
MemoryRequirements=S('MemoryRequirements',[('size',Q),('alignment',Q),('memoryTypeBits',U)])
MemoryAllocateInfo=S('MemoryAllocateInfo',[('sType',U),('pNext',P),('allocationSize',Q),('memoryTypeIndex',U)])
CommandPoolCreateInfo=S('CommandPoolCreateInfo',[('sType',U),('pNext',P),('flags',U),('queueFamilyIndex',U)])
CommandBufferAllocateInfo=S('CommandBufferAllocateInfo',[('sType',U),('pNext',P),('commandPool',Q),('level',U),('commandBufferCount',U)])
CommandBufferBeginInfo=S('CommandBufferBeginInfo',[('sType',U),('pNext',P),('flags',U),('pInheritanceInfo',P)])
FenceCreateInfo=S('FenceCreateInfo',[('sType',U),('pNext',P),('flags',U)])
MemoryBarrier=S('MemoryBarrier',[('sType',U),('pNext',P),('srcAccessMask',U),('dstAccessMask',U)])
SubmitInfo=S('SubmitInfo',[('sType',U),('pNext',P),('waitSemaphoreCount',U),('pWaitSemaphores',P),('pWaitDstStageMask',P),('commandBufferCount',U),('pCommandBuffers',C.POINTER(P)),('signalSemaphoreCount',U),('pSignalSemaphores',P)])
BufferCopy=S('BufferCopy',[('srcOffset',Q),('dstOffset',Q),('size',Q)])
Extent3D=S('Extent3D',[('width',U),('height',U),('depth',U)])
Offset3D=S('Offset3D',[('x',I),('y',I),('z',I)])
ImageCreateInfo=S('ImageCreateInfo',[('sType',U),('pNext',P),('flags',U),('imageType',U),('format',U),('extent',Extent3D),('mipLevels',U),('arrayLayers',U),('samples',U),('tiling',U),('usage',U),('sharingMode',U),('queueFamilyIndexCount',U),('pQueueFamilyIndices',P),('initialLayout',U)])
SubresourceRange=S('SubresourceRange',[('aspectMask',U),('baseMipLevel',U),('levelCount',U),('baseArrayLayer',U),('layerCount',U)])
SubresourceLayers=S('SubresourceLayers',[('aspectMask',U),('mipLevel',U),('baseArrayLayer',U),('layerCount',U)])
ImageViewCreateInfo=S('ImageViewCreateInfo',[('sType',U),('pNext',P),('flags',U),('image',Q),('viewType',U),('format',U),('components',U*4),('subresourceRange',SubresourceRange)])
AttachmentDescription=S('AttachmentDescription',[(n,U) for n in ('flags','format','samples','loadOp','storeOp','stencilLoadOp','stencilStoreOp','initialLayout','finalLayout')])
AttachmentReference=S('AttachmentReference',[('attachment',U),('layout',U)])
SubpassDescription=S('SubpassDescription',[('flags',U),('pipelineBindPoint',U),('inputAttachmentCount',U),('pInputAttachments',P),('colorAttachmentCount',U),('pColorAttachments',C.POINTER(AttachmentReference)),('pResolveAttachments',P),('pDepthStencilAttachment',P),('preserveAttachmentCount',U),('pPreserveAttachments',P)])
SubpassDependency=S('SubpassDependency',[(n,U) for n in ('srcSubpass','dstSubpass','srcStageMask','dstStageMask','srcAccessMask','dstAccessMask','dependencyFlags')])
RenderPassCreateInfo=S('RenderPassCreateInfo',[('sType',U),('pNext',P),('flags',U),('attachmentCount',U),('pAttachments',C.POINTER(AttachmentDescription)),('subpassCount',U),('pSubpasses',C.POINTER(SubpassDescription)),('dependencyCount',U),('pDependencies',C.POINTER(SubpassDependency))])
FramebufferCreateInfo=S('FramebufferCreateInfo',[('sType',U),('pNext',P),('flags',U),('renderPass',Q),('attachmentCount',U),('pAttachments',C.POINTER(Q)),('width',U),('height',U),('layers',U)])
ShaderModuleCreateInfo=S('ShaderModuleCreateInfo',[('sType',U),('pNext',P),('flags',U),('codeSize',Z),('pCode',P)])
ShaderStageCreateInfo=S('ShaderStageCreateInfo',[('sType',U),('pNext',P),('flags',U),('stage',U),('module',Q),('pName',C.c_char_p),('pSpecializationInfo',P)])
VertexInputStateCreateInfo=S('VertexInputStateCreateInfo',[('sType',U),('pNext',P),('flags',U),('vertexBindingDescriptionCount',U),('pVertexBindingDescriptions',P),('vertexAttributeDescriptionCount',U),('pVertexAttributeDescriptions',P)])
InputAssemblyStateCreateInfo=S('InputAssemblyStateCreateInfo',[('sType',U),('pNext',P),('flags',U),('topology',U),('primitiveRestartEnable',U)])
Viewport=S('Viewport',[(n,F) for n in ('x','y','width','height','minDepth','maxDepth')])
Rect2D=S('Rect2D',[('x',I),('y',I),('width',U),('height',U)])
ViewportStateCreateInfo=S('ViewportStateCreateInfo',[('sType',U),('pNext',P),('flags',U),('viewportCount',U),('pViewports',C.POINTER(Viewport)),('scissorCount',U),('pScissors',C.POINTER(Rect2D))])
RasterizationStateCreateInfo=S('RasterizationStateCreateInfo',[('sType',U),('pNext',P),('flags',U),('depthClampEnable',U),('rasterizerDiscardEnable',U),('polygonMode',U),('cullMode',U),('frontFace',U),('depthBiasEnable',U),('depthBiasConstantFactor',F),('depthBiasClamp',F),('depthBiasSlopeFactor',F),('lineWidth',F)])
MultisampleStateCreateInfo=S('MultisampleStateCreateInfo',[('sType',U),('pNext',P),('flags',U),('rasterizationSamples',U),('sampleShadingEnable',U),('minSampleShading',F),('pSampleMask',P),('alphaToCoverageEnable',U),('alphaToOneEnable',U)])
ColorBlendAttachmentState=S('ColorBlendAttachmentState',[(n,U) for n in ('blendEnable','srcColorBlendFactor','dstColorBlendFactor','colorBlendOp','srcAlphaBlendFactor','dstAlphaBlendFactor','alphaBlendOp','colorWriteMask')])
ColorBlendStateCreateInfo=S('ColorBlendStateCreateInfo',[('sType',U),('pNext',P),('flags',U),('logicOpEnable',U),('logicOp',U),('attachmentCount',U),('pAttachments',C.POINTER(ColorBlendAttachmentState)),('blendConstants',F*4)])
PipelineLayoutCreateInfo=S('PipelineLayoutCreateInfo',[('sType',U),('pNext',P),('flags',U),('setLayoutCount',U),('pSetLayouts',P),('pushConstantRangeCount',U),('pPushConstantRanges',P)])
GraphicsPipelineCreateInfo=S('GraphicsPipelineCreateInfo',[('sType',U),('pNext',P),('flags',U),('stageCount',U),('pStages',C.POINTER(ShaderStageCreateInfo)),('pVertexInputState',C.POINTER(VertexInputStateCreateInfo)),('pInputAssemblyState',C.POINTER(InputAssemblyStateCreateInfo)),('pTessellationState',P),('pViewportState',C.POINTER(ViewportStateCreateInfo)),('pRasterizationState',C.POINTER(RasterizationStateCreateInfo)),('pMultisampleState',C.POINTER(MultisampleStateCreateInfo)),('pDepthStencilState',P),('pColorBlendState',C.POINTER(ColorBlendStateCreateInfo)),('pDynamicState',P),('layout',Q),('renderPass',Q),('subpass',U),('basePipelineHandle',Q),('basePipelineIndex',I)])
ClearValue=S('ClearValue',[('color',F*4)])
RenderPassBeginInfo=S('RenderPassBeginInfo',[('sType',U),('pNext',P),('renderPass',Q),('framebuffer',Q),('renderArea',Rect2D),('clearValueCount',U),('pClearValues',C.POINTER(ClearValue))])
BufferImageCopy=S('BufferImageCopy',[('bufferOffset',Q),('bufferRowLength',U),('bufferImageHeight',U),('imageSubresource',SubresourceLayers),('imageOffset',Offset3D),('imageExtent',Extent3D)])
ImageMemoryBarrier=S('ImageMemoryBarrier',[('sType',U),('pNext',P),('srcAccessMask',U),('dstAccessMask',U),('oldLayout',U),('newLayout',U),('srcQueueFamilyIndex',U),('dstQueueFamilyIndex',U),('image',Q),('subresourceRange',SubresourceRange)])
class MachTaskBasicInfo(C.Structure):
    _fields_=[('virtual_size',Q),('resident_size',Q),('resident_size_max',Q),('user_time',U*2),('system_time',U*2),('policy',I),('suspend_count',I)]
# Vulkan 1.0 LP64 sizes and offsets.
LAYOUTS={DeviceQueueCreateInfo:40,DeviceCreateInfo:72,BufferCreateInfo:56,MemoryRequirements:24,MemoryAllocateInfo:32,
    CommandPoolCreateInfo:24,CommandBufferAllocateInfo:32,CommandBufferBeginInfo:32,FenceCreateInfo:24,MemoryBarrier:24,
    SubmitInfo:72,BufferCopy:24,ImageCreateInfo:88,ImageViewCreateInfo:80,AttachmentDescription:36,AttachmentReference:8,
    SubpassDescription:72,SubpassDependency:28,RenderPassCreateInfo:64,FramebufferCreateInfo:64,ShaderModuleCreateInfo:40,
    ShaderStageCreateInfo:48,VertexInputStateCreateInfo:48,InputAssemblyStateCreateInfo:32,Viewport:24,Rect2D:16,
    ViewportStateCreateInfo:48,RasterizationStateCreateInfo:64,MultisampleStateCreateInfo:48,ColorBlendAttachmentState:32,
    ColorBlendStateCreateInfo:56,PipelineLayoutCreateInfo:48,GraphicsPipelineCreateInfo:144,ClearValue:16,
    RenderPassBeginInfo:64,BufferImageCopy:56,ImageMemoryBarrier:72,MachTaskBasicInfo:48}
def layout_gate():
    for t,n in LAYOUTS.items():require(C.sizeof(t)==n,'Vulkan LP64 layout %s=%d expected %d'%(t.__name__,C.sizeof(t),n))
    require(GraphicsPipelineCreateInfo.layout.offset==104 and GraphicsPipelineCreateInfo.basePipelineHandle.offset==128,'pipeline offsets')
    require(RenderPassBeginInfo.renderArea.offset==32 and ImageMemoryBarrier.image.offset==40 and ImageCreateInfo.initialLayout.offset==80,'struct offsets')
    require(BufferImageCopy.imageSubresource.offset==16 and ImageViewCreateInfo.subresourceRange.offset==56,'copy/view offsets')

class MallocStats(C.Structure):
    _fields_=[('blocks_in_use',U),('size_in_use',Z),('max_size_in_use',Z),('size_allocated',Z)]
def heap_stats():
    """Darwin malloc totals over all zones (the guest allocator is native)."""
    import gc;gc.collect()
    libc=C.CDLL(None);st=MallocStats()
    libc.malloc_zone_statistics.argtypes=[P,C.POINTER(MallocStats)];libc.malloc_zone_statistics.restype=None
    libc.malloc_zone_statistics(None,C.byref(st))
    return dict(blocks=st.blocks_in_use,in_use=st.size_in_use,allocated=st.size_allocated)
def guest_heap(ctx):
    out=(Q*3)();f=ctx['abi'].lib.nvg_guest_heap_stats;f.argtypes=[C.POINTER(Q)];f.restype=None;f(out)
    return dict(blocks=out[0],bytes=out[1],calls=out[2])
def mark(ctx,on):
    f=ctx['abi'].lib.nvg_guest_heap_mark;f.argtypes=[C.c_int];f.restype=None;f(on)
def surviving_sites(ctx,cycles):
    cap=65536;D=6;pcs=(C.c_size_t*cap)();sizes=(C.c_size_t*cap)();stacks=(C.c_size_t*(cap*D))()
    f=ctx['abi'].lib.nvg_guest_heap_sites;f.argtypes=[C.POINTER(C.c_size_t),C.POINTER(C.c_size_t),C.POINTER(C.c_size_t),C.c_size_t];f.restype=C.c_size_t
    n=f(pcs,sizes,stacks,cap);from collections import Counter;agg=Counter()
    def where(pc):
        owner=next((m for m in ctx['mapped'] if m.contains(pc-m.base,1,1)),None)
        return '%s+%#x'%(owner.path.name.split('.so')[0],pc-owner.base) if owner else hex(pc)
    for i in range(n):
        agg[(where(pcs[i]),sizes[i],tuple(where(stacks[i*D+k]) for k in range(D) if stacks[i*D+k]))]+=1
    return [dict(site=w,size=z,stack=list(st),blocks=c,per_cycle=round(c/cycles,2)) for (w,z,st),c in agg.most_common()]
def thread_count():
    libc=C.CDLL(None);libc.mach_task_self.restype=U
    lst=C.POINTER(U)();n=U()
    if libc.task_threads(libc.mach_task_self(),C.byref(lst),C.byref(n)):return None
    for i in range(n.value):libc.mach_port_deallocate(libc.mach_task_self(),lst[i])
    libc.vm_deallocate(libc.mach_task_self(),C.cast(lst,P),C.c_size_t(n.value*4))
    return n.value
def resident_bytes():
    libc=C.CDLL(None)
    info=MachTaskBasicInfo();count=U(C.sizeof(info)//4)
    libc.mach_task_self.restype=U
    rc=libc.task_info(libc.mach_task_self(),20,C.byref(info),C.byref(count))
    return info.resident_size if rc==0 else None

class Uncertain(Exception):
    """Submission state unknown: the caller must terminate, never free."""

class Device:
    """One VkDevice plus its owned child objects, destroyed in reverse."""
    def __init__(self,ctx,emit,label):
        self.ctx=ctx;self.emit=emit;self.label=label;self.objects=[];self.handle=P();self.fns={}
        r=ctx['resolve'];inst=ctx['instance']
        self.gdpa=C.CFUNCTYPE(P,P,C.c_char_p)(r(inst,'vkGetDeviceProcAddr'))
        create=C.CFUNCTYPE(I,P,C.POINTER(DeviceCreateInfo),P,C.POINTER(P))(r(inst,'vkCreateDevice'))
        self.destroy_device=C.CFUNCTYPE(None,P,P)(r(inst,'vkDestroyDevice'))
        prio=F(1.0)
        q=DeviceQueueCreateInfo(sType=2,queueFamilyIndex=ctx['family'],queueCount=1,pQueuePriorities=C.pointer(prio))
        info=DeviceCreateInfo(sType=3,pNext=ctx.get('device_pnext'),queueCreateInfoCount=1,pQueueCreateInfos=C.pointer(q))
        self.check('vkCreateDevice',create(ctx['physical'],C.byref(info),None,C.byref(self.handle)))
        require(self.handle.value,'null VkDevice')
        self.queue=P();self.fn('vkGetDeviceQueue',None,P,U,U,C.POINTER(P))(self.handle,ctx['family'],0,C.byref(self.queue))
        require(self.queue.value,'null VkQueue')
    def check(self,name,rc,**data):
        if rc or data:self.emit('vk',call=name,vk_result=rc,label=self.label,**data)
        self.ctx['results'][name]=self.ctx['results'].get(name,0)+1
        if rc==VK_ERROR_DEVICE_LOST:
            self.emit('device_lost',call=name,label=self.label);raise Uncertain(name)
        require(rc==0,'%s returned %d'%(name,rc))
    def fn(self,name,ret,*types):
        if name not in self.fns:
            address=self.gdpa(self.handle,name.encode())
            require(address and any(m.contains(address-m.base,1,1) for m in self.ctx['mapped']),'unresolved device entry '+name)
            self.fns[name]=C.CFUNCTYPE(ret,*types)(address)
        return self.fns[name]
    def own(self,kind,handle,destroy):
        self.objects.append((kind,handle,destroy));return handle
    def close(self):
        """Reverse-order destruction; only after the device is idle."""
        idle=self.fn('vkDeviceWaitIdle',I,P)(self.handle)
        self.check('vkDeviceWaitIdle',idle)
        order=[]
        while self.objects:
            kind,handle,destroy=self.objects.pop();destroy();order.append(kind)
        self.destroy_device(self.handle,None);self.handle=P()
        return order
    # Resource helpers.
    def memory_type(self,bits,want,avoid=0):
        props=self.ctx['memory']
        for i in range(props.memoryTypeCount):
            f=props.memoryTypes[i].propertyFlags
            if bits&(1<<i) and f&want==want and not f&avoid:return i
        for i in range(props.memoryTypeCount):
            f=props.memoryTypes[i].propertyFlags
            if bits&(1<<i) and f&want==want:return i
        return None
    def buffer(self,size,usage,host):
        create=self.fn('vkCreateBuffer',I,P,C.POINTER(BufferCreateInfo),P,C.POINTER(Q))
        destroy=self.fn('vkDestroyBuffer',None,P,Q,P)
        b=Q();info=BufferCreateInfo(sType=12,size=size,usage=usage)
        self.check('vkCreateBuffer',create(self.handle,C.byref(info),None,C.byref(b)));require(b.value,'null buffer')
        self.own('buffer',b,lambda:destroy(self.handle,b,None));pos=len(self.objects)-1
        req=MemoryRequirements();self.fn('vkGetBufferMemoryRequirements',None,P,Q,C.POINTER(MemoryRequirements))(self.handle,b,C.byref(req))
        require(req.size>=size and req.alignment and not req.alignment&(req.alignment-1),'buffer requirements')
        mem,ptr,index=self.memory(req,host,pos)
        self.check('vkBindBufferMemory',self.fn('vkBindBufferMemory',I,P,Q,Q,Q)(self.handle,b,mem,0))
        return b,mem,ptr,index
    def memory(self,req,host,before):
        index=self.memory_type(req.memoryTypeBits,6 if host else 1,0 if host else 2)
        require(index is not None,'no %s memory type for bits %#x'%('host-coherent' if host else 'device-local',req.memoryTypeBits))
        alloc=self.fn('vkAllocateMemory',I,P,C.POINTER(MemoryAllocateInfo),P,C.POINTER(Q))
        free=self.fn('vkFreeMemory',None,P,Q,P)
        m=Q();ai=MemoryAllocateInfo(sType=5,allocationSize=req.size,memoryTypeIndex=index)
        self.check('vkAllocateMemory',alloc(self.handle,C.byref(ai),None,C.byref(m)));require(m.value,'null memory')
        ptr=None
        if host:
            unmap=self.fn('vkUnmapMemory',None,P,Q)
            p=P();self.check('vkMapMemory',self.fn('vkMapMemory',I,P,Q,Q,Q,U,C.POINTER(P))(self.handle,m,0,req.size,0,C.byref(p)))
            require(p.value,'null mapping');ptr=p.value
            # Freed after its users (pushed first), unmapped before free.
            self.own('memory',m,lambda:(unmap(self.handle,m),free(self.handle,m,None)))
        else:self.own('memory',m,lambda:free(self.handle,m,None))
        # Memory must outlive the buffer/image bound to it: destroy it after.
        entry=self.objects.pop();self.objects.insert(before,entry)
        return m,ptr,index
    def commands(self):
        pool=Q();info=CommandPoolCreateInfo(sType=39,flags=2,queueFamilyIndex=self.ctx['family'])
        self.check('vkCreateCommandPool',self.fn('vkCreateCommandPool',I,P,C.POINTER(CommandPoolCreateInfo),P,C.POINTER(Q))(self.handle,C.byref(info),None,C.byref(pool)))
        destroy=self.fn('vkDestroyCommandPool',None,P,Q,P)
        self.own('command_pool',pool,lambda:destroy(self.handle,pool,None))
        cmd=P();ai=CommandBufferAllocateInfo(sType=40,commandPool=pool.value,level=0,commandBufferCount=1)
        self.check('vkAllocateCommandBuffers',self.fn('vkAllocateCommandBuffers',I,P,C.POINTER(CommandBufferAllocateInfo),C.POINTER(P))(self.handle,C.byref(ai),C.byref(cmd)))
        require(cmd.value,'null command buffer')
        fence=Q();fi=FenceCreateInfo(sType=8)
        self.check('vkCreateFence',self.fn('vkCreateFence',I,P,C.POINTER(FenceCreateInfo),P,C.POINTER(Q))(self.handle,C.byref(fi),None,C.byref(fence)))
        dfence=self.fn('vkDestroyFence',None,P,Q,P)
        self.own('fence',fence,lambda:dfence(self.handle,fence,None))
        return cmd,fence
    def begin(self,cmd):
        bi=CommandBufferBeginInfo(sType=42,flags=1)
        self.check('vkBeginCommandBuffer',self.fn('vkBeginCommandBuffer',I,P,C.POINTER(CommandBufferBeginInfo))(cmd,C.byref(bi)))
    def barrier(self,cmd,src_stage,dst_stage,src,dst):
        mb=MemoryBarrier(sType=46,srcAccessMask=src,dstAccessMask=dst)
        self.fn('vkCmdPipelineBarrier',None,P,U,U,U,U,C.POINTER(MemoryBarrier),U,P,U,P)(cmd,src_stage,dst_stage,0,1,C.byref(mb),0,None,0,None)
    def submit(self,cmd,fence,timeout_ns=5_000_000_000):
        self.check('vkEndCommandBuffer',self.fn('vkEndCommandBuffer',I,P)(cmd))
        si=SubmitInfo(sType=4,commandBufferCount=1,pCommandBuffers=C.pointer(P(cmd.value)))
        t0=time.monotonic()
        rc=self.fn('vkQueueSubmit',I,P,U,C.POINTER(SubmitInfo),Q)(self.queue,1,C.byref(si),fence)
        if rc:self.emit('submission_uncertain',call='vkQueueSubmit',vk_result=rc,label=self.label);raise Uncertain('submit')
        rc=self.fn('vkWaitForFences',I,P,U,C.POINTER(Q),U,Q)(self.handle,1,C.byref(fence),1,timeout_ns)
        if rc:self.emit('submission_uncertain',call='vkWaitForFences',vk_result=rc,label=self.label);raise Uncertain('fence')
        self.ctx['results']['vkQueueSubmit']=self.ctx['results'].get('vkQueueSubmit',0)+1
        return time.monotonic()-t0

def census(ctx):
    lib=ctx['abi'].lib
    fields='handles objects uncertain roots devices subdevices vaspaces fixed subres heaps sparse_binds tsgs contexts channels engines semaphores notifiers released_notifiers events mappers'.split()
    T=S('Census',[(n,U) for n in fields])
    c=T();f=lib.nvg_vfd_census;f.argtypes=[C.POINTER(T)];f.restype=C.c_int
    require(f(C.byref(c))==0,'census refused')
    from worker_rm import snapshot
    rm=snapshot(lib)
    return dict({n:getattr(c,n) for n in fields},rm_open=rm['opened']-rm['closed'],rm_close_failed=rm['close_failed'])

SIZES=(4096,65536,1<<20,8<<20)
def transfer_cycle(ctx,emit,n):
    """Create device; host->local->host copies plus a GPU fill of the local
    buffer's last quarter; verify every byte; destroy in reverse order."""
    size=SIZES[n%len(SIZES)];d=Device(ctx,emit,'cycle%d'%n)
    try:
        up,_,uptr,ui=d.buffer(size,3,True)
        local,_,_,li=d.buffer(size,3,False)
        down,_,dptr,di=d.buffer(size,3,True)
        # Diagnostic knob for attributing per-cycle growth to object kinds.
        for _ in range(int(os.environ.get('NVG_CYCLE_EXTRA_HOST','0'))):d.buffer(4096,3,True)
        for _ in range(int(os.environ.get('NVG_CYCLE_EXTRA_LOCAL','0'))):d.buffer(65536,3,False)
        words=size//4;q=words//4*3
        seed=(0x9e3779b9*(n+1))&0xffffffff
        src=struct.pack('<%dI'%words,*(((i*0x01000193)^seed)&0xffffffff for i in range(words)))
        C.memmove(uptr,src,size);C.memset(dptr,0xee,size)
        cmd,fence=d.commands();d.begin(cmd)
        copy=d.fn('vkCmdCopyBuffer',None,P,Q,Q,U,C.POINTER(BufferCopy))
        fill=d.fn('vkCmdFillBuffer',None,P,Q,Q,Q,U)
        region=BufferCopy(0,0,size);copy(cmd,up,local,1,C.byref(region))
        d.barrier(cmd,0x1000,0x1000,0x1000,0x800|0x1000)
        pattern=(0xc0ffee00|n&0xff)
        fill(cmd,local,q*4,size-q*4,pattern)
        d.barrier(cmd,0x1000,0x1000,0x1000,0x800)
        copy(cmd,local,down,1,C.byref(region))
        d.barrier(cmd,0x1000,0x4000,0x1000,0x2000)
        elapsed=d.submit(cmd,fence)
        got=C.string_at(dptr,size)
        ok=got[:q*4]==src[:q*4] and got[q*4:]==struct.pack('<I',pattern)*(words-q)
        bad=None if ok else next(i for i in range(words) if got[i*4:i*4+4]!=(src[i*4:i*4+4] if i<q else struct.pack('<I',pattern)))
        order=d.close()
    except Uncertain:raise
    except Exception:
        if d.handle.value:
            try:d.close()
            except Uncertain:raise
            except Exception as exc:emit('cycle_cleanup_error',cycle=n,reason=str(exc))
        raise
    return dict(cycle=n,bytes=size,memory_types=[ui,li,di],gpu_ms=round(elapsed*1e3,3),verified=ok,first_bad_word=bad,destroy_order=order)

def run_cycles(ctx,emit,count):
    layout_gate()
    base=census(ctx);emit('cycle_baseline',census=base,resident=resident_bytes())
    steady=None;rows=[];t0=time.monotonic();rss=[]
    for n in range(count):
        row=transfer_cycle(ctx,emit,n)
        after=census(ctx);row['census']=after;rss.append(resident_bytes());row['resident']=rss[-1];row['heap']=heap_stats()
        row['guest_heap']=guest_heap(ctx);row['threads']=thread_count()
        if steady is None:steady=after
        row['census_stable']=after==steady;row['census_matches_baseline']=after==base
        emit('cycle',**row);rows.append(dict(verified=row['verified'],census_stable=row['census_stable'],census_matches_baseline=row['census_matches_baseline'],bytes=row['bytes']))
        if n==1 and count>4:
            core=next(m for m in ctx['mapped'] if m.path.name.startswith('libnvidia-eglcore'))
            r=ctx['abi'].lib.nvg_guest_heap_range;r.argtypes=[C.c_size_t,C.c_size_t];r.restype=None;r(core.base,core.base+core.span)
            mark(ctx,1)
        require(row['verified'],'cycle %d data mismatch at word %s'%(n,row['first_bad_word']))
        require(row['census_stable'],'cycle %d registry census changed: %s vs %s'%(n,after,steady))
    growth=(rss[-1]-rss[min(9,len(rss)-1)]) if rss[0] is not None else None
    if count>4:
        sites=surviving_sites(ctx,count-2);mark(ctx,0)
        emit('guest_heap_survivors',after_cycle=1,cycles=count-2,blocks=sum(x['blocks'] for x in sites),sites=sites[:24])
    summary=dict(cycles=count,verified=sum(r['verified'] for r in rows),bytes=sum(r['bytes'] for r in rows),
                 seconds=round(time.monotonic()-t0,2),census_stable=all(r['census_stable'] for r in rows),
                 census_matches_baseline=all(r['census_matches_baseline'] for r in rows),baseline=base,steady=steady,
                 resident_first=rss[0],resident_last=rss[-1],resident_growth_after_warmup=growth)
    emit('cycle_summary',**summary)
    return summary

# Offscreen rendering.
def write_png(path,width,height,rgba):
    raw=b''.join(b'\0'+rgba[y*width*4:(y+1)*width*4] for y in range(height))
    def chunk(t,d):return struct.pack('>I',len(d))+t+d+struct.pack('>I',zlib.crc32(t+d)&0xffffffff)
    Path(path).write_bytes(b'\x89PNG\r\n\x1a\n'+chunk(b'IHDR',struct.pack('>IIBBBBB',width,height,8,6,0,0,0))+chunk(b'IDAT',zlib.compress(raw,9))+chunk(b'IEND',b''))

def bary(px,py,tri):
    (x0,y0),(x1,y1),(x2,y2)=tri
    den=(y1-y2)*(x0-x2)+(x2-x1)*(y0-y2)
    a=((y1-y2)*(px-x2)+(x2-x1)*(py-y2))/den
    b=((y2-y0)*(px-x2)+(x0-x2)*(py-y2))/den
    return a,b,1-a-b

def expected_pixels(width,height,positions,colors,clear,margin=1.5):
    """Classify pixel centres; only pixels farther than margin px from any
    edge are checked, so rasterization rules at the boundary are not
    over-specified."""
    tri=[((x+1)*width/2,(y+1)*height/2) for x,y,_,_ in positions]
    import math
    def edge_dist(px,py):
        ds=[]
        for (ax,ay),(bx,by) in ((tri[0],tri[1]),(tri[1],tri[2]),(tri[2],tri[0])):
            ds.append(abs((bx-ax)*(ay-py)-(ax-px)*(by-ay))/math.hypot(bx-ax,by-ay))
        return min(ds)
    out={}
    for y in range(height):
        for x in range(width):
            px,py=x+.5,y+.5;w=bary(px,py,tri)
            if edge_dist(px,py)<margin:continue
            if min(w)>=0:out[(x,y)]=tuple(round(255*sum(w[k]*colors[k][c] for k in range(3))) for c in range(4))
            else:out[(x,y)]=tuple(round(255*v) for v in clear)
    return out

def render_triangle(ctx,emit,name,positions,colors,out_dir,width=256,height=256,clear=(0.,0.,1.,1.),tolerance=1):
    layout_gate()
    d=Device(ctx,emit,name);result=dict(name=name,width=width,height=height)
    try:
        fmt=37  # VK_FORMAT_R8G8B8A8_UNORM
        create_image=d.fn('vkCreateImage',I,P,C.POINTER(ImageCreateInfo),P,C.POINTER(Q))
        destroy_image=d.fn('vkDestroyImage',None,P,Q,P)
        image=Q();ii=ImageCreateInfo(sType=14,imageType=1,format=fmt,extent=Extent3D(width,height,1),mipLevels=1,arrayLayers=1,samples=1,tiling=0,usage=0x10|0x1,initialLayout=0)
        d.check('vkCreateImage',create_image(d.handle,C.byref(ii),None,C.byref(image)));require(image.value,'null image')
        d.own('image',image,lambda:destroy_image(d.handle,image,None));pos=len(d.objects)-1
        req=MemoryRequirements();d.fn('vkGetImageMemoryRequirements',None,P,Q,C.POINTER(MemoryRequirements))(d.handle,image,C.byref(req))
        emit('image_requirements',name=name,size=req.size,alignment=req.alignment,memory_type_bits=hex(req.memoryTypeBits))
        mem,_,mi=d.memory(req,False,pos)
        d.check('vkBindImageMemory',d.fn('vkBindImageMemory',I,P,Q,Q,Q)(d.handle,image,mem,0))
        view=Q();vi=ImageViewCreateInfo(sType=15,image=image.value,viewType=1,format=fmt,subresourceRange=SubresourceRange(1,0,1,0,1))
        d.check('vkCreateImageView',d.fn('vkCreateImageView',I,P,C.POINTER(ImageViewCreateInfo),P,C.POINTER(Q))(d.handle,C.byref(vi),None,C.byref(view)))
        dv=d.fn('vkDestroyImageView',None,P,Q,P);d.own('image_view',view,lambda:dv(d.handle,view,None))
        att=AttachmentDescription(format=fmt,samples=1,loadOp=1,storeOp=0,stencilLoadOp=2,stencilStoreOp=1,initialLayout=0,finalLayout=6)
        ref=AttachmentReference(0,2)
        sub=SubpassDescription(pipelineBindPoint=0,colorAttachmentCount=1,pColorAttachments=C.pointer(ref))
        deps=(SubpassDependency*2)(SubpassDependency(0xffffffff,0,0x400,0x400,0,0x100,0),SubpassDependency(0,0xffffffff,0x400,0x1000,0x100,0x800,0))
        rp=Q();ri=RenderPassCreateInfo(sType=38,attachmentCount=1,pAttachments=C.pointer(att),subpassCount=1,pSubpasses=C.pointer(sub),dependencyCount=2,pDependencies=deps)
        d.check('vkCreateRenderPass',d.fn('vkCreateRenderPass',I,P,C.POINTER(RenderPassCreateInfo),P,C.POINTER(Q))(d.handle,C.byref(ri),None,C.byref(rp)))
        drp=d.fn('vkDestroyRenderPass',None,P,Q,P);d.own('render_pass',rp,lambda:drp(d.handle,rp,None))
        fb=Q();views=(Q*1)(view.value);fi=FramebufferCreateInfo(sType=37,renderPass=rp.value,attachmentCount=1,pAttachments=views,width=width,height=height,layers=1)
        d.check('vkCreateFramebuffer',d.fn('vkCreateFramebuffer',I,P,C.POINTER(FramebufferCreateInfo),P,C.POINTER(Q))(d.handle,C.byref(fi),None,C.byref(fb)))
        dfb=d.fn('vkDestroyFramebuffer',None,P,Q,P);d.own('framebuffer',fb,lambda:dfb(d.handle,fb,None))
        vs=spirv_asm.vertex_triangle(positions,colors);fs=spirv_asm.fragment_passthrough()
        modules=[]
        dsm=d.fn('vkDestroyShaderModule',None,P,Q,P)
        for stage,code in (('vertex',vs),('fragment',fs)):
            buf=C.create_string_buffer(code,len(code));sm=Q()
            si=ShaderModuleCreateInfo(sType=16,codeSize=len(code),pCode=C.cast(buf,P))
            d.check('vkCreateShaderModule',d.fn('vkCreateShaderModule',I,P,C.POINTER(ShaderModuleCreateInfo),P,C.POINTER(Q))(d.handle,C.byref(si),None,C.byref(sm)))
            emit('shader_module',name=name,stage=stage,spirv_bytes=len(code),present=bool(sm.value))
            d.own('shader_module',sm,(lambda h:lambda:dsm(d.handle,h,None))(sm));modules.append(sm)
        layout=Q();li=PipelineLayoutCreateInfo(sType=30)
        d.check('vkCreatePipelineLayout',d.fn('vkCreatePipelineLayout',I,P,C.POINTER(PipelineLayoutCreateInfo),P,C.POINTER(Q))(d.handle,C.byref(li),None,C.byref(layout)))
        dpl=d.fn('vkDestroyPipelineLayout',None,P,Q,P);d.own('pipeline_layout',layout,lambda:dpl(d.handle,layout,None))
        stages=(ShaderStageCreateInfo*2)(ShaderStageCreateInfo(sType=18,stage=1,module=modules[0].value,pName=b'main'),ShaderStageCreateInfo(sType=18,stage=0x10,module=modules[1].value,pName=b'main'))
        vin=VertexInputStateCreateInfo(sType=19);ia=InputAssemblyStateCreateInfo(sType=20,topology=3)
        vp=Viewport(0,0,width,height,0,1);sc=Rect2D(0,0,width,height)
        vps=ViewportStateCreateInfo(sType=22,viewportCount=1,pViewports=C.pointer(vp),scissorCount=1,pScissors=C.pointer(sc))
        rs=RasterizationStateCreateInfo(sType=23,polygonMode=0,cullMode=0,frontFace=0,lineWidth=1.0)
        ms=MultisampleStateCreateInfo(sType=24,rasterizationSamples=1)
        cba=ColorBlendAttachmentState(colorWriteMask=0xf);cb=ColorBlendStateCreateInfo(sType=26,attachmentCount=1,pAttachments=C.pointer(cba))
        gp=GraphicsPipelineCreateInfo(sType=28,stageCount=2,pStages=stages,pVertexInputState=C.pointer(vin),pInputAssemblyState=C.pointer(ia),pViewportState=C.pointer(vps),pRasterizationState=C.pointer(rs),pMultisampleState=C.pointer(ms),pColorBlendState=C.pointer(cb),layout=layout.value,renderPass=rp.value,subpass=0,basePipelineIndex=-1)
        pipe=Q();t0=time.monotonic()
        rc=d.fn('vkCreateGraphicsPipelines',I,P,Q,U,C.POINTER(GraphicsPipelineCreateInfo),P,C.POINTER(Q))(d.handle,0,1,C.byref(gp),None,C.byref(pipe))
        result['pipeline_ms']=round((time.monotonic()-t0)*1e3,2)
        d.check('vkCreateGraphicsPipelines',rc,pipeline_present=bool(pipe.value),compile_ms=result['pipeline_ms'])
        dp=d.fn('vkDestroyPipeline',None,P,Q,P);d.own('pipeline',pipe,lambda:dp(d.handle,pipe,None))
        size=width*height*4
        rb,_,rptr,_=d.buffer(size,0x2,True);C.memset(rptr,0x5a,size)
        cmd,fence=d.commands();d.begin(cmd)
        clr=ClearValue((F*4)(*clear))
        rbi=RenderPassBeginInfo(sType=43,renderPass=rp.value,framebuffer=fb.value,renderArea=Rect2D(0,0,width,height),clearValueCount=1,pClearValues=C.pointer(clr))
        d.fn('vkCmdBeginRenderPass',None,P,C.POINTER(RenderPassBeginInfo),U)(cmd,C.byref(rbi),0)
        d.fn('vkCmdBindPipeline',None,P,U,Q)(cmd,0,pipe)
        d.fn('vkCmdDraw',None,P,U,U,U,U)(cmd,3,1,0,0)
        d.fn('vkCmdEndRenderPass',None,P)(cmd)
        region=BufferImageCopy(0,0,0,SubresourceLayers(1,0,0,1),Offset3D(0,0,0),Extent3D(width,height,1))
        d.fn('vkCmdCopyImageToBuffer',None,P,Q,U,Q,U,C.POINTER(BufferImageCopy))(cmd,image,6,rb,1,C.byref(region))
        d.barrier(cmd,0x1000,0x4000,0x1000,0x2000)
        emit('draw_submit_enter',name=name,width=width,height=height,image_memory_type=mi)
        result['gpu_ms']=round(d.submit(cmd,fence)*1e3,3)
        pixels=C.string_at(rptr,size)
        exp=expected_pixels(width,height,positions,colors,clear)
        inside=outside=bad_in=bad_out=0;first=None
        for (x,y),want in exp.items():
            o=(y*width+x)*4;got=pixels[o:o+4]
            good=all(abs(got[c]-want[c])<=tolerance for c in range(4))
            is_clear=want==tuple(round(255*v) for v in clear)
            if is_clear:outside+=1;bad_out+=not good
            else:inside+=1;bad_in+=not good
            if not good and first is None:first=dict(x=x,y=y,got=list(got),want=list(want))
        untouched=pixels.count(b'\x5a\x5a\x5a\x5a')
        png=Path(out_dir)/(name+'.png');write_png(png,width,height,pixels)
        result.update(inside_checked=inside,outside_checked=outside,inside_bad=bad_in,outside_bad=bad_out,first_mismatch=first,
                      sentinel_pixels=untouched,png=str(png),center=list(pixels[((height//2)*width+width//2)*4:][:4]),
                      corner=list(pixels[:4]),passed=bad_in==0 and bad_out==0 and inside>0 and outside>0 and untouched==0)
        result['destroy_order']=d.close()
    except Uncertain:raise
    except Exception:
        if d.handle.value:
            try:d.close()
            except Uncertain:raise
            except Exception as exc:emit('render_cleanup_error',name=name,reason=str(exc))
        raise
    emit('render_result',**result)
    return result

TRI=[(0.,-.75,0.,1.),(.75,.75,0.,1.),(-.75,.75,0.,1.)]
def run_graphics(ctx,emit,out_dir):
    os.makedirs(out_dir,exist_ok=True)
    results=[]
    results.append(render_triangle(ctx,emit,'triangle_solid',TRI,[(1.,0.,0.,1.)]*3,out_dir))
    if results[-1]['passed']:
        results.append(render_triangle(ctx,emit,'triangle_interpolated',TRI,[(1.,0.,0.,1.),(0.,1.,0.,1.),(0.,0.,1.,1.)],out_dir,clear=(0.,0.,0.,1.),tolerance=2))
    if all(r['passed'] for r in results):
        results.append(render_cube(ctx,emit,'cube_depth',out_dir))
    if all(r['passed'] for r in results):
        results.append(textured_quad(ctx,emit,out_dir))
    if all(r['passed'] for r in results):
        results.append(instanced_lit_indirect(ctx,emit,out_dir))
    results.append(compute_spec_cache(ctx,emit,out_dir))
    results.append(pbr_materials(ctx,emit,out_dir))
    try:
        results+=with_vulkan13(ctx,emit,lambda c13:[timeline_semaphores(c13,emit,out_dir),dynamic_rendering_triangle(c13,emit,out_dir)])
    except ValueError as exc:
        emit('vk13_refused',reason=str(exc));results.append(dict(name='vulkan13',passed=False,reason=str(exc)))
    emit('graphics_summary',passed=[r['name'] for r in results if r['passed']],failed=[r['name'] for r in results if not r['passed']])
    return all(r['passed'] for r in results)

def make_ctx(resolve,instance,physical,mapped,abi):
    from elf_first_exec import VkQueueFamilyProperties,VkPhysicalDeviceMemoryProperties,select_probe_queue
    getq=C.CFUNCTYPE(None,P,C.POINTER(U),C.POINTER(VkQueueFamilyProperties))(resolve(instance,'vkGetPhysicalDeviceQueueFamilyProperties'))
    n=U();getq(physical,C.byref(n),None);require(1<=n.value<=64,'queue family count')
    fam=(VkQueueFamilyProperties*n.value)();getq(physical,C.byref(n),fam)
    # Graphics gates need a GRAPHICS queue explicitly (bit 0).
    family=next((i for i,q in enumerate(fam[:n.value]) if q.queueCount and q.queueFlags&1),None)
    require(family is not None,'no graphics queue family')
    mem=VkPhysicalDeviceMemoryProperties()
    C.CFUNCTYPE(None,P,C.POINTER(VkPhysicalDeviceMemoryProperties))(resolve(instance,'vkGetPhysicalDeviceMemoryProperties'))(physical,C.byref(mem))
    return dict(resolve=resolve,instance=instance,physical=physical,mapped=mapped,abi=abi,family=family,memory=mem,results={})

def run_stage144(resolve,instance,physical,mapped,abi,emit,cycles=0,graphics=False,out_dir='render-out',latency=0):
    ctx=make_ctx(resolve,instance,physical,mapped,abi)
    ok=True
    try:
        if latency:ok=event_latency(ctx,emit,latency)['passed'] and ok
        if graphics:ok=run_graphics(ctx,emit,out_dir) and ok
        if cycles:ok=run_cycles(ctx,emit,cycles)['verified']==cycles and ok
    except Uncertain as exc:
        # Never free or reuse possibly in-flight objects. The supervising
        # parent recovers by starting a fresh worker process.
        emit('stage144_uncertain',reason=str(exc),vk_results=ctx['results'])
        os._exit(3)
    except (ValueError,OSError) as exc:
        emit('stage144_refused',reason=str(exc),vk_results=ctx['results'])
        return False
    except Exception as exc:
        import traceback
        emit('stage144_error',reason=repr(exc),trace=traceback.format_exc()[-2000:],vk_results=ctx['results'])
        return False
    emit('stage144_vk_results',vk_results=ctx['results'])
    return ok

# Stage 144b: indexed cube with vertex input, UBO descriptor set, push
# constants and a D32 depth attachment.
VertexBinding=S('VertexBinding',[('binding',U),('stride',U),('inputRate',U)])
VertexAttribute=S('VertexAttribute',[('location',U),('binding',U),('format',U),('offset',U)])
DescriptorSetLayoutBinding=S('DescriptorSetLayoutBinding',[('binding',U),('descriptorType',U),('descriptorCount',U),('stageFlags',U),('pImmutableSamplers',P)])
DescriptorSetLayoutCreateInfo=S('DescriptorSetLayoutCreateInfo',[('sType',U),('pNext',P),('flags',U),('bindingCount',U),('pBindings',C.POINTER(DescriptorSetLayoutBinding))])
PushConstantRange=S('PushConstantRange',[('stageFlags',U),('offset',U),('size',U)])
DescriptorPoolSize=S('DescriptorPoolSize',[('type',U),('descriptorCount',U)])
DescriptorPoolCreateInfo=S('DescriptorPoolCreateInfo',[('sType',U),('pNext',P),('flags',U),('maxSets',U),('poolSizeCount',U),('pPoolSizes',C.POINTER(DescriptorPoolSize))])
DescriptorSetAllocateInfo=S('DescriptorSetAllocateInfo',[('sType',U),('pNext',P),('descriptorPool',Q),('descriptorSetCount',U),('pSetLayouts',C.POINTER(Q))])
DescriptorBufferInfo=S('DescriptorBufferInfo',[('buffer',Q),('offset',Q),('range',Q)])
WriteDescriptorSet=S('WriteDescriptorSet',[('sType',U),('pNext',P),('dstSet',Q),('dstBinding',U),('dstArrayElement',U),('descriptorCount',U),('descriptorType',U),('pImageInfo',P),('pBufferInfo',C.POINTER(DescriptorBufferInfo)),('pTexelBufferView',P)])
StencilOpState=S('StencilOpState',[(n,U) for n in ('failOp','passOp','depthFailOp','compareOp','compareMask','writeMask','reference')])
DepthStencilStateCreateInfo=S('DepthStencilStateCreateInfo',[('sType',U),('pNext',P),('flags',U),('depthTestEnable',U),('depthWriteEnable',U),('depthCompareOp',U),('depthBoundsTestEnable',U),('stencilTestEnable',U),('front',StencilOpState),('back',StencilOpState),('minDepthBounds',F),('maxDepthBounds',F)])
LAYOUTS.update({VertexBinding:12,VertexAttribute:16,DescriptorSetLayoutBinding:24,DescriptorSetLayoutCreateInfo:32,PushConstantRange:12,
    DescriptorPoolSize:8,DescriptorPoolCreateInfo:40,DescriptorSetAllocateInfo:40,DescriptorBufferInfo:24,WriteDescriptorSet:64,
    StencilOpState:28,DepthStencilStateCreateInfo:104})

def mat_mul(a,b):return [[sum(a[i][k]*b[k][j] for k in range(4)) for j in range(4)] for i in range(4)]
def perspective(fovy,aspect,near,far):
    import math;f=1/math.tan(fovy/2)
    # Vulkan clip: y down, depth 0..1.
    return [[f/aspect,0,0,0],[0,-f,0,0],[0,0,far/(near-far),near*far/(near-far)],[0,0,-1,0]]
def rot_y(a):
    import math;c,s=math.cos(a),math.sin(a);return [[c,0,s,0],[0,1,0,0],[-s,0,c,0],[0,0,0,1]]
def rot_x(a):
    import math;c,s=math.cos(a),math.sin(a);return [[1,0,0,0],[0,c,-s,0],[0,s,c,0],[0,0,0,1]]
def translate(x,y,z):return [[1,0,0,x],[0,1,0,y],[0,0,1,z],[0,0,0,1]]
FACES=[((0,0,1),(1.,0.,0.)),((0,0,-1),(0.,1.,0.)),((1,0,0),(0.,0.,1.)),((-1,0,0),(1.,1.,0.)),((0,1,0),(1.,0.,1.)),((0,-1,0),(0.,1.,1.))]
def cube_mesh():
    verts=[];idx=[]
    for n,col in FACES:
        n=list(n);a=[i for i in range(3) if n[i]==0]
        quad=[]
        for su,sv in ((-1,-1),(1,-1),(1,1),(-1,1)):
            p=[0.,0.,0.]
            for i in range(3):p[i]=float(n[i])
            p[a[0]]=float(su);p[a[1]]=float(sv)
            quad.append(p)
        base=len(verts)
        for p in quad:verts.append((p,col))
        idx+=[base,base+1,base+2,base,base+2,base+3]
    return verts,idx
def project(mvp,p,w,h):
    v=[sum(mvp[i][k]*(p[k] if k<3 else 1.) for k in range(4)) for i in range(4)]
    x,y,z=v[0]/v[3],v[1]/v[3],v[2]/v[3]
    return ((x+1)*w/2,(y+1)*h/2,z)
def cube_oracle(mvp,tint,width,height,clear=(0.,0.,0.,1.),margin=1.5):
    import math
    verts,idx=cube_mesh();tris=[]
    for t in range(0,len(idx),3):
        pts=[project(mvp,verts[idx[t+k]][0],width,height) for k in range(3)]
        tris.append((pts,verts[idx[t]][1]))
    out={}
    for y in range(height):
        for x in range(width):
            px,py=x+.5,y+.5;best=None;near_edge=False
            for pts,col in tris:
                (x0,y0,z0),(x1,y1,z1),(x2,y2,z2)=pts
                den=(y1-y2)*(x0-x2)+(x2-x1)*(y0-y2)
                if abs(den)<1e-9:continue
                a=((y1-y2)*(px-x2)+(x2-x1)*(py-y2))/den;b=((y2-y0)*(px-x2)+(x0-x2)*(py-y2))/den;c=1-a-b
                for (ax,ay,_),(bx,by,_) in ((pts[0],pts[1]),(pts[1],pts[2]),(pts[2],pts[0])):
                    L=math.hypot(bx-ax,by-ay)
                    if L and abs((bx-ax)*(ay-py)-(ax-px)*(by-ay))/L<margin and min(a,b,c)>-0.2:near_edge=True
                if min(a,b,c)<0:continue
                z=a*z0+b*z1+c*z2
                if 0<=z<=1 and (best is None or z<best[0]):best=(z,col)
            if near_edge:continue
            if best is None:out[(x,y)]=tuple(round(255*v) for v in clear)
            else:out[(x,y)]=tuple(round(255*best[1][k]*tint[k]) for k in range(3))+(round(255*tint[3]),)
    return out

def render_cube(ctx,emit,name,out_dir,width=256,height=256,tint=(1.,.6,1.,1.),angle=(0.6,0.75)):
    layout_gate()
    d=Device(ctx,emit,name);result=dict(name=name,width=width,height=height)
    try:
        def image(fmt,usage,aspect,label):
            ci=d.fn('vkCreateImage',I,P,C.POINTER(ImageCreateInfo),P,C.POINTER(Q));di=d.fn('vkDestroyImage',None,P,Q,P)
            img=Q();ii=ImageCreateInfo(sType=14,imageType=1,format=fmt,extent=Extent3D(width,height,1),mipLevels=1,arrayLayers=1,samples=1,tiling=0,usage=usage,initialLayout=0)
            d.check('vkCreateImage',ci(d.handle,C.byref(ii),None,C.byref(img)));require(img.value,'null image')
            d.own('image',img,lambda:di(d.handle,img,None));pos=len(d.objects)-1
            req=MemoryRequirements();d.fn('vkGetImageMemoryRequirements',None,P,Q,C.POINTER(MemoryRequirements))(d.handle,img,C.byref(req))
            emit('image_requirements',name=name,image=label,size=req.size,alignment=req.alignment,memory_type_bits=hex(req.memoryTypeBits))
            mem,_,_=d.memory(req,False,pos)
            d.check('vkBindImageMemory',d.fn('vkBindImageMemory',I,P,Q,Q,Q)(d.handle,img,mem,0))
            view=Q();vi=ImageViewCreateInfo(sType=15,image=img.value,viewType=1,format=fmt,subresourceRange=SubresourceRange(aspect,0,1,0,1))
            d.check('vkCreateImageView',d.fn('vkCreateImageView',I,P,C.POINTER(ImageViewCreateInfo),P,C.POINTER(Q))(d.handle,C.byref(vi),None,C.byref(view)))
            dv=d.fn('vkDestroyImageView',None,P,Q,P);d.own('image_view',view,lambda:dv(d.handle,view,None))
            return img,view
        color,cview=image(37,0x10|0x1,1,'color')
        depth,dview=image(126,0x20,2,'depth')
        atts=(AttachmentDescription*2)(AttachmentDescription(format=37,samples=1,loadOp=1,storeOp=0,stencilLoadOp=2,stencilStoreOp=1,initialLayout=0,finalLayout=6),
                                        AttachmentDescription(format=126,samples=1,loadOp=1,storeOp=1,stencilLoadOp=2,stencilStoreOp=1,initialLayout=0,finalLayout=3))
        cref=AttachmentReference(0,2);dref=AttachmentReference(1,3)
        sub=SubpassDescription(pipelineBindPoint=0,colorAttachmentCount=1,pColorAttachments=C.pointer(cref),pDepthStencilAttachment=C.cast(C.pointer(dref),P))
        deps=(SubpassDependency*2)(SubpassDependency(0xffffffff,0,0x400|0x100,0x400|0x100,0,0x100|0x400,0),SubpassDependency(0,0xffffffff,0x400,0x1000,0x100,0x800,0))
        rp=Q();ri=RenderPassCreateInfo(sType=38,attachmentCount=2,pAttachments=atts,subpassCount=1,pSubpasses=C.pointer(sub),dependencyCount=2,pDependencies=deps)
        d.check('vkCreateRenderPass',d.fn('vkCreateRenderPass',I,P,C.POINTER(RenderPassCreateInfo),P,C.POINTER(Q))(d.handle,C.byref(ri),None,C.byref(rp)))
        drp=d.fn('vkDestroyRenderPass',None,P,Q,P);d.own('render_pass',rp,lambda:drp(d.handle,rp,None))
        fb=Q();views=(Q*2)(cview.value,dview.value);fi=FramebufferCreateInfo(sType=37,renderPass=rp.value,attachmentCount=2,pAttachments=views,width=width,height=height,layers=1)
        d.check('vkCreateFramebuffer',d.fn('vkCreateFramebuffer',I,P,C.POINTER(FramebufferCreateInfo),P,C.POINTER(Q))(d.handle,C.byref(fi),None,C.byref(fb)))
        dfb=d.fn('vkDestroyFramebuffer',None,P,Q,P);d.own('framebuffer',fb,lambda:dfb(d.handle,fb,None))
        # Geometry, uniform buffer (std140 column-major mat4) and push constants.
        verts,idx=cube_mesh()
        vdata=b''.join(struct.pack('<6f',*p,*c) for p,c in verts);idata=struct.pack('<%dH'%len(idx),*idx)
        vb,_,vptr,_=d.buffer(len(vdata),0x80,True);C.memmove(vptr,vdata,len(vdata))
        ib,_,iptr,_=d.buffer(len(idata),0x40,True);C.memmove(iptr,idata,len(idata))
        mvp=mat_mul(perspective(0.9,width/height,0.5,10.),mat_mul(translate(0,0,-4.),mat_mul(rot_x(angle[0]),rot_y(angle[1]))))
        ubo=struct.pack('<16f',*[mvp[r][c] for c in range(4) for r in range(4)])
        ub,_,uptr,_=d.buffer(256,0x10,True);C.memmove(uptr,ubo,len(ubo))
        binding=DescriptorSetLayoutBinding(0,6,1,1,None)
        dsl=Q();li=DescriptorSetLayoutCreateInfo(sType=32,bindingCount=1,pBindings=C.pointer(binding))
        d.check('vkCreateDescriptorSetLayout',d.fn('vkCreateDescriptorSetLayout',I,P,C.POINTER(DescriptorSetLayoutCreateInfo),P,C.POINTER(Q))(d.handle,C.byref(li),None,C.byref(dsl)))
        ddsl=d.fn('vkDestroyDescriptorSetLayout',None,P,Q,P);d.own('set_layout',dsl,lambda:ddsl(d.handle,dsl,None))
        ps=DescriptorPoolSize(6,1);pool=Q();pi=DescriptorPoolCreateInfo(sType=33,maxSets=1,poolSizeCount=1,pPoolSizes=C.pointer(ps))
        d.check('vkCreateDescriptorPool',d.fn('vkCreateDescriptorPool',I,P,C.POINTER(DescriptorPoolCreateInfo),P,C.POINTER(Q))(d.handle,C.byref(pi),None,C.byref(pool)))
        ddp=d.fn('vkDestroyDescriptorPool',None,P,Q,P);d.own('descriptor_pool',pool,lambda:ddp(d.handle,pool,None))
        layouts=(Q*1)(dsl.value);dset=Q();ai=DescriptorSetAllocateInfo(sType=34,descriptorPool=pool.value,descriptorSetCount=1,pSetLayouts=layouts)
        d.check('vkAllocateDescriptorSets',d.fn('vkAllocateDescriptorSets',I,P,C.POINTER(DescriptorSetAllocateInfo),C.POINTER(Q))(d.handle,C.byref(ai),C.byref(dset)))
        bi=DescriptorBufferInfo(ub.value,0,64)
        wr=WriteDescriptorSet(sType=35,dstSet=dset.value,dstBinding=0,descriptorCount=1,descriptorType=6,pBufferInfo=C.pointer(bi))
        d.fn('vkUpdateDescriptorSets',None,P,U,C.POINTER(WriteDescriptorSet),U,P)(d.handle,1,C.byref(wr),0,None)
        pcr=PushConstantRange(1,0,16)
        layout=Q();pli=PipelineLayoutCreateInfo(sType=30,setLayoutCount=1,pSetLayouts=C.cast(layouts,P),pushConstantRangeCount=1,pPushConstantRanges=C.cast(C.pointer(pcr),P))
        d.check('vkCreatePipelineLayout',d.fn('vkCreatePipelineLayout',I,P,C.POINTER(PipelineLayoutCreateInfo),P,C.POINTER(Q))(d.handle,C.byref(pli),None,C.byref(layout)))
        dpl=d.fn('vkDestroyPipelineLayout',None,P,Q,P);d.own('pipeline_layout',layout,lambda:dpl(d.handle,layout,None))
        modules=[];dsm=d.fn('vkDestroyShaderModule',None,P,Q,P)
        for stage,code in (('vertex',spirv_asm.vertex_mvp_tint()),('fragment',spirv_asm.fragment_passthrough())):
            buf=C.create_string_buffer(code,len(code));sm=Q()
            si=ShaderModuleCreateInfo(sType=16,codeSize=len(code),pCode=C.cast(buf,P))
            d.check('vkCreateShaderModule',d.fn('vkCreateShaderModule',I,P,C.POINTER(ShaderModuleCreateInfo),P,C.POINTER(Q))(d.handle,C.byref(si),None,C.byref(sm)))
            d.own('shader_module',sm,(lambda h:lambda:dsm(d.handle,h,None))(sm));modules.append(sm)
        stages=(ShaderStageCreateInfo*2)(ShaderStageCreateInfo(sType=18,stage=1,module=modules[0].value,pName=b'main'),ShaderStageCreateInfo(sType=18,stage=0x10,module=modules[1].value,pName=b'main'))
        vbd=VertexBinding(0,24,0);vad=(VertexAttribute*2)(VertexAttribute(0,0,106,0),VertexAttribute(1,0,106,12))
        vin=VertexInputStateCreateInfo(sType=19,vertexBindingDescriptionCount=1,pVertexBindingDescriptions=C.cast(C.pointer(vbd),P),vertexAttributeDescriptionCount=2,pVertexAttributeDescriptions=C.cast(vad,P))
        ia=InputAssemblyStateCreateInfo(sType=20,topology=3)
        vp=Viewport(0,0,width,height,0,1);sc=Rect2D(0,0,width,height)
        vps=ViewportStateCreateInfo(sType=22,viewportCount=1,pViewports=C.pointer(vp),scissorCount=1,pScissors=C.pointer(sc))
        rs=RasterizationStateCreateInfo(sType=23,polygonMode=0,cullMode=0,frontFace=0,lineWidth=1.0)
        ms=MultisampleStateCreateInfo(sType=24,rasterizationSamples=1)
        ds=DepthStencilStateCreateInfo(sType=25,depthTestEnable=1,depthWriteEnable=1,depthCompareOp=1,maxDepthBounds=1.0)
        cba=ColorBlendAttachmentState(colorWriteMask=0xf);cb=ColorBlendStateCreateInfo(sType=26,attachmentCount=1,pAttachments=C.pointer(cba))
        gp=GraphicsPipelineCreateInfo(sType=28,stageCount=2,pStages=stages,pVertexInputState=C.pointer(vin),pInputAssemblyState=C.pointer(ia),pViewportState=C.pointer(vps),pRasterizationState=C.pointer(rs),pMultisampleState=C.pointer(ms),pDepthStencilState=C.cast(C.pointer(ds),P),pColorBlendState=C.pointer(cb),layout=layout.value,renderPass=rp.value,subpass=0,basePipelineIndex=-1)
        pipe=Q();t0=time.monotonic()
        rc=d.fn('vkCreateGraphicsPipelines',I,P,Q,U,C.POINTER(GraphicsPipelineCreateInfo),P,C.POINTER(Q))(d.handle,0,1,C.byref(gp),None,C.byref(pipe))
        result['pipeline_ms']=round((time.monotonic()-t0)*1e3,2)
        d.check('vkCreateGraphicsPipelines',rc,pipeline_present=bool(pipe.value),compile_ms=result['pipeline_ms'])
        dp=d.fn('vkDestroyPipeline',None,P,Q,P);d.own('pipeline',pipe,lambda:dp(d.handle,pipe,None))
        size=width*height*4
        rb,_,rptr,_=d.buffer(size,0x2,True);C.memset(rptr,0x5a,size)
        cmd,fence=d.commands();d.begin(cmd)
        clr=(ClearValue*2)(ClearValue((F*4)(0.,0.,0.,1.)),ClearValue((F*4)(1.,0.,0.,0.)))
        rbi=RenderPassBeginInfo(sType=43,renderPass=rp.value,framebuffer=fb.value,renderArea=Rect2D(0,0,width,height),clearValueCount=2,pClearValues=clr)
        d.fn('vkCmdBeginRenderPass',None,P,C.POINTER(RenderPassBeginInfo),U)(cmd,C.byref(rbi),0)
        d.fn('vkCmdBindPipeline',None,P,U,Q)(cmd,0,pipe)
        sets=(Q*1)(dset.value)
        d.fn('vkCmdBindDescriptorSets',None,P,U,Q,U,U,C.POINTER(Q),U,P)(cmd,0,layout,0,1,sets,0,None)
        tint_data=(F*4)(*tint)
        d.fn('vkCmdPushConstants',None,P,Q,U,U,U,P)(cmd,layout,1,0,16,C.cast(tint_data,P))
        vbs=(Q*1)(vb.value);offs=(Q*1)(0)
        d.fn('vkCmdBindVertexBuffers',None,P,U,U,C.POINTER(Q),C.POINTER(Q))(cmd,0,1,vbs,offs)
        d.fn('vkCmdBindIndexBuffer',None,P,Q,Q,U)(cmd,ib,0,0)
        d.fn('vkCmdDrawIndexed',None,P,U,U,U,I,U)(cmd,len(idx),1,0,0,0)
        d.fn('vkCmdEndRenderPass',None,P)(cmd)
        region=BufferImageCopy(0,0,0,SubresourceLayers(1,0,0,1),Offset3D(0,0,0),Extent3D(width,height,1))
        d.fn('vkCmdCopyImageToBuffer',None,P,Q,U,Q,U,C.POINTER(BufferImageCopy))(cmd,color,6,rb,1,C.byref(region))
        d.barrier(cmd,0x1000,0x4000,0x1000,0x2000)
        emit('draw_submit_enter',name=name,width=width,height=height,indices=len(idx))
        result['gpu_ms']=round(d.submit(cmd,fence)*1e3,3)
        pixels=C.string_at(rptr,size)
        exp=cube_oracle(mvp,tint,width,height)
        checked=bad=0;first=None;faces=set()
        for (x,y),want in exp.items():
            o=(y*width+x)*4;got=pixels[o:o+4];checked+=1
            if want!=(0,0,0,255):faces.add(want)
            if not all(abs(got[c]-want[c])<=1 for c in range(4)):
                bad+=1
                if first is None:first=dict(x=x,y=y,got=list(got),want=list(want))
        png=Path(out_dir)/(name+'.png');write_png(png,width,height,pixels)
        result.update(checked=checked,bad=bad,first_mismatch=first,visible_faces=len(faces),sentinel_pixels=pixels.count(b'\x5a\x5a\x5a\x5a'),png=str(png))
        result['passed']=bad==0 and len(faces)==3 and result['sentinel_pixels']==0
        result['destroy_order']=d.close()
    except Uncertain:raise
    except Exception:
        if d.handle.value:
            try:d.close()
            except Uncertain:raise
            except Exception as exc:emit('render_cleanup_error',name=name,reason=str(exc))
        raise
    emit('render_result',**result)
    return result

# Stage 144c: reusable offscreen scene builder.
SamplerCreateInfo=S('SamplerCreateInfo',[('sType',U),('pNext',P),('flags',U),('magFilter',U),('minFilter',U),('mipmapMode',U),('addressModeU',U),('addressModeV',U),('addressModeW',U),('mipLodBias',F),('anisotropyEnable',U),('maxAnisotropy',F),('compareEnable',U),('compareOp',U),('minLod',F),('maxLod',F),('borderColor',U),('unnormalizedCoordinates',U)])
DescriptorImageInfo=S('DescriptorImageInfo',[('sampler',Q),('imageView',Q),('imageLayout',U)])
LAYOUTS.update({SamplerCreateInfo:80,DescriptorImageInfo:24})

class Scene:
    def __init__(self,ctx,emit,name,width=256,height=256,depth=False):
        self.d=Device(ctx,emit,name);self.emit=emit;self.name=name;self.w=width;self.h=height;self.depth=depth
        self.result=dict(name=name,width=width,height=height)
    def create(self,kind,fn_create,info_type,info,destroy_name):
        d=self.d;h=Q()
        d.check(fn_create,d.fn(fn_create,I,P,C.POINTER(info_type),P,C.POINTER(Q))(d.handle,C.byref(info),None,C.byref(h)))
        require(h.value,'null '+kind)
        dfn=d.fn(destroy_name,None,P,Q,P);d.own(kind,h,lambda:dfn(d.handle,h,None))
        return h
    def image(self,fmt,usage,aspect,width=None,height=None,label='image'):
        d=self.d;w=width or self.w;h=height or self.h
        ii=ImageCreateInfo(sType=14,imageType=1,format=fmt,extent=Extent3D(w,h,1),mipLevels=1,arrayLayers=1,samples=1,tiling=0,usage=usage,initialLayout=0)
        img=self.create('image','vkCreateImage',ImageCreateInfo,ii,'vkDestroyImage');pos=len(d.objects)-1
        req=MemoryRequirements();d.fn('vkGetImageMemoryRequirements',None,P,Q,C.POINTER(MemoryRequirements))(d.handle,img,C.byref(req))
        self.emit('image_requirements',name=self.name,image=label,size=req.size,alignment=req.alignment,memory_type_bits=hex(req.memoryTypeBits))
        mem,_,_=d.memory(req,False,pos)
        d.check('vkBindImageMemory',d.fn('vkBindImageMemory',I,P,Q,Q,Q)(d.handle,img,mem,0))
        vi=ImageViewCreateInfo(sType=15,image=img.value,viewType=1,format=fmt,subresourceRange=SubresourceRange(aspect,0,1,0,1))
        view=self.create('image_view','vkCreateImageView',ImageViewCreateInfo,vi,'vkDestroyImageView')
        return img,view
    def target(self):
        self.color,self.cview=self.image(37,0x10|0x1,1,label='color')
        n=1;atts=[AttachmentDescription(format=37,samples=1,loadOp=1,storeOp=0,stencilLoadOp=2,stencilStoreOp=1,initialLayout=0,finalLayout=6)]
        views=[self.cview.value]
        if self.depth:
            self.dimg,self.dview=self.image(126,0x20,2,label='depth');views.append(self.dview.value);n=2
            atts.append(AttachmentDescription(format=126,samples=1,loadOp=1,storeOp=1,stencilLoadOp=2,stencilStoreOp=1,initialLayout=0,finalLayout=3))
        self._cref=AttachmentReference(0,2);self._dref=AttachmentReference(1,3)
        sub=SubpassDescription(pipelineBindPoint=0,colorAttachmentCount=1,pColorAttachments=C.pointer(self._cref),pDepthStencilAttachment=C.cast(C.pointer(self._dref),P) if self.depth else None)
        deps=(SubpassDependency*2)(SubpassDependency(0xffffffff,0,0x400|0x100,0x400|0x100,0,0x100|0x400,0),SubpassDependency(0,0xffffffff,0x400,0x1000,0x100,0x800,0))
        A=(AttachmentDescription*n)(*atts)
        ri=RenderPassCreateInfo(sType=38,attachmentCount=n,pAttachments=A,subpassCount=1,pSubpasses=C.pointer(sub),dependencyCount=2,pDependencies=deps)
        self.rp=self.create('render_pass','vkCreateRenderPass',RenderPassCreateInfo,ri,'vkDestroyRenderPass')
        V=(Q*n)(*views)
        fi=FramebufferCreateInfo(sType=37,renderPass=self.rp.value,attachmentCount=n,pAttachments=V,width=self.w,height=self.h,layers=1)
        self.fb=self.create('framebuffer','vkCreateFramebuffer',FramebufferCreateInfo,fi,'vkDestroyFramebuffer')
    def shader(self,code):
        buf=C.create_string_buffer(code,len(code))
        si=ShaderModuleCreateInfo(sType=16,codeSize=len(code),pCode=C.cast(buf,P))
        return self.create('shader_module','vkCreateShaderModule',ShaderModuleCreateInfo,si,'vkDestroyShaderModule')
    def set_layout(self,bindings):
        B=(DescriptorSetLayoutBinding*len(bindings))(*[DescriptorSetLayoutBinding(i,t,1,st,None) for i,(t,st) in enumerate(bindings)])
        li=DescriptorSetLayoutCreateInfo(sType=32,bindingCount=len(bindings),pBindings=B)
        return self.create('set_layout','vkCreateDescriptorSetLayout',DescriptorSetLayoutCreateInfo,li,'vkDestroyDescriptorSetLayout')
    def descriptor_set(self,layout,bindings):
        d=self.d;sizes=(DescriptorPoolSize*len(bindings))(*[DescriptorPoolSize(t,1) for t,_ in bindings])
        pi=DescriptorPoolCreateInfo(sType=33,maxSets=1,poolSizeCount=len(bindings),pPoolSizes=sizes)
        pool=self.create('descriptor_pool','vkCreateDescriptorPool',DescriptorPoolCreateInfo,pi,'vkDestroyDescriptorPool')
        L=(Q*1)(layout.value);ds=Q();ai=DescriptorSetAllocateInfo(sType=34,descriptorPool=pool.value,descriptorSetCount=1,pSetLayouts=L)
        d.check('vkAllocateDescriptorSets',d.fn('vkAllocateDescriptorSets',I,P,C.POINTER(DescriptorSetAllocateInfo),C.POINTER(Q))(d.handle,C.byref(ai),C.byref(ds)))
        return ds
    def write_buffer(self,ds,binding,dtype,buf,size):
        bi=DescriptorBufferInfo(buf.value,0,size)
        wr=WriteDescriptorSet(sType=35,dstSet=ds.value,dstBinding=binding,descriptorCount=1,descriptorType=dtype,pBufferInfo=C.pointer(bi))
        self.d.fn('vkUpdateDescriptorSets',None,P,U,C.POINTER(WriteDescriptorSet),U,P)(self.d.handle,1,C.byref(wr),0,None)
    def write_image(self,ds,binding,sampler,view):
        ii=DescriptorImageInfo(sampler.value,view.value,5)
        wr=WriteDescriptorSet(sType=35,dstSet=ds.value,dstBinding=binding,descriptorCount=1,descriptorType=1,pImageInfo=C.cast(C.pointer(ii),P))
        self.d.fn('vkUpdateDescriptorSets',None,P,U,C.POINTER(WriteDescriptorSet),U,P)(self.d.handle,1,C.byref(wr),0,None)
    def pipeline(self,vs,fs,set_layouts=(),push=0,vertex=None,topology=3,spec=None,cache=0):
        layouts=(Q*max(1,len(set_layouts)))(*[l.value for l in set_layouts])
        pcr=PushConstantRange(0x11,0,push)
        pli=PipelineLayoutCreateInfo(sType=30,setLayoutCount=len(set_layouts),pSetLayouts=C.cast(layouts,P) if set_layouts else None,
                                     pushConstantRangeCount=1 if push else 0,pPushConstantRanges=C.cast(C.pointer(pcr),P) if push else None)
        self.layout=self.create('pipeline_layout','vkCreatePipelineLayout',PipelineLayoutCreateInfo,pli,'vkDestroyPipelineLayout')
        mv,mf=self.shader(vs),self.shader(fs)
        stages=(ShaderStageCreateInfo*2)(ShaderStageCreateInfo(sType=18,stage=1,module=mv.value,pName=b'main',pSpecializationInfo=spec),
                                          ShaderStageCreateInfo(sType=18,stage=0x10,module=mf.value,pName=b'main'))
        keep=[]
        if vertex:
            # [(stride, rate, [(format, offset), ...]), ...]; locations are
            # numbered across bindings in order.
            vb=[];va=[];loc=0
            for b,(stride,rate,attrs) in enumerate(vertex):
                vb.append(VertexBinding(b,stride,rate))
                for f,o in attrs:va.append(VertexAttribute(loc,b,f,o));loc+=1
            vbd=(VertexBinding*len(vb))(*vb);vad=(VertexAttribute*len(va))(*va);keep+=[vbd,vad]
            vin=VertexInputStateCreateInfo(sType=19,vertexBindingDescriptionCount=len(vb),pVertexBindingDescriptions=C.cast(vbd,P),vertexAttributeDescriptionCount=len(va),pVertexAttributeDescriptions=C.cast(vad,P))
        else:vin=VertexInputStateCreateInfo(sType=19)
        ia=InputAssemblyStateCreateInfo(sType=20,topology=topology)
        vp=Viewport(0,0,self.w,self.h,0,1);sc=Rect2D(0,0,self.w,self.h)
        vps=ViewportStateCreateInfo(sType=22,viewportCount=1,pViewports=C.pointer(vp),scissorCount=1,pScissors=C.pointer(sc))
        rs=RasterizationStateCreateInfo(sType=23,polygonMode=0,cullMode=0,frontFace=0,lineWidth=1.0)
        ms=MultisampleStateCreateInfo(sType=24,rasterizationSamples=1)
        ds=DepthStencilStateCreateInfo(sType=25,depthTestEnable=1,depthWriteEnable=1,depthCompareOp=1,maxDepthBounds=1.0)
        cba=ColorBlendAttachmentState(colorWriteMask=0xf);cb=ColorBlendStateCreateInfo(sType=26,attachmentCount=1,pAttachments=C.pointer(cba))
        gp=GraphicsPipelineCreateInfo(sType=28,stageCount=2,pStages=stages,pVertexInputState=C.pointer(vin),pInputAssemblyState=C.pointer(ia),pViewportState=C.pointer(vps),
            pRasterizationState=C.pointer(rs),pMultisampleState=C.pointer(ms),pDepthStencilState=C.cast(C.pointer(ds),P) if self.depth else None,pColorBlendState=C.pointer(cb),
            layout=self.layout.value,renderPass=self.rp.value,subpass=0,basePipelineIndex=-1)
        d=self.d;pipe=Q();t0=time.monotonic()
        rc=d.fn('vkCreateGraphicsPipelines',I,P,Q,U,C.POINTER(GraphicsPipelineCreateInfo),P,C.POINTER(Q))(d.handle,cache,1,C.byref(gp),None,C.byref(pipe))
        ms_=round((time.monotonic()-t0)*1e3,2);self.result.setdefault('pipeline_ms',[]).append(ms_)
        d.check('vkCreateGraphicsPipelines',rc,pipeline_present=bool(pipe.value),compile_ms=ms_)
        dp=d.fn('vkDestroyPipeline',None,P,Q,P);d.own('pipeline',pipe,lambda:dp(d.handle,pipe,None))
        return pipe
    def image_barrier(self,cmd,image,old,new,src_access,dst_access,src_stage,dst_stage,aspect=1):
        b=ImageMemoryBarrier(sType=45,srcAccessMask=src_access,dstAccessMask=dst_access,oldLayout=old,newLayout=new,srcQueueFamilyIndex=0xffffffff,dstQueueFamilyIndex=0xffffffff,image=image.value,subresourceRange=SubresourceRange(aspect,0,1,0,1))
        self.d.fn('vkCmdPipelineBarrier',None,P,U,U,U,U,P,U,P,U,C.POINTER(ImageMemoryBarrier))(cmd,src_stage,dst_stage,0,0,None,0,None,1,C.byref(b))
    def begin_pass(self,cmd,clear=(0.,0.,0.,1.)):
        self.cmd=cmd
        self._clr=(ClearValue*2)(ClearValue((F*4)(*clear)),ClearValue((F*4)(1.,0.,0.,0.)))
        rbi=RenderPassBeginInfo(sType=43,renderPass=self.rp.value,framebuffer=self.fb.value,renderArea=Rect2D(0,0,self.w,self.h),clearValueCount=2 if self.depth else 1,pClearValues=self._clr)
        self.d.fn('vkCmdBeginRenderPass',None,P,C.POINTER(RenderPassBeginInfo),U)(cmd,C.byref(rbi),0)
    def end_and_read(self,cmd,fence):
        d=self.d
        d.fn('vkCmdEndRenderPass',None,P)(cmd)
        size=self.w*self.h*4;rb,_,rptr,_=d.buffer(size,0x2,True);C.memset(rptr,0x5a,size)
        region=BufferImageCopy(0,0,0,SubresourceLayers(1,0,0,1),Offset3D(0,0,0),Extent3D(self.w,self.h,1))
        d.fn('vkCmdCopyImageToBuffer',None,P,Q,U,Q,U,C.POINTER(BufferImageCopy))(cmd,self.color,6,rb,1,C.byref(region))
        d.barrier(cmd,0x1000,0x4000,0x1000,0x2000)
        self.emit('draw_submit_enter',name=self.name,width=self.w,height=self.h)
        self.result['gpu_ms']=round(d.submit(cmd,fence)*1e3,3)
        return C.string_at(rptr,size)
    def verify(self,pixels,expected,tolerance=1,extra_ok=True):
        bad=0;first=None
        for (x,y),want in expected.items():
            o=(y*self.w+x)*4;got=pixels[o:o+4]
            if not all(abs(got[c]-want[c])<=tolerance for c in range(4)):
                bad+=1
                if first is None:first=dict(x=x,y=y,got=list(got),want=list(want))
        png=Path(self.out_dir)/(self.name+'.png');write_png(png,self.w,self.h,pixels)
        sentinel=pixels.count(b'\x5a\x5a\x5a\x5a')
        self.result.update(checked=len(expected),bad=bad,first_mismatch=first,sentinel_pixels=sentinel,png=str(png),passed=bad==0 and sentinel==0 and bool(expected) and extra_ok)
    def run(self,body,out_dir):
        self.out_dir=out_dir
        try:
            body(self)
            self.result['destroy_order']=self.d.close()
        except Uncertain:raise
        except Exception:
            if self.d.handle.value:
                try:self.d.close()
                except Uncertain:raise
                except Exception as exc:self.emit('render_cleanup_error',name=self.name,reason=str(exc))
            raise
        self.emit('render_result',**self.result)
        return self.result

def checker_texels(n=8):
    pal=[(255,0,0,255),(0,255,0,255),(0,0,255,255),(255,255,0,255),(255,0,255,255),(0,255,255,255),(255,255,255,255),(255,128,0,255)]
    return [[pal[(x//n+2*(y//n)+(x*y)//(n*n))%len(pal)] for x in range(64)] for y in range(64)]

def textured_quad(ctx,emit,out_dir):
    def body(s):
        d=s.d;s.target()
        tex=checker_texels();T=64
        data=bytes(c for row in tex for px in row for c in px)
        timg,tview=s.image(37,0x4|0x2,1,T,T,label='texture')
        stg,_,sptr,_=d.buffer(len(data),0x1,True);C.memmove(sptr,data,len(data))
        smp=s.create('sampler','vkCreateSampler',SamplerCreateInfo,SamplerCreateInfo(sType=31,magFilter=0,minFilter=0,mipmapMode=0,addressModeU=2,addressModeV=2,addressModeW=2,maxLod=0.),'vkDestroySampler')
        lay=s.set_layout([(1,0x10)]);ds=s.descriptor_set(lay,[(1,0x10)]);s.write_image(ds,0,smp,tview)
        rect=(-.5,-.5,.5,.5)
        pipe=s.pipeline(spirv_asm.vertex_quad_uv(rect),spirv_asm.fragment_texture(),set_layouts=[lay])
        cmd,fence=d.commands();d.begin(cmd)
        # Upload: UNDEFINED -> TRANSFER_DST, copy, -> SHADER_READ_ONLY.
        s.image_barrier(cmd,timg,0,7,0,0x1000,0x1,0x1000)
        region=BufferImageCopy(0,0,0,SubresourceLayers(1,0,0,1),Offset3D(0,0,0),Extent3D(T,T,1))
        d.fn('vkCmdCopyBufferToImage',None,P,Q,Q,U,U,C.POINTER(BufferImageCopy))(cmd,stg,timg,7,1,C.byref(region))
        s.image_barrier(cmd,timg,7,5,0x1000,0x20,0x1000,0x80)
        s.begin_pass(cmd,(0.,0.,0.,1.))
        d.fn('vkCmdBindPipeline',None,P,U,Q)(cmd,0,pipe)
        sets=(Q*1)(ds.value);d.fn('vkCmdBindDescriptorSets',None,P,U,Q,U,U,C.POINTER(Q),U,P)(cmd,0,s.layout,0,1,sets,0,None)
        d.fn('vkCmdDraw',None,P,U,U,U,U)(cmd,6,1,0,0)
        px=s.end_and_read(cmd,fence)
        exp={}
        x0=int((rect[0]+1)*s.w/2);x1=int((rect[2]+1)*s.w/2);y0=int((rect[1]+1)*s.h/2);y1=int((rect[3]+1)*s.h/2)
        for y in range(s.h):
            for x in range(s.w):
                if x0<=x<x1 and y0<=y<y1:
                    u=(x+.5-x0)/(x1-x0);v=(y+.5-y0)/(y1-y0);exp[(x,y)]=tex[int(v*T)][int(u*T)]
                elif x<x0-1 or x>x1 or y<y0-1 or y>y1:exp[(x,y)]=(0,0,0,255)
        s.verify(px,exp)
    s=Scene(ctx,emit,'quad_textured');return s.run(body,out_dir)


INSTANCES=[((-1.1,0.,-0.6),(1.,.2,.2)),((1.1,0.,-0.6),(.2,1.,.2)),((-1.1,0.,1.4),(.2,.4,1.)),((1.1,0.,1.4),(1.,1.,.2))]
LIGHT=(0.3,-0.8,0.52)
def lit_oracle(vp,width,height,margin=1.5):
    import math
    verts,idx=cube_mesh();L=LIGHT;n=math.sqrt(sum(c*c for c in L));L=[c/n for c in L]
    tris=[]
    for off,col in INSTANCES:
        for t in range(0,len(idx),3):
            pts=[project(vp,[0.5*verts[idx[t+k]][0][i]+off[i] for i in range(3)],width,height) for k in range(3)]
            nrm=FACE_NORMALS[idx[t]//4]
            k=0.25+0.75*max(sum(nrm[i]*L[i] for i in range(3)),0.)
            tris.append((pts,tuple(round(255*min(1.,c*k)) for c in col)+(255,)))
    out={}
    for y in range(height):
        for x in range(width):
            px,py=x+.5,y+.5;best=None;near=False
            for pts,col in tris:
                (x0,y0,z0),(x1,y1,z1),(x2,y2,z2)=pts
                den=(y1-y2)*(x0-x2)+(x2-x1)*(y0-y2)
                if abs(den)<1e-9:continue
                a=((y1-y2)*(px-x2)+(x2-x1)*(py-y2))/den;b=((y2-y0)*(px-x2)+(x0-x2)*(py-y2))/den;c=1-a-b
                if min(a,b,c)<-0.2:continue
                for (ax,ay,_),(bx,by,_) in ((pts[0],pts[1]),(pts[1],pts[2]),(pts[2],pts[0])):
                    Ln=math.hypot(bx-ax,by-ay)
                    if Ln and abs((bx-ax)*(ay-py)-(ax-px)*(by-ay))/Ln<margin:near=True
                if min(a,b,c)<0:continue
                z=a*z0+b*z1+c*z2
                if 0<=z<=1 and (best is None or z<best[0]):best=(z,col)
            if near:continue
            out[(x,y)]=best[1] if best else (0,0,0,255)
    return out
FACE_NORMALS=[n for n,_ in FACES]

def instanced_lit_indirect(ctx,emit,out_dir):
    """Lit cubes: per-vertex position/normal, per-instance offset/color,
    UBO view-projection and light, two vkCmdDrawIndexedIndirect calls of two
    instances each (multiple draw calls, instancing, indirect)."""
    def body(s):
        d=s.d;s.target()
        verts,idx=cube_mesh()
        vdata=b''.join(struct.pack('<6f',*[0.5*c for c in p],*FACE_NORMALS[i//4]) for i,(p,_) in enumerate(verts))
        idata=struct.pack('<%dH'%len(idx),*idx)
        inst=b''.join(struct.pack('<6f',*o,*c) for o,c in INSTANCES)
        vb,_,vp_,_=d.buffer(len(vdata),0x80,True);C.memmove(vp_,vdata,len(vdata))
        ib,_,ip_,_=d.buffer(len(idata),0x40,True);C.memmove(ip_,idata,len(idata))
        nb,_,np_,_=d.buffer(len(inst),0x80,True);C.memmove(np_,inst,len(inst))
        cmds=struct.pack('<IIIiI',len(idx),2,0,0,0)+struct.pack('<IIIiI',len(idx),2,0,0,2)
        xb,_,xp_,_=d.buffer(len(cmds),0x100,True);C.memmove(xp_,cmds,len(cmds))
        vp=mat_mul(perspective(0.9,s.w/s.h,0.5,20.),mat_mul(translate(0,0.2,-5.),mat_mul(rot_x(0.55),rot_y(0.5))))
        ubo=struct.pack('<16f',*[vp[r][c] for c in range(4) for r in range(4)])+struct.pack('<4f',*LIGHT,0.)
        import math;n=math.sqrt(sum(c*c for c in LIGHT));ubo=ubo[:64]+struct.pack('<4f',*[c/n for c in LIGHT],0.)
        ub,_,up_,_=d.buffer(256,0x10,True);C.memmove(up_,ubo,len(ubo))
        lay=s.set_layout([(6,1)]);ds=s.descriptor_set(lay,[(6,1)]);s.write_buffer(ds,0,6,ub,80)
        pipe=s.pipeline(spirv_asm.vertex_instanced_lit(),spirv_asm.fragment_passthrough(),set_layouts=[lay],
                        vertex=[(24,0,[(106,0),(106,12)]),(24,1,[(106,0),(106,12)])])
        cmd,fence=d.commands();d.begin(cmd);s.begin_pass(cmd)
        d.fn('vkCmdBindPipeline',None,P,U,Q)(cmd,0,pipe)
        sets=(Q*1)(ds.value);d.fn('vkCmdBindDescriptorSets',None,P,U,Q,U,U,C.POINTER(Q),U,P)(cmd,0,s.layout,0,1,sets,0,None)
        bufs=(Q*2)(vb.value,nb.value);offs=(Q*2)(0,0)
        d.fn('vkCmdBindVertexBuffers',None,P,U,U,C.POINTER(Q),C.POINTER(Q))(cmd,0,2,bufs,offs)
        d.fn('vkCmdBindIndexBuffer',None,P,Q,Q,U)(cmd,ib,0,0)
        indirect=d.fn('vkCmdDrawIndexedIndirect',None,P,Q,Q,U,U)
        indirect(cmd,xb,0,1,20);indirect(cmd,xb,20,1,20)
        px=s.end_and_read(cmd,fence)
        exp=lit_oracle(vp,s.w,s.h)
        colors={v for v in exp.values() if v!=(0,0,0,255)}
        s.result['distinct_lit_colors']=len(colors)
        s.verify(px,exp,tolerance=2,extra_ok=len(colors)>=8)
    s=Scene(ctx,emit,'instanced_lit_indirect',depth=True);return s.run(body,out_dir)

# Stage 144d: compute pipeline, storage buffer, specialization, pipeline cache.
SpecializationMapEntry=S('SpecializationMapEntry',[('constantID',U),('offset',U),('size',Z)])
SpecializationInfo=S('SpecializationInfo',[('mapEntryCount',U),('pMapEntries',C.POINTER(SpecializationMapEntry)),('dataSize',Z),('pData',P)])
ComputePipelineCreateInfo=S('ComputePipelineCreateInfo',[('sType',U),('pNext',P),('flags',U),('stage',ShaderStageCreateInfo),('layout',Q),('basePipelineHandle',Q),('basePipelineIndex',I)])
PipelineCacheCreateInfo=S('PipelineCacheCreateInfo',[('sType',U),('pNext',P),('flags',U),('initialDataSize',Z),('pInitialData',P)])
LAYOUTS.update({SpecializationMapEntry:16,SpecializationInfo:32,ComputePipelineCreateInfo:96,PipelineCacheCreateInfo:40})

def compute_spec_cache(ctx,emit,out_dir,n=4096):
    """Two specializations (K=3, K=5) of one SPIR-V compute module over a
    device storage buffer; pipeline cache round trip with header check."""
    def body(s):
        d=s.d;code=spirv_asm.compute_scale_add()
        lay=s.set_layout([(7,0x20)]);ds=s.descriptor_set(lay,[(7,0x20)])
        L=(Q*1)(lay.value);pli=PipelineLayoutCreateInfo(sType=30,setLayoutCount=1,pSetLayouts=C.cast(L,P))
        layout=s.create('pipeline_layout','vkCreatePipelineLayout',PipelineLayoutCreateInfo,pli,'vkDestroyPipelineLayout')
        mod=s.shader(code)
        create=d.fn('vkCreateComputePipelines',I,P,Q,U,C.POINTER(ComputePipelineCreateInfo),P,C.POINTER(Q))
        dp=d.fn('vkDestroyPipeline',None,P,Q,P)
        def pipeline(k,cache):
            entry=SpecializationMapEntry(0,0,4);data=U(k)
            spec=SpecializationInfo(1,C.pointer(entry),4,C.cast(C.pointer(data),P))
            st=ShaderStageCreateInfo(sType=18,stage=0x20,module=mod.value,pName=b'main',pSpecializationInfo=C.cast(C.pointer(spec),P))
            ci=ComputePipelineCreateInfo(sType=29,stage=st,layout=layout.value,basePipelineIndex=-1)
            p=Q();t0=time.monotonic();rc=create(d.handle,cache,1,C.byref(ci),None,C.byref(p))
            ms=round((time.monotonic()-t0)*1e3,3);d.check('vkCreateComputePipelines',rc,specialization=k,compile_ms=ms)
            d.own('pipeline',p,(lambda h:lambda:dp(d.handle,h,None))(p));return p,ms
        # Pipeline cache: populate, read back, re-seed a fresh cache.
        cache1=s.create('pipeline_cache','vkCreatePipelineCache',PipelineCacheCreateInfo,PipelineCacheCreateInfo(sType=17),'vkDestroyPipelineCache')
        p3,ms_cold=pipeline(3,cache1)
        getdata=d.fn('vkGetPipelineCacheData',I,P,Q,C.POINTER(Z),P)
        size=Z();d.check('vkGetPipelineCacheData',getdata(d.handle,cache1,C.byref(size),None))
        blob=C.create_string_buffer(size.value);got=Z(size.value)
        d.check('vkGetPipelineCacheData',getdata(d.handle,cache1,C.byref(got),blob))
        hdr=struct.unpack_from('<4I',blob.raw) if got.value>=16 else (0,0,0,0)
        cache2=s.create('pipeline_cache','vkCreatePipelineCache',PipelineCacheCreateInfo,PipelineCacheCreateInfo(sType=17,initialDataSize=got.value,pInitialData=C.cast(blob,P)),'vkDestroyPipelineCache')
        p3b,ms_warm=pipeline(3,cache2)
        p5,_=pipeline(5,0)
        s.result.update(cache_bytes=got.value,cache_header=dict(size=hdr[0],version=hdr[1],vendor=hex(hdr[2]),device=hex(hdr[3])),cold_ms=ms_cold,warm_ms=ms_warm)
        bufs=[]
        for k in (3,5):
            b,_,ptr,_=d.buffer(n*4,0x20,True);C.memmove(ptr,struct.pack('<%dI'%n,*[i*7 for i in range(n)]),n*4);bufs.append((k,b,ptr))
        cmd,fence=d.commands();d.begin(cmd)
        bind=d.fn('vkCmdBindPipeline',None,P,U,Q);bset=d.fn('vkCmdBindDescriptorSets',None,P,U,Q,U,U,C.POINTER(Q),U,P)
        disp=d.fn('vkCmdDispatch',None,P,U,U,U)
        # One descriptor set, rewritten between submissions is not allowed
        # while in use: record K=3 (warm-cache pipeline) first, submit, then K=5.
        results={}
        for k,b,ptr in bufs:
            if k==5:cmd,fence=d.commands();d.begin(cmd)
            s.write_buffer(ds,0,7,b,n*4)
            bind(cmd,1,p3b if k==3 else p5);sets=(Q*1)(ds.value);bset(cmd,1,layout,0,1,sets,0,None)
            disp(cmd,n//64,1,1)
            d.barrier(cmd,0x800,0x4000,0x40,0x2000)
            ms=d.submit(cmd,fence)
            out=struct.unpack('<%dI'%n,C.string_at(ptr,n*4))
            bad=sum(out[i]!=((i*7*k+i)&0xffffffff) for i in range(n))
            results[k]=dict(bad=bad,gpu_ms=round(ms*1e3,3),sample=list(out[:4]))
        s.result['specializations']=results
        s.result['passed']=all(r['bad']==0 for r in results.values()) and got.value>=16 and hdr[2]==0x10de and hdr[3]==0x2d83
    s=Scene(ctx,emit,'compute_spec_cache');return s.run(body,out_dir)


# Stage 144e: Vulkan 1.3 instance for timeline semaphores and dynamic
# rendering (core in 1.2/1.3; the physical device reports 1.4).
TimelineFeatures=S('TimelineFeatures',[('sType',U),('pNext',P),('timelineSemaphore',U)])
DynamicRenderingFeatures=S('DynamicRenderingFeatures',[('sType',U),('pNext',P),('dynamicRendering',U)])
SemaphoreTypeCreateInfo=S('SemaphoreTypeCreateInfo',[('sType',U),('pNext',P),('semaphoreType',U),('initialValue',Q)])
SemaphoreCreateInfo=S('SemaphoreCreateInfo',[('sType',U),('pNext',P),('flags',U)])
TimelineSubmitInfo=S('TimelineSubmitInfo',[('sType',U),('pNext',P),('waitSemaphoreValueCount',U),('pWaitSemaphoreValues',C.POINTER(Q)),('signalSemaphoreValueCount',U),('pSignalSemaphoreValues',C.POINTER(Q))])
SemaphoreWaitInfo=S('SemaphoreWaitInfo',[('sType',U),('pNext',P),('flags',U),('semaphoreCount',U),('pSemaphores',C.POINTER(Q)),('pValues',C.POINTER(Q))])
SemaphoreSignalInfo=S('SemaphoreSignalInfo',[('sType',U),('pNext',P),('semaphore',Q),('value',Q)])
RenderingAttachmentInfo=S('RenderingAttachmentInfo',[('sType',U),('pNext',P),('imageView',Q),('imageLayout',U),('resolveMode',U),('resolveImageView',Q),('resolveImageLayout',U),('loadOp',U),('storeOp',U),('clearValue',F*4)])
RenderingInfo=S('RenderingInfo',[('sType',U),('pNext',P),('flags',U),('renderArea',Rect2D),('layerCount',U),('viewMask',U),('colorAttachmentCount',U),('pColorAttachments',C.POINTER(RenderingAttachmentInfo)),('pDepthAttachment',P),('pStencilAttachment',P)])
PipelineRenderingCreateInfo=S('PipelineRenderingCreateInfo',[('sType',U),('pNext',P),('viewMask',U),('colorAttachmentFormatCount',U),('pColorAttachmentFormats',C.POINTER(U)),('depthAttachmentFormat',U),('stencilAttachmentFormat',U)])
LAYOUTS.update({TimelineFeatures:24,DynamicRenderingFeatures:24,SemaphoreTypeCreateInfo:32,SemaphoreCreateInfo:24,TimelineSubmitInfo:48,
    SemaphoreWaitInfo:40,SemaphoreSignalInfo:32,RenderingAttachmentInfo:72,RenderingInfo:72,PipelineRenderingCreateInfo:40})

def with_vulkan13(ctx,emit,fn):
    """Create a separate apiVersion 1.3 instance, run fn(ctx13), destroy it.
    The Stage 142 reference instance stays Vulkan 1.0."""
    from elf_first_exec import VkApplicationInfo,VkInstanceCreateInfo
    r=ctx['resolve']
    create=C.CFUNCTYPE(I,C.POINTER(VkInstanceCreateInfo),P,C.POINTER(P))(r(None,'vkCreateInstance'))
    app=VkApplicationInfo(sType=0,pApplicationName=b'xnu-nvg-stage144-1.3',apiVersion=(1<<22)|(3<<12))
    info=VkInstanceCreateInfo(sType=1,pApplicationInfo=C.pointer(app));inst=P()
    rc=create(C.byref(info),None,C.byref(inst));emit('vk13_instance',vk_result=rc,present=bool(inst.value))
    require(rc==0 and inst.value,'Vulkan 1.3 instance refused: %d'%rc)
    destroy=C.CFUNCTYPE(None,P,P)(r(inst,'vkDestroyInstance'))
    try:
        enum=C.CFUNCTYPE(I,P,C.POINTER(U),C.POINTER(P))(r(inst,'vkEnumeratePhysicalDevices'))
        n=U(1);dev=(P*1)();rc=enum(inst,C.byref(n),dev);require(rc in (0,5) and n.value==1 and dev[0],'1.3 physical device')
        ctx13=make_ctx(r,inst,dev[0],ctx['mapped'],ctx['abi']);ctx13['results']=ctx['results']
        tl=TimelineFeatures(sType=1000207000,timelineSemaphore=1)
        dr=DynamicRenderingFeatures(sType=1000044003,pNext=C.cast(C.pointer(tl),P),dynamicRendering=1)
        ctx13['device_pnext']=C.cast(C.pointer(dr),P);ctx13['_keep']=(tl,dr)
        out=fn(ctx13)
    except Uncertain:
        raise  # never destroy an instance whose device may still be in flight
    except BaseException:
        destroy(inst,None);emit('vk13_instance_destroyed');raise
    destroy(inst,None);emit('vk13_instance_destroyed')
    return out

def timeline_semaphores(ctx,emit,out_dir,n=65536):
    """Timeline ordering on one queue, submitted in order: A (fill VRAM,
    signal 1), B (wait 1, copy to host memory, signal 2); host waits for 2.
    Then C waits for 3, which only the host signals: C must not run before
    vkSignalSemaphore(3), and must complete (signal 4) after it."""
    def body(s):
        d=s.d
        sti=SemaphoreTypeCreateInfo(sType=1000207002,semaphoreType=1,initialValue=0)
        sem=s.create('semaphore','vkCreateSemaphore',SemaphoreCreateInfo,SemaphoreCreateInfo(sType=9,pNext=C.cast(C.pointer(sti),P)),'vkDestroySemaphore')
        local,_,_,_=d.buffer(n,3,False);down,_,dptr,_=d.buffer(n,3,True);C.memset(dptr,0,n)
        submit=d.fn('vkQueueSubmit',I,P,U,C.POINTER(SubmitInfo),Q)
        wait=d.fn('vkWaitSemaphores',I,P,C.POINTER(SemaphoreWaitInfo),Q)
        counter=d.fn('vkGetSemaphoreCounterValue',I,P,Q,C.POINTER(Q))
        cmds=[]
        for k in range(3):
            pool=s.create('command_pool','vkCreateCommandPool',CommandPoolCreateInfo,CommandPoolCreateInfo(sType=39,queueFamilyIndex=ctx['family']),'vkDestroyCommandPool')
            c=P();ai=CommandBufferAllocateInfo(sType=40,commandPool=pool.value,level=0,commandBufferCount=1)
            d.check('vkAllocateCommandBuffers',d.fn('vkAllocateCommandBuffers',I,P,C.POINTER(CommandBufferAllocateInfo),C.POINTER(P))(d.handle,C.byref(ai),C.byref(c)));cmds.append(c)
        end=d.fn('vkEndCommandBuffer',I,P);fill=d.fn('vkCmdFillBuffer',None,P,Q,Q,Q,U)
        d.begin(cmds[0]);fill(cmds[0],local,0,n,0x7e57ab1e);d.check('vkEndCommandBuffer',end(cmds[0]))
        d.begin(cmds[1]);region=BufferCopy(0,0,n);d.fn('vkCmdCopyBuffer',None,P,Q,Q,U,C.POINTER(BufferCopy))(cmds[1],local,down,1,C.byref(region))
        d.barrier(cmds[1],0x1000,0x4000,0x1000,0x2000);d.check('vkEndCommandBuffer',end(cmds[1]))
        d.begin(cmds[2]);fill(cmds[2],down,n//2,n//2,0x0dd0c0de);d.barrier(cmds[2],0x1000,0x4000,0x1000,0x2000);d.check('vkEndCommandBuffer',end(cmds[2]))
        sems=(Q*1)(sem.value);stage=(U*1)(0x1000);keep=[]
        def info(cmd,wv,sv):
            t=TimelineSubmitInfo(sType=1000207003,waitSemaphoreValueCount=1 if wv else 0,pWaitSemaphoreValues=(Q*1)(wv) if wv else None,signalSemaphoreValueCount=1,pSignalSemaphoreValues=(Q*1)(sv))
            cb=(P*1)(cmd.value)
            si=SubmitInfo(sType=4,pNext=C.cast(C.pointer(t),P),waitSemaphoreCount=1 if wv else 0,pWaitSemaphores=C.cast(sems,P) if wv else None,pWaitDstStageMask=C.cast(stage,P) if wv else None,
                          commandBufferCount=1,pCommandBuffers=cb,signalSemaphoreCount=1,pSignalSemaphores=C.cast(sems,P))
            keep.append((t,cb,si));return si
        def go(si,label):
            rc=submit(d.queue,1,C.byref(si),0)
            if rc:emit('submission_uncertain',call='vkQueueSubmit',vk_result=rc,label=label);raise Uncertain(label)
        def wait_for(v,timeout,label):
            vals=(Q*1)(v);wi=SemaphoreWaitInfo(sType=1000207004,semaphoreCount=1,pSemaphores=sems,pValues=vals)
            t=time.monotonic();rc=wait(d.handle,C.byref(wi),timeout);return rc,round((time.monotonic()-t)*1e3,3)
        def value():
            v=Q();d.check('vkGetSemaphoreCounterValue',counter(d.handle,sem,C.byref(v)));return v.value
        go(info(cmds[0],0,1),'timeline A');go(info(cmds[1],1,2),'timeline B')
        rc,ms=wait_for(2,5_000_000_000,'wait 2')
        if rc:emit('submission_uncertain',call='vkWaitSemaphores',vk_result=rc,label='wait 2');raise Uncertain('timeline wait 2')
        v2=value();words=struct.unpack('<%dI'%(n//4),C.string_at(dptr,n))
        copy_ok=sum(w==0x7e57ab1e for w in words)
        go(info(cmds[2],3,4),'timeline C')
        time.sleep(0.05)
        rc_early,_=wait_for(4,0,'poll 4')  # must be VK_TIMEOUT: C is blocked on the host
        v_blocked=value();half=struct.unpack('<%dI'%(n//8),C.string_at(dptr+n//2,n//2))
        untouched=all(w==0x7e57ab1e for w in half)
        sig=SemaphoreSignalInfo(sType=1000207005,semaphore=sem.value,value=3)
        d.check('vkSignalSemaphore',d.fn('vkSignalSemaphore',I,P,C.POINTER(SemaphoreSignalInfo))(d.handle,C.byref(sig)))
        rc,ms4=wait_for(4,5_000_000_000,'wait 4')
        if rc:emit('submission_uncertain',call='vkWaitSemaphores',vk_result=rc,label='wait 4');raise Uncertain('timeline wait 4')
        v4=value();words=struct.unpack('<%dI'%(n//4),C.string_at(dptr,n))
        final_ok=all(w==0x7e57ab1e for w in words[:n//8]) and all(w==0x0dd0c0de for w in words[n//8:])
        s.result.update(counter_after_ab=v2,copy_words_ok=copy_ok,words=n//4,wait2_ms=ms,blocked_poll_vk_result=rc_early,counter_while_blocked=v_blocked,
                        gpu_did_not_run_early=untouched,counter_after_host_signal=v4,wait4_ms=ms4,final_ok=final_ok,
                        passed=v2==2 and copy_ok==n//4 and rc_early==2 and v_blocked==2 and untouched and v4==4 and final_ok)
    s=Scene(ctx,emit,'timeline_semaphores');return s.run(body,out_dir)

def dynamic_rendering_triangle(ctx,emit,out_dir):
    """The interpolated triangle without VkRenderPass/VkFramebuffer:
    vkCmdBeginRendering with explicit layout barriers."""
    colors=[(1.,0.,0.,1.),(0.,1.,0.,1.),(0.,0.,1.,1.)]
    def body(s):
        d=s.d;img,view=s.image(37,0x10|0x1,1,label='color')
        fmt=(U*1)(37);prc=PipelineRenderingCreateInfo(sType=1000044002,colorAttachmentFormatCount=1,pColorAttachmentFormats=fmt)
        pli=PipelineLayoutCreateInfo(sType=30)
        layout=s.create('pipeline_layout','vkCreatePipelineLayout',PipelineLayoutCreateInfo,pli,'vkDestroyPipelineLayout')
        mv,mf=s.shader(spirv_asm.vertex_triangle(TRI,colors)),s.shader(spirv_asm.fragment_passthrough())
        stages=(ShaderStageCreateInfo*2)(ShaderStageCreateInfo(sType=18,stage=1,module=mv.value,pName=b'main'),ShaderStageCreateInfo(sType=18,stage=0x10,module=mf.value,pName=b'main'))
        vin=VertexInputStateCreateInfo(sType=19);ia=InputAssemblyStateCreateInfo(sType=20,topology=3)
        vp=Viewport(0,0,s.w,s.h,0,1);sc=Rect2D(0,0,s.w,s.h)
        vps=ViewportStateCreateInfo(sType=22,viewportCount=1,pViewports=C.pointer(vp),scissorCount=1,pScissors=C.pointer(sc))
        rs=RasterizationStateCreateInfo(sType=23,lineWidth=1.0);ms=MultisampleStateCreateInfo(sType=24,rasterizationSamples=1)
        cba=ColorBlendAttachmentState(colorWriteMask=0xf);cb=ColorBlendStateCreateInfo(sType=26,attachmentCount=1,pAttachments=C.pointer(cba))
        gp=GraphicsPipelineCreateInfo(sType=28,pNext=C.cast(C.pointer(prc),P),stageCount=2,pStages=stages,pVertexInputState=C.pointer(vin),pInputAssemblyState=C.pointer(ia),
            pViewportState=C.pointer(vps),pRasterizationState=C.pointer(rs),pMultisampleState=C.pointer(ms),pColorBlendState=C.pointer(cb),layout=layout.value,renderPass=0,basePipelineIndex=-1)
        pipe=Q();rc=d.fn('vkCreateGraphicsPipelines',I,P,Q,U,C.POINTER(GraphicsPipelineCreateInfo),P,C.POINTER(Q))(d.handle,0,1,C.byref(gp),None,C.byref(pipe))
        d.check('vkCreateGraphicsPipelines',rc,dynamic_rendering=True)
        dp=d.fn('vkDestroyPipeline',None,P,Q,P);d.own('pipeline',pipe,lambda:dp(d.handle,pipe,None))
        size=s.w*s.h*4;rb,_,rptr,_=d.buffer(size,0x2,True);C.memset(rptr,0x5a,size)
        cmd,fence=d.commands();d.begin(cmd)
        s.image_barrier(cmd,img,0,2,0,0x100,0x1,0x400)
        att=RenderingAttachmentInfo(sType=1000044001,imageView=view.value,imageLayout=2,loadOp=1,storeOp=0,clearValue=(F*4)(0.,0.,0.,1.))
        ri=RenderingInfo(sType=1000044000,renderArea=Rect2D(0,0,s.w,s.h),layerCount=1,colorAttachmentCount=1,pColorAttachments=C.pointer(att))
        d.fn('vkCmdBeginRendering',None,P,C.POINTER(RenderingInfo))(cmd,C.byref(ri))
        d.fn('vkCmdBindPipeline',None,P,U,Q)(cmd,0,pipe);d.fn('vkCmdDraw',None,P,U,U,U,U)(cmd,3,1,0,0)
        d.fn('vkCmdEndRendering',None,P)(cmd)
        s.image_barrier(cmd,img,2,6,0x100,0x800,0x400,0x1000)
        region=BufferImageCopy(0,0,0,SubresourceLayers(1,0,0,1),Offset3D(0,0,0),Extent3D(s.w,s.h,1))
        d.fn('vkCmdCopyImageToBuffer',None,P,Q,U,Q,U,C.POINTER(BufferImageCopy))(cmd,img,6,rb,1,C.byref(region))
        d.barrier(cmd,0x1000,0x4000,0x1000,0x2000)
        s.result['gpu_ms']=round(d.submit(cmd,fence)*1e3,3)
        px=C.string_at(rptr,size)
        s.verify(px,expected_pixels(s.w,s.h,TRI,colors,(0.,0.,0.,1.)),tolerance=2)
    s=Scene(ctx,emit,'dynamic_rendering_triangle');return s.run(body,out_dir)


# Stage 144f: PBR materials (Cook-Torrance GGX), six quads at z=0 facing the
# camera, each with its own tilted shading normal, albedo, metallic and
# roughness. The quads are parallel to the image plane, so the world position
# of every pixel is an exact unprojection and the CPU oracle is per pixel.
PBR_CAM=(0.,0.,3.);PBR_LIGHT=(1.2,1.4,2.0);PBR_LIGHT_COLOR=(6.,6.,6.)
PBR_ALBEDO=[(0.9,0.2,0.2),(0.2,0.8,0.3),(0.2,0.4,0.9),(1.0,0.78,0.34),(0.91,0.92,0.92),(0.95,0.64,0.54)]
PBR_ROUGH=(0.3,0.55,0.85)
def pbr_quads():
    import math
    quads=[]
    for row,(cy,metal) in enumerate(((0.48,0.),(-0.48,1.))):
        for col,cx in enumerate((-0.9,0.,0.9)):
            # Shading normal: the half vector at a point near the quad
            # center, so each quad shows its specular lobe.
            hx,hy=cx+0.12,cy-0.1
            def nz(a):l=math.sqrt(sum(c*c for c in a));return [c/l for c in a]
            V=nz([PBR_CAM[0]-hx,PBR_CAM[1]-hy,PBR_CAM[2]]);L=nz([PBR_LIGHT[0]-hx,PBR_LIGHT[1]-hy,PBR_LIGHT[2]])
            t=[V[i]+L[i] for i in range(3)];n=math.sqrt(sum(c*c for c in t))
            quads.append(dict(center=(cx,cy),half=0.38,normal=tuple(c/n for c in t),albedo=PBR_ALBEDO[3*row+col],metal=metal,rough=PBR_ROUGH[col]))
    return quads
def pbr_shade(wp,q):
    import math
    def sub(a,b):return [a[i]-b[i] for i in range(3)]
    def dot(a,b):return sum(a[i]*b[i] for i in range(3))
    def nz(a):l=math.sqrt(dot(a,a));return [c/l for c in a]
    N=list(q['normal']);V=nz(sub(PBR_CAM,wp));L=nz(sub(PBR_LIGHT,wp));H=nz([V[i]+L[i] for i in range(3)])
    NdL=max(dot(N,L),0.);NdV=max(dot(N,V),1e-4);NdH=max(dot(N,H),0.);VdH=max(dot(V,H),0.)
    r=q['rough'];m=q['metal'];alb=q['albedo']
    a2=(r*r)**2;d=NdH*NdH*(a2-1)+1;D=a2/(math.pi*d*d)
    k=(r+1)**2/8;G=NdV/(NdV*(1-k)+k)*NdL/(NdL*(1-k)+k)
    F0=[0.04*(1-m)+alb[i]*m for i in range(3)];p5=(1-VdH)**5;F=[F0[i]+(1-F0[i])*p5 for i in range(3)]
    s=D*G/(4*NdV*NdL+1e-4)
    out=[]
    for i in range(3):
        c=((1-F[i])*(1-m)*alb[i]/math.pi+F[i]*s)*PBR_LIGHT_COLOR[i]*NdL+0.03*alb[i]
        out.append(round(255*c/(c+1)))
    return tuple(out)+(255,)
def pbr_oracle(proj,w,h,margin=1.5):
    f=proj[0][0];g=-proj[1][1];dist=PBR_CAM[2];out={};quads=pbr_quads()
    for y in range(h):
        for x in range(w):
            X=((x+.5)/w*2-1)*dist/f;Y=-((y+.5)/h*2-1)*dist/g
            px_x=w/2*f/dist;px_y=h/2*g/dist  # pixels per world unit
            hit=None;near=False
            for q in quads:
                cx,cy=q['center'];e=q['half']
                dx=(abs(X-cx)-e)*px_x;dy=(abs(Y-cy)-e)*px_y
                if max(dx,dy)>-margin and max(dx,dy)<margin:near=True
                if dx<0 and dy<0:hit=q
            if near:continue
            out[(x,y)]=pbr_shade((X,Y,0.),hit) if hit else (0,0,0,255)
    return out
def pbr_materials(ctx,emit,out_dir):
    def body(s):
        d=s.d;s.target();quads=pbr_quads()
        verts=b'';idx=[]
        for k,q in enumerate(quads):
            cx,cy=q['center'];e=q['half']
            for sx,sy in ((-1,-1),(1,-1),(1,1),(-1,1)):
                verts+=struct.pack('<12f',cx+sx*e,cy+sy*e,0.,*q['normal'],*q['albedo'],q['metal'],q['rough'],0.)
            idx+=[4*k,4*k+1,4*k+2,4*k,4*k+2,4*k+3]
        idata=struct.pack('<%dH'%len(idx),*idx)
        vb,_,vptr,_=d.buffer(len(verts),0x80,True);C.memmove(vptr,verts,len(verts))
        ib,_,iptr,_=d.buffer(len(idata),0x40,True);C.memmove(iptr,idata,len(idata))
        proj=perspective(0.9,s.w/s.h,0.5,20.);vp=mat_mul(proj,translate(-PBR_CAM[0],-PBR_CAM[1],-PBR_CAM[2]))
        ubo=struct.pack('<16f',*[vp[r][c] for c in range(4) for r in range(4)])+struct.pack('<12f',*PBR_CAM,1.,*PBR_LIGHT,1.,*PBR_LIGHT_COLOR,0.)
        ub,_,uptr,_=d.buffer(256,0x10,True);C.memmove(uptr,ubo,len(ubo))
        lay=s.set_layout([(6,0x11)]);ds=s.descriptor_set(lay,[(6,0x11)]);s.write_buffer(ds,0,6,ub,len(ubo))
        pipe=s.pipeline(spirv_asm.vertex_pbr(),spirv_asm.fragment_pbr(),set_layouts=[lay],vertex=[(48,0,[(106,0),(106,12),(106,24),(106,36)])])
        cmd,fence=d.commands();d.begin(cmd);s.begin_pass(cmd)
        d.fn('vkCmdBindPipeline',None,P,U,Q)(cmd,0,pipe)
        sets=(Q*1)(ds.value);d.fn('vkCmdBindDescriptorSets',None,P,U,Q,U,U,C.POINTER(Q),U,P)(cmd,0,s.layout,0,1,sets,0,None)
        bufs=(Q*1)(vb.value);offs=(Q*1)(0)
        d.fn('vkCmdBindVertexBuffers',None,P,U,U,C.POINTER(Q),C.POINTER(Q))(cmd,0,1,bufs,offs)
        d.fn('vkCmdBindIndexBuffer',None,P,Q,Q,U)(cmd,ib,0,0)
        d.fn('vkCmdDrawIndexed',None,P,U,U,U,I,U)(cmd,len(idx),1,0,0,0)
        px=s.end_and_read(cmd,fence)
        exp=pbr_oracle(proj,s.w,s.h)
        worst=0
        for (x,y),want in exp.items():
            o=(y*s.w+x)*4;worst=max(worst,max(abs(px[o+c]-want[c]) for c in range(4)))
        s.result.update(max_channel_error=worst,distinct_colors=len(set(exp.values())))
        s.verify(px,exp,tolerance=3,extra_ok=len(set(exp.values()))>500)
    s=Scene(ctx,emit,'pbr_materials');return s.run(body,out_dir)


# Stage 144g: fence wake-up latency. Separates GPU completion time (spin on
# vkGetFenceStatus, no interrupt involved) from the time vkWaitForFences
# takes to return (non-stall interrupt -> RM OS event -> guest poll), and
# traces the guest poll/event-wait/sleep calls the ICD makes meanwhile.
class EvtraceRec(C.Structure):
    _fields_=[('kind',U),('a',I),('b',I),('c',I),('result',I),('pad',I),('start_ns',Q),('elapsed_ns',Q)]
def _pct(v,q):
    v=sorted(v);return round(v[min(len(v)-1,int(q*len(v)))],4) if v else None
def _stats(v):return dict(n=len(v),median_ms=_pct(v,0.5),p90_ms=_pct(v,0.9),max_ms=round(max(v),4) if v else None,min_ms=round(min(v),4) if v else None)
def _trace_summary(recs):
    groups={}
    for r in recs:
        if r.kind==1:key=('poll','fds=%d rm=%d timeout_ms=%d'%(r.a,r.b,r.c),'ready' if r.result>0 else ('timeout' if r.result==0 else 'errno%d'%-r.result))
        elif r.kind==2:key=('event_wait','slice_us=%d'%r.a,'reason=%d advanced=%d'%(r.result,int(r.c!=r.b)) if r.result>=0 else 'error%d'%-r.result)
        elif r.kind==3:key=('sleep','req_us=%d'%(r.a*1000000+r.b//1000),'rc=%d'%r.result)
        else:continue
        groups.setdefault(key,[]).append(r.elapsed_ns/1e6)
    out=[dict(call=k[0],args=k[1],outcome=k[2],**_stats(v)) for k,v in groups.items()]
    return sorted(out,key=lambda g:-g['n'])[:16]
def event_latency(ctx,emit,n=200):
    lib=ctx['abi'].lib
    en=lib.nvg_evtrace_enable;en.argtypes=[C.c_int];en.restype=None
    rd=lib.nvg_evtrace_read;rd.argtypes=[C.POINTER(EvtraceRec),Q];rd.restype=Q
    d=Device(ctx,emit,'event_latency')
    try:return _event_latency(d,ctx,emit,n,en,rd)
    except Uncertain:raise
    except Exception:
        if d.handle.value:
            try:d.close()
            except Uncertain:raise
            except Exception as exc:emit('render_cleanup_error',name='event_latency',reason=str(exc))
        raise
def _event_latency(d,ctx,emit,n,en,rd):
    buf,_,ptr,_=d.buffer(4096,0x2,True);C.memset(ptr,0,4096)
    cmd,fence=d.commands()
    fill=d.fn('vkCmdFillBuffer',None,P,Q,Q,Q,U);end=d.fn('vkEndCommandBuffer',I,P)
    submit=d.fn('vkQueueSubmit',I,P,U,C.POINTER(SubmitInfo),Q);wait=d.fn('vkWaitForFences',I,P,U,C.POINTER(Q),U,Q)
    status=d.fn('vkGetFenceStatus',I,P,Q);reset=d.fn('vkResetFences',I,P,U,C.POINTER(Q))
    bi=CommandBufferBeginInfo(sType=42,flags=0);begin=d.fn('vkBeginCommandBuffer',I,P,C.POINTER(CommandBufferBeginInfo))
    si=SubmitInfo(sType=4,commandBufferCount=1,pCommandBuffers=C.pointer(P(cmd.value)))
    bad=[0];k=[0]
    def record():
        k[0]+=1;val=(0x5ec0000+k[0])&0xffffffff
        d.check('vkResetFences',reset(d.handle,1,C.byref(fence)))
        d.check('vkBeginCommandBuffer',begin(cmd,C.byref(bi)))
        fill(cmd,buf,0,4096,val);d.barrier(cmd,0x1000,0x4000,0x1000,0x2000);d.check('vkEndCommandBuffer',end(cmd))
        return val
    def go(label):
        rc=submit(d.queue,1,C.byref(si),fence)
        if rc:emit('submission_uncertain',call='vkQueueSubmit',vk_result=rc,label=label);raise Uncertain('submit')
    def waited(label,timeout=2_000_000_000):
        rc=wait(d.handle,1,C.byref(fence),1,timeout)
        if rc:emit('submission_uncertain',call='vkWaitForFences',vk_result=rc,label=label);raise Uncertain('fence')
    def check(val):
        if struct.unpack_from('<I',C.string_at(ptr,4))[0]!=val:bad[0]+=1
    spin,spin_wait,blocking=[],[],[]
    for i in range(10):val=record();go('warmup');waited('warmup');check(val)
    for i in range(n):
        val=record();t0=time.perf_counter();go('spin')
        while True:
            rc=status(d.handle,fence)
            if rc==0:break
            if rc!=1 or time.perf_counter()-t0>2:emit('submission_uncertain',call='vkGetFenceStatus',vk_result=rc,label='spin');raise Uncertain('fence status')
        t1=time.perf_counter();waited('spin_wait');t2=time.perf_counter()
        spin.append((t1-t0)*1e3);spin_wait.append((t2-t1)*1e3);check(val)
    en(1)
    try:
        for i in range(n):
            val=record();t0=time.perf_counter();go('wait');waited('wait');blocking.append((time.perf_counter()-t0)*1e3);check(val)
    finally:en(0)
    recs=(EvtraceRec*65536)();cnt=rd(recs,65536)
    trace=_trace_summary(recs[:cnt])
    order=d.close()
    result=dict(name='event_latency',submits=n,gpu_complete_spin=_stats(spin),wait_on_signaled=_stats(spin_wait),
                submit_to_wait_return=_stats(blocking),wake_overhead_median_ms=round((_pct(blocking,0.5) or 0)-(_pct(spin,0.5) or 0),4),
                trace_records=cnt,trace=trace,bad_values=bad[0],destroy_order=order,passed=bad[0]==0)
    emit('event_latency',**result)
    return result
