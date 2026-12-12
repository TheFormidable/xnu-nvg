#!/usr/bin/env python3
"""Disposable, unprivileged RM root allocation/free probe. No vendor execution."""
import ctypes as C
import os,sys
from pathlib import Path
from abi_support import ABI,BASE
from nvrm_runtime_probe import Stats,Version,Card,require
class Alloc(C.Structure):
    _fields_=[('root',C.c_uint32),('parent',C.c_uint32),('object',C.c_uint32),('cls',C.c_uint32),
              ('params',C.c_uint64),('size',C.c_uint32),('status',C.c_uint32)]
class Free(C.Structure):
    _fields_=[(n,C.c_uint32) for n in ('root','parent','object','status')]
assert C.sizeof(Alloc)==32 and C.sizeof(Free)==16
class Info(C.Structure):
    _fields_=[(n,C.c_uint32) for n in ('gpu_id','flags','device','subdevice','sli','board','instance')]+[('numa',C.c_int32)]
class Control(C.Structure):
    _fields_=[(n,C.c_uint32) for n in ('client','object','cmd','flags')]+[('params',C.c_uint64),('size',C.c_uint32),('status',C.c_uint32)]
class Device(C.Structure):
    _fields_=[(n,C.c_uint32) for n in ('device','share','target_client','target_device','flags','pad')]+[(n,C.c_uint64) for n in ('va_size','va_start','va_limit')]+[('va_mode',C.c_uint32),('pad2',C.c_uint32)]
assert C.sizeof(Info)==32 and C.sizeof(Control)==32 and C.sizeof(Device)==56
class Arch(C.Structure):
    _fields_=[('architecture',C.c_uint32),('implementation',C.c_uint32),('revision',C.c_uint32),('subrevision',C.c_uint8),('pad',C.c_uint8*3)]
class Name(C.Structure):
    _fields_=[('flags',C.c_uint32),('name',C.c_char*64)]
class Entry(C.Structure):
    _fields_=[('index',C.c_uint32),('data',C.c_uint32)]
class FB(C.Structure):
    _fields_=[('count',C.c_uint32),('entries',Entry*128)]
assert C.sizeof(Arch)==16 and C.sizeof(Name)==68 and C.sizeof(FB)==1028
class VA(C.Structure):
    _fields_=[('index',C.c_uint32),('flags',C.c_uint32)]+[(n,C.c_uint64) for n in ('size','start_internal','limit_internal')]+[('big_page',C.c_uint32),('pad',C.c_uint32),('base',C.c_uint64),('pasid',C.c_uint32),('pad2',C.c_uint32)]
class Memory(C.Structure):
    _fields_=[(n,C.c_uint32) for n in ('owner','type','flags','width','height')]+[('pitch',C.c_int32)]+[(n,C.c_uint32) for n in ('attr','attr2','format','compr','zcull','pad')]+[(n,C.c_uint64) for n in ('range_lo','range_hi','size','alignment','offset','limit','address')]+[(n,C.c_uint32) for n in ('ctag','vaspace','internal_flags','tag')]+[('numa',C.c_int32),('pad2',C.c_uint32)]
assert C.sizeof(VA)==56 and C.sizeof(Memory)==128
class MapResult(C.Structure):
    _fields_=[('phase',C.c_uint32),('status',C.c_uint32),('bytes',C.c_uint64),('verified',C.c_uint64)]
class DmaMap(C.Structure):
    _fields_=[(n,C.c_uint32) for n in ('root','device','dma','memory')]+[(n,C.c_uint64) for n in ('offset','length')]+[(n,C.c_uint32) for n in ('flags','flags2','kind','pad')]+[('dma_offset',C.c_uint64),('status',C.c_uint32),('pad2',C.c_uint32)]
class DmaUnmap(C.Structure):
    _fields_=[(n,C.c_uint32) for n in ('root','device','dma','memory','flags','pad')]+[(n,C.c_uint64) for n in ('dma_offset','size')]+[('status',C.c_uint32),('pad2',C.c_uint32)]
assert C.sizeof(DmaMap)==64 and C.sizeof(DmaUnmap)==48
class Engines(C.Structure):
    _fields_=[('count',C.c_uint32),('ids',C.c_uint32*84)]
class Classes(C.Structure):
    _fields_=[('count',C.c_uint32),('ids',C.c_uint32*200)]
class TSG(C.Structure):
    _fields_=[(n,C.c_uint32) for n in ('error','ecc','vaspace','engine')]+[('vgpu',C.c_uint8),('pad',C.c_uint8*3)]+[(n,C.c_uint32) for n in ('reserved','reserved2','internal_flags')]
class Context(C.Structure):
    _fields_=[(n,C.c_uint32) for n in ('vaspace','flags','subctx','reserved')]
assert C.sizeof(Engines)==340 and C.sizeof(Classes)==804 and C.sizeof(TSG)==32 and C.sizeof(Context)==16
class NotifierResult(C.Structure):
    _fields_=[(n,C.c_uint32) for n in ('token_match','timestamp_nonzero','info16','status')]
assert C.sizeof(NotifierResult)==16
class ContextDMA(C.Structure):
    _fields_=[(n,C.c_uint32) for n in ('subdevice','flags','memory','pad')]+[('offset',C.c_uint64),('limit',C.c_uint64)]
assert C.sizeof(ContextDMA)==32 and ContextDMA.offset.offset==16
class ChannelDesc(C.Structure):
    _fields_=[('base',C.c_uint64),('size',C.c_uint64),('address_space',C.c_uint32),('cache_attr',C.c_uint32)]
class Channel(C.Structure):
    _fields_=[('error',C.c_uint32),('buffer',C.c_uint32),('fifo_offset',C.c_uint64)]+[(n,C.c_uint32) for n in ('fifo_entries','flags','context','vaspace','handle_vaspace')]+[('userd',C.c_uint32*8),('userd_offset',C.c_uint64*8)]+[(n,C.c_uint32) for n in ('engine','cid','subdevice_id','ecc')]+[(n,ChannelDesc) for n in ('instance_mem','userd_mem','ramfc_mem','method_mem')]+[('phys_group',C.c_uint32),('internal_flags',C.c_uint32),('error_mem',ChannelDesc),('ecc_mem',ChannelDesc),('pid',C.c_uint32),('subpid',C.c_uint32),('encrypt_iv',C.c_uint32*3),('decrypt_iv',C.c_uint32*3),('nonce',C.c_uint32*8),('tpc_config',C.c_uint32)]
assert C.sizeof(Channel)==376 and Channel.userd_offset.offset==72 and Channel.tpc_config.offset==368
class SubmitResult(C.Structure):
    _fields_=[(n,C.c_uint32) for n in ('phase','published','doorbell','completed','value','put','token_match','timed_out','expected','waves','failure','reserved')]+[(n,C.c_uint64) for n in ('elapsed_ns','min_wave_ns','max_wave_ns','submit_ns','verify_ns')]
assert C.sizeof(SubmitResult)==88

def main():
    if sys.argv[1:] not in ([],['--execute-one'],['--execute-series'],['--execute-stress'],['--execute-wrap'],['--probe-engines'],['--execute-copy'],['--execute-vram']):return 2
    execute_vram=sys.argv[1:]==['--execute-vram']
    execute_copy=sys.argv[1:] in (['--execute-copy'],['--execute-vram'])
    execute_wrap=sys.argv[1:]==['--execute-wrap']
    execute_stress=sys.argv[1:]==['--execute-stress']
    execute_series=sys.argv[1:]==['--execute-series']
    probe_engines=sys.argv[1:]==['--probe-engines']
    execute_one=bool(sys.argv[1:]) and not probe_engines
    expected=4 if execute_vram else 2 if execute_copy else 1024 if execute_wrap else 256 if execute_stress else 16 if execute_series else 1
    expected_waves=4 if execute_vram else 2 if execute_copy else 4 if execute_wrap else 9 if execute_stress else 5 if execute_series else 1
    if sys.platform!='darwin' or os.geteuid()==0:return 2
    a=ABI(Path(__file__).resolve().parent/'build/libnvg_abi.dylib',guest_fd=True)
    lib=a.lib;host=C.CDLL(None)
    def resolve(name,ret,*args):
        addr,why=a.resolve(name,'libc.so.6',BASE,host)
        require(addr and why.startswith('linux_abi:nvg_guest_'),name)
        return C.CFUNCTYPE(ret,*args)(addr)
    op=resolve('open',C.c_int,C.c_char_p,C.c_int)
    close=resolve('close',C.c_int,C.c_int)
    ioctl=resolve('ioctl',C.c_int,C.c_int,C.c_ulong,C.c_void_p)
    err=lib.nvg_errno_location;err.restype=C.POINTER(C.c_int)
    stat=lib.nvg_nvrm_stats;stat.argtypes=[C.POINTER(Stats)];stat.restype=C.c_int
    def errno():return err().contents.value
    active=False;fd=-1;error=None;created=freed=0
    handles=[];info=Info();dev=Alloc();sub=Alloc();gfd=-1;gopen=0
    arch=Arch();name=Name();values={}
    results=[];va=VA();memory_failures=[]
    zero_verified=0; mapped=0;verified=0;bound=unbound=0;groups=contexts=0;channels=0;channel_controls=0;active_dma=None;extra_dma=None;scheduled=False;schedule_cycles=0;notifier_index_ok=False;notifier_read_ok=False;userd_checks=0
    execution=SubmitResult();submit_rc=None
    engine_handles=[];engine_results=[]
    submit=lib.nvg_guest_submit_vram if execute_vram else lib.nvg_guest_submit_copy if execute_copy else lib.nvg_guest_submit_wrap if execute_wrap else lib.nvg_guest_submit_stress if execute_stress else lib.nvg_guest_submit_series if execute_series else lib.nvg_guest_submit_probe;submit.argtypes=[C.c_int,C.POINTER(SubmitResult)];submit.restype=C.c_int
    stage_packet=lib.nvg_guest_packet_probe;stage_packet.argtypes=[C.c_int,C.POINTER(MapResult)];stage_packet.restype=C.c_int
    map_usermode=lib.nvg_guest_usermode_probe;map_usermode.argtypes=[C.c_int,C.POINTER(MapResult)];map_usermode.restype=C.c_int
    read_userd=lib.nvg_guest_userd_read;read_userd.argtypes=[C.c_int,C.POINTER(C.c_uint32)];read_userd.restype=C.c_int
    read_notifier=lib.nvg_guest_notifier_read;read_notifier.argtypes=[C.c_int,C.POINTER(NotifierResult)];read_notifier.restype=C.c_int
    zero=lib.nvg_guest_memory_zero;zero.argtypes=[C.c_int,C.c_uint32,C.POINTER(MapResult)];zero.restype=C.c_int
    roundtrip=lib.nvg_guest_memory_roundtrip;roundtrip.argtypes=[C.c_int,C.c_uint32,C.POINTER(MapResult)];roundtrip.restype=C.c_int
    alloc=Alloc(cls=0x41,status=0xffffffff);release=Free(status=0xffffffff)
    try:
        require(lib.nvg_guest_empty()==1,'namespace not empty')
        require(lib.nvg_nvrm_start_dma_probe()==0,'start refused');active=True
        fd=op(b'/dev/nvidiactl',2);require(fd>=3,'open refused')
        # K1: the RM allocates a device only for a process that has the GPU open (nv_is_gpu_accessible), as on Linux
        gfd=op(b'/dev/nvidia0',2);require(gfd>=3,'gpu open refused errno='+str(errno()));gopen=1
        version=Version(50,0,b'')
        require(ioctl(fd,0xc04846d2,C.byref(version))==0 and version.version==b'620.70.06','RM mismatch')
        require(ioctl(fd,0xc020462b,C.byref(alloc))==0,'alloc transport errno='+str(errno()))
        require(alloc.status==0 and alloc.object!=0,'RM alloc status=0x%x'%alloc.status)
        created=1;handles.append((alloc.object,0))
        card=Card()
        require(ioctl(fd,0xc04846c8,C.byref(card))==0 and card.valid==1,'card query')
        info=Info(gpu_id=card.gpu_id)
        q=Control(client=alloc.object,object=alloc.object,cmd=0x205,params=C.addressof(info),size=C.sizeof(info),status=0xffffffff)
        require(ioctl(fd,0xc020462a,C.byref(q))==0,'GPU ID query transport errno='+str(errno()))
        require(q.status==0,'GPU ID query RM status=0x%x'%q.status)
        d=Device(device=info.device,share=alloc.object)
        dev=Alloc(root=alloc.object,parent=alloc.object,cls=0x80,params=C.addressof(d),size=C.sizeof(d),status=0xffffffff)
        require(ioctl(fd,0xc020462b,C.byref(dev))==0,'device alloc transport errno='+str(errno()))
        require(dev.status==0 and dev.object,'device RM status=0x%x'%dev.status)
        created+=1;handles.append((dev.object,alloc.object))
        s=C.c_uint32(info.subdevice)
        sub=Alloc(root=alloc.object,parent=dev.object,cls=0x2080,params=C.addressof(s),size=C.sizeof(s),status=0xffffffff)
        require(ioctl(fd,0xc020462b,C.byref(sub))==0,'subdevice alloc transport errno='+str(errno()))
        require(sub.status==0 and sub.object,'subdevice RM status=0x%x'%sub.status)
        created+=1;handles.append((sub.object,dev.object))
        def query(command,payload):
            request=Control(client=alloc.object,object=sub.object,cmd=command,params=C.addressof(payload),
                            size=C.sizeof(payload),status=0xffffffff)
            require(ioctl(fd,0xc020462a,C.byref(request))==0,'control 0x%x transport errno=%d'%(command,errno()))
            require(request.status==0,'control 0x%x RM status=0x%x'%(command,request.status))
        query(0x20801701,arch)
        query(0x20800110,name)
        # Two known working batches from the reference driver's NVRM path. Heap free is
        # a snapshot, not a promise that all bytes can be allocated.
        for indices in ((7,5),(8,0x16)):
            fb=FB(count=len(indices))
            for j,index in enumerate(indices):fb.entries[j].index=index
            query(0x20801303,fb)
            for j,index in enumerate(indices):values[index]=int(fb.entries[j].data)*1024
        require(arch.architecture and name.name and values[7]>0 and values[8]>=values[7],
                'invalid physical capabilities')
        require(values[0x16]<=values[8],'inconsistent heap snapshot')
        def allocate(cls,params,parent=None):
            nonlocal created
            parent=dev.object if parent is None else parent
            x=Alloc(root=alloc.object,parent=parent,cls=cls,params=C.addressof(params) if params is not None else 0,
                    size=C.sizeof(params) if params is not None else 0,status=0xffffffff)
            rc=ioctl(fd,0xc020462b,C.byref(x))
            require(rc==0,'allocation 0x%x transport errno=%d'%(cls,errno()))
            if x.status:
                memory_failures.append('class=0x%x status=0x%x'%(cls,x.status))
                print('RM_ALLOC_REFUSED class=0x%x status=0x%x'%(cls,x.status),flush=True)
                return None
            require(x.object!=0,'missing allocation handle')
            created+=1;handles.append((x.object,parent))
            return x.object
        def release_one(handle,parent=None):
            nonlocal freed
            parent=dev.object if parent is None else parent
            req=Free(root=alloc.object,parent=parent,object=handle,status=0xffffffff)
            require(ioctl(fd,0xc0104629,C.byref(req))==0 and req.status==0,
                    'resource free handle=0x%x status=0x%x errno=%d'%(handle,req.status,errno()))
            handles.remove((handle,parent));freed+=1
        va=VA(flags=2,base=0x200000000)
        vh=allocate(0x90f1,va)
        if vh:print('NVRM_VASPACE PASS handle=0x%x base=0x%x limit_plus_one=0x%x big_page=%d'%(vh,va.base,va.size,va.big_page),flush=True)
        require(vh is not None,'VA missing')
        engines=Engines();classes=Classes()
        for cmd,obj,payload in ((0x20800170,sub.object,engines),(0x800292,dev.object,classes)):
            q=Control(client=alloc.object,object=obj,cmd=cmd,params=C.addressof(payload),size=C.sizeof(payload),status=0xffffffff)
            require(ioctl(fd,0xc020462a,C.byref(q))==0,'list transport cmd=0x%x errno=%d'%(cmd,errno()))
            require(q.status==0,'list RM cmd=0x%x status=0x%x'%(cmd,q.status))
        engine_ids=list(engines.ids[:engines.count]);class_ids=list(classes.ids[:classes.count])
        print('NVRM_ENGINE_LIST PASS count=%d ids=%s'%(engines.count,','.join(hex(i) for i in engine_ids)),flush=True)
        print('NVRM_CLASS_LIST PASS count=%d ids=%s'%(classes.count,','.join(hex(i) for i in class_ids)),flush=True)
        require(1 in engine_ids and 0xa06c in class_ids and 0x9067 in class_ids,'graphics group/context not advertised')
        # Create and explicitly free three groups and their synchronous contexts.
        # Keep the final pair alive across the DMA matrix to verify co-lifetime.
        group=context=None
        for cycle in range(3):
            group=allocate(0xa06c,TSG(vaspace=vh,engine=1))
            require(group is not None,'TSG refused')
            groups+=1
            cp=Context(vaspace=vh)
            context=allocate(0x9067,cp,parent=group)
            require(context is not None,'context share refused')
            contexts+=1
            print('NVRM_CHANNEL_GROUP PASS cycle=%d group=0x%x context=0x%x subctx=%d'%(cycle+1,group,context,cp.subctx),flush=True)
            if cycle!=2:
                release_one(context,parent=group);release_one(group)
        require(0xca6f in class_ids,'Blackwell GPFIFO not advertised')
        # Unscheduled channel only. Never touch USERD after channel allocation, ring a doorbell or submit.
        require(0xc461 in class_ids,'TURING_USERMODE_A not advertised')
        um=allocate(0xc461,None,parent=sub.object);require(um is not None,'USERMODE allocation refused')
        umresult=MapResult()
        rc=map_usermode(fd,C.byref(umresult))
        print('NVRM_USERMODE_MAP %s phase=%d rm_status=0x%x bytes=%d errno=%d mmio_access=false'%('PASS' if not rc else 'REFUSED',umresult.phase,umresult.status,umresult.bytes,errno() if rc else 0),flush=True)
        require(not rc,'USERMODE mapping refused')
        if not execute_one:release_one(um,parent=sub.object)
        ring=Memory(owner=alloc.object,attr=0x22800000,size=0x60000)
        rh=allocate(0x3e,ring);require(rh is not None,'ring refused')
        userd=Memory(owner=alloc.object,flags=0x10000,attr=0x18800000,size=0x80000)
        uh=allocate(0x40,userd);require(uh is not None,'USERD refused')
        notifier=Memory(owner=alloc.object,attr=0x22800000,size=4096)
        nh=allocate(0x3e,notifier);require(nh is not None,'notifier memory refused')
        # Zero only freshly allocated private memory, before RM creates
        # the channel and initializes its own USERD fields.
        for handle,size,label in ((rh,ring.size,'RING'),(uh,userd.size,'USERD'),(nh,notifier.size,'NOTIFIER')):
            result=MapResult()
            rc=zero(fd,handle,C.byref(result))
            print('NVRM_CHANNEL_%s_ZERO %s bytes=%d verified=%d phase=%d status=0x%x errno=%d'%(label,'PASS' if not rc else 'REFUSED',result.bytes,result.verified,result.phase,result.status,errno() if rc else 0),flush=True)
            require(not rc and result.verified==size*2,label+' zero initialization failed')
            zero_verified+=result.verified
        nd=ContextDMA(flags=0x20100000,memory=nh,limit=notifier.size-1)
        dh=allocate(0x2,nd);require(dh is not None,'notifier context DMA refused')
        print('NVRM_NOTIFIER_CONTEXT_DMA PASS handle=0x%x'%dh,flush=True)
        virt=Memory(owner=alloc.object,flags=0x80000,size=ring.size,vaspace=vh)
        vv=allocate(0x50a0,virt);require(vv is not None,'ring VA refused')
        qd=DmaMap(root=alloc.object,device=dev.object,dma=vv,memory=rh,length=ring.size,flags=24,status=0xffffffff)
        require(ioctl(fd,0xc0404657,C.byref(qd))==0 and qd.status==0,'ring bind refused status=0x%x errno=%d'%(qd.status,errno()))
        active_dma=(vv,rh,virt.offset)
        if execute_vram:
            video=Memory(owner=alloc.object,flags=0x10000,attr=0x18800000,size=65536)
            video_handle=allocate(0x40,video);require(video_handle is not None,'transfer VRAM allocation refused')
            result=MapResult();rc=zero(fd,video_handle,C.byref(result))
            require(not rc and result.bytes==65536 and result.verified==131072,'transfer VRAM zero proof refused')
            zero_verified+=result.verified
            video_va=Memory(owner=alloc.object,flags=0x80000,size=65536,vaspace=vh)
            video_virtual=allocate(0x50a0,video_va);require(video_virtual is not None,'transfer VRAM VA refused')
            vm=DmaMap(root=alloc.object,device=dev.object,dma=video_virtual,memory=video_handle,length=65536,flags=8,status=0xffffffff)
            require(ioctl(fd,0xc0404657,C.byref(vm))==0 and vm.status==0,'transfer VRAM bind refused status=0x%x errno=%d'%(vm.status,errno()))
            extra_dma=(video_virtual,video_handle,video_va.offset)
            print('NVRM_VRAM_TRANSFER_BIND PASS ram_va=0x%x vram_va=0x%x bytes=65536 zero_verified=131072'%(virt.offset,video_va.offset),flush=True)
        require(ring.size>=0x51000 and virt.size>=0x51000,'combined arena too small')
        print('NVRM_COMMAND_ARENA PASS ring_bytes=%d command_bytes=65536 semaphore_bytes=%d mapped_bytes=%d (reserved only)'%(4096 if execute_wrap else 262144,16384 if execute_wrap else 4096,ring.size),flush=True)
        from blackwell_packet import build_release,self_test
        self_test()
        packet,entry=build_release(virt.offset,virt.size)
        print('BLACKWELL_PACKET_PLAN PASS dwords=%d entries=%d staged=false gpu_execution=false'%(len(packet),len(entry)//2),flush=True)
        staged=MapResult()
        rc=stage_packet(fd,C.byref(staged))
        print('NVRM_PACKET_ROUNDTRIP %s bytes=%d verified=%d phase=%d rm_status=0x%x errno=%d restored_zero=%s gpu_execution=false'%('PASS' if not rc else 'REFUSED',staged.bytes,staged.verified,staged.phase,staged.status,errno() if rc else 0,not rc),flush=True)
        require(not rc and staged.verified==ring.size*4,'packet staging/remap/clear failed')
        ch=Channel(error=dh,fifo_offset=virt.offset,fifo_entries=512 if execute_wrap else 32768,flags=0x40,context=context,engine=1)
        ch.userd[0]=uh
        channel=allocate(0xca6f,ch,parent=group)
        if channel is not None:
            channels+=1
            print('NVRM_GPFIFO_ALLOC PASS handle=0x%x scheduled=false gpu_execution=false'%channel,flush=True)
            for cmd,value,label in ((0xa06f0104,1,'ENGINE_BIND'),(0xc36f010a,1,'TOKEN_INDEX'),(0xc36f0108,0,'WORK_TOKEN')):
                word=C.c_uint32(value)
                request=Control(client=alloc.object,object=channel,cmd=cmd,params=C.addressof(word),size=C.sizeof(word),status=0xffffffff)
                rc=ioctl(fd,0xc020462a,C.byref(request))
                print('NVRM_CHANNEL_%s %s transport=%d errno=%d rm_status=0x%x scheduled=false gpu_execution=false'%(label,'PASS' if rc==0 and request.status==0 else 'REFUSED',rc,errno() if rc else 0,request.status),flush=True)
                if cmd==0xc36f010a and rc==0:
                    notifier_index_ok=request.status==0
                    if not notifier_index_ok:continue # explicit RM refusal, default token still useful
                require(rc==0 and request.status==0,label+' refused')
                channel_controls+=1
                if cmd==0xc36f0108:print('NVRM_WORK_TOKEN_OBTAINED PASS rm_accepted=true return_word_nonzero=%s notifier_readback=false (opaque; not used)'%('true' if word.value else 'false'),flush=True)
            if notifier_index_ok and word.value:
                snapshot=NotifierResult()
                rc=read_notifier(fd,C.byref(snapshot))
                require(rc==0,'notifier readback transport errno=%d'%errno())
                notifier_read_ok=bool(snapshot.token_match and snapshot.timestamp_nonzero and snapshot.info16==0 and snapshot.status==0xffff)
                print('NVRM_NOTIFIER_READBACK %s token_match=%s timestamp_nonzero=%s info16=0x%x status=0x%x gpu_execution=false'%('PASS' if notifier_read_ok else 'REFUSED',bool(snapshot.token_match),bool(snapshot.timestamp_nonzero),snapshot.info16,snapshot.status),flush=True)
            def check_userd(label):
                nonlocal userd_checks
                value=C.c_uint32(0xffffffff)
                rc=read_userd(fd,C.byref(value))
                ok=rc==0 and value.value==0
                print('NVRM_USERD_GPPUT_%s %s value=%d errno=%d gpu_execution=false'%(label,'PASS' if ok else 'REFUSED',value.value,errno() if rc else 0),flush=True)
                require(ok,'empty channel GPPut verification failed')
                userd_checks+=1
            check_userd('BEFORE')
            if execute_one:require(notifier_read_ok,'token proof missing')
            # Default remains empty scheduling. Explicit mode submits once.
            for enabled in (1,0):
                payload=(C.c_uint8*3)(enabled,0,0)
                request=Control(client=alloc.object,object=channel,cmd=0xa06f0103,params=C.addressof(payload),size=3,status=0xffffffff)
                rc=ioctl(fd,0xc020462a,C.byref(request))
                ok=rc==0 and request.status==0
                if ok:scheduled=bool(enabled)
                print('NVRM_CHANNEL_SCHEDULE_%s %s transport=%d errno=%d rm_status=0x%x gpu_execution=false'%('ENABLE' if enabled else 'DISABLE','PASS' if ok else 'REFUSED',rc,errno() if rc else 0,request.status),flush=True)
                require(ok,'channel scheduling control refused')
                if enabled and (probe_engines or execute_copy):
                    for cls,label in (((0xcab5,'COPY'),) if execute_copy else ((0xcab5,'COPY'),(0x902d,'2D'),(0xce97,'3D'),(0xcec0,'COMPUTE'))):
                        if cls not in class_ids:
                            engine_results.append(False)
                            print('NVRM_ENGINE_OBJECT_%s REFUSED class=0x%x not_advertised=true'%(label,cls),flush=True)
                            continue
                        obj=allocate(cls,None,parent=channel)
                        engine_results.append(obj is not None)
                        if obj is not None:engine_handles.append(obj)
                        print('NVRM_ENGINE_OBJECT_%s %s class=0x%x handle=0x%x gpu_execution=false'%(label,'PASS' if obj is not None else 'REFUSED',cls,obj or 0),flush=True)
                if enabled and execute_one and (not execute_copy or engine_handles):
                    print('NVRM_SUBMIT START packets=%d waves=%d no_retry=true'%(expected,expected_waves),flush=True)
                    submit_rc=submit(fd,C.byref(execution))
                    print('NVRM_FIRST_SUBMIT_RESULT transport=%d errno=%d phase=%d published=%d doorbell=%d completed=%d semaphore=0x%x put=%d token_match=%d timed_out=%d'%(submit_rc,errno() if submit_rc else 0,execution.phase,execution.published,execution.doorbell,execution.completed,execution.value,execution.put,execution.token_match,execution.timed_out),flush=True)
            if execute_one:
                print('NVRM_SERIES_RESULT packets=%d/%d waves=%d doorbells=%d elapsed_us=%.3f min_wave_us=%.3f max_wave_us=%.3f failure=%d'%(execution.completed,expected,execution.waves,execution.doorbell,execution.elapsed_ns/1000,execution.min_wave_ns/1000,execution.max_wave_ns/1000,execution.failure),flush=True)
            if execute_copy:print('NVRM_COPY_TIMING submit_us=%.3f verify_us=%.3f elapsed_us=%.3f'%(execution.submit_ns/1000,execution.verify_ns/1000,execution.elapsed_ns/1000),flush=True)
            if execute_copy:print(('NVRM_VRAM_COPY_RESULT' if execute_vram else 'NVRM_COPY_RESULT')+' completed=%d/%d verified_bytes=%d failure=%d rm_status_or_class=0x%x'%(execution.completed,expected,execution.reserved if not execution.failure else 0,execution.failure,execution.reserved if execution.failure in (11,12) else 0),flush=True)
            if execute_wrap:print('NVRM_WRAP_RESULT completed=%d wraps=%d final_put=%d ring_entries=512'%(execution.completed,execution.completed//512,execution.put),flush=True)
            schedule_cycles+=1
            if not execute_one:check_userd('AFTER')
            for obj in reversed(engine_handles):release_one(obj,parent=channel)
            release_one(channel,parent=group)
            if execute_one:release_one(um,parent=sub.object)
        if execute_vram:
            u=DmaUnmap(root=alloc.object,device=dev.object,dma=video_virtual,memory=video_handle,dma_offset=video_va.offset,status=0xffffffff)
            require(ioctl(fd,0xc0304658,C.byref(u))==0 and u.status==0,'transfer VRAM unbind refused')
            extra_dma=None
            release_one(video_virtual);release_one(video_handle)
        u=DmaUnmap(root=alloc.object,device=dev.object,dma=vv,memory=rh,dma_offset=virt.offset,status=0xffffffff)
        require(ioctl(fd,0xc0304658,C.byref(u))==0 and u.status==0,'ring unbind refused')
        active_dma=None
        release_one(vv);release_one(dh);release_one(nh);release_one(uh);release_one(rh)
        require(channels==1,'unscheduled channel allocation refused; preserve real status')
        # Independent allocation classes; continue on explicit RM refusal,
        # never retry a transport-ambiguous operation. Small and bounded.
        for size in (4096,65536,1048576):
            for cls,flags,attr in ((0x3e,0,0x22800000),(0x40,0x10000,0x18800000)):
                m=Memory(owner=alloc.object,flags=flags,attr=attr,size=size)
                handle=allocate(cls,m)
                if handle:
                    require(vh is not None,'VA missing')
                    virt=Memory(owner=alloc.object,flags=0x80000,size=m.size,vaspace=vh)
                    virtual=allocate(0x50a0,virt)
                    require(virtual is not None,'virtual memory refused')
                    require(virt.offset>=va.base and virt.offset+m.size<=va.size,'VA outside allocation')
                    qd=DmaMap(root=alloc.object,device=dev.object,dma=virtual,memory=handle,length=m.size,
                              flags=24 if cls==0x3e else 8,status=0xffffffff)
                    require(ioctl(fd,0xc0404657,C.byref(qd))==0,'DMA map transport errno=%d'%errno())
                    require(qd.status==0,'DMA map RM status=0x%x'%qd.status)
                    bound+=1
                    active_dma=(virtual,handle,virt.offset)
                    print('NVRM_DMA_BIND PASS class=0x%x bytes=%d va=0x%x returned=0x%x'%(cls,m.size,virt.offset,qd.dma_offset),flush=True)
                    result=MapResult()
                    rc=roundtrip(fd,handle,C.byref(result))
                    print('NVRM_MAP_ROUNDTRIP %s class=0x%x requested=%d phase=%d status=0x%x bytes=%d verified=%d errno=%d' %
                          ('PASS' if not rc else 'REFUSED',cls,size,result.phase,result.status,result.bytes,result.verified,errno() if rc else 0),flush=True)
                    require(not rc and result.verified==m.size*2,'map roundtrip failed; no further physical operations')
                    mapped+=1;verified+=result.verified
                    u=DmaUnmap(root=alloc.object,device=dev.object,dma=virtual,memory=handle,dma_offset=virt.offset,status=0xffffffff)
                    require(ioctl(fd,0xc0304658,C.byref(u))==0,'DMA unmap transport errno=%d'%errno())
                    require(u.status==0,'DMA unmap RM status=0x%x'%u.status)
                    unbound+=1
                    active_dma=None
                    release_one(virtual)
                    release_one(handle)
                    results.append((cls,size,int(m.size)))
                    print('NVRM_MEMORY_CYCLE PASS class=0x%x requested=%d actual=%d freed=1'%(cls,size,m.size),flush=True)
        release_one(context,parent=group);release_one(group)
        if vh:release_one(vh)
        require(not memory_failures and len(results)==6 and vh is not None,'; '.join(memory_failures) or 'incomplete memory gate')
    except Exception as exc:error=str(exc)
    finally:
        cleanup_error=None
        for obj,parent in reversed(handles):
            # Free the channel first, then unbind before freeing its virtual
            # memory. On ambiguous transport, the VFD rejects further work.
            mapping=extra_dma if extra_dma and obj==extra_dma[0] else active_dma if active_dma and obj==active_dma[0] else None
            if mapping:
                virtual,physical,offset=mapping
                u=DmaUnmap(root=alloc.object,device=dev.object,dma=virtual,memory=physical,dma_offset=offset,status=0xffffffff)
                rc=ioctl(fd,0xc0304658,C.byref(u))
                if rc or u.status:
                    cleanup_error='DMA cleanup refused status=0x%x errno=%d'%(u.status,errno() if rc else 0)
                    break
                if mapping==extra_dma:extra_dma=None
                else:active_dma=None
                print('NVRM_DMA_FAILURE_CLEANUP PASS',flush=True)
            release=Free(root=alloc.object,parent=parent,object=obj,status=0xffffffff)
            rc=ioctl(fd,0xc0104629,C.byref(release))
            if rc or release.status:
                cleanup_error='free failed handle=0x%x status=0x%x errno=%d'%(obj,release.status,errno() if rc else 0)
                break
            freed+=1
        if cleanup_error:
            print('NVRM_CLEANUP REFUSED '+cleanup_error,file=sys.stderr,flush=True)
            error=(error+'; ' if error else '')+cleanup_error
        elif error:
            print('NVRM_CLEANUP %s created=%d freed=%d'%('PASS' if created==freed and active_dma is None and extra_dma is None else 'INCOMPLETE',created,freed),flush=True)
        if gfd>=0 and close(gfd):error=error or 'gpu close failed'
        if fd>=0 and close(fd):error=error or 'close failed'
        if active and lib.nvg_nvrm_stop():error=error or 'stop failed'
    s=Stats()
    require(stat(C.byref(s))==0,'stats failed')
    if not error and (s.opened-gopen,s.closed-gopen,s.last_io_status,lib.nvg_guest_empty())!=((32,32,0,1) if execute_vram else (29,29,0,1) if execute_one else (26,26,0,1)):
        error='physical counters'
    if not error and (created,freed)!=(29+len(engine_handles)+2*execute_vram,29+len(engine_handles)+2*execute_vram):error='incomplete hierarchy'
    print('NVRM_RM_HIERARCHY_PROBE %s root=0x%x device=0x%x subdevice=0x%x device_instance=%d subdevice_instance=%d created=%d freed=%d opened=%d closed=%d last_io=0x%x gpu_execution=false' %
          ('REFUSED' if error else 'PASS',alloc.object,dev.object,sub.object,info.device,info.subdevice,created,freed,s.opened,s.closed,s.last_io_status))
    print('NVRM_RM_CAPABILITY_PROBE %s name=%r architecture=0x%x implementation=0x%x revision=0x%x subrevision=0x%x physical_vram_bytes=%d bar1_bytes=%d total_video_bytes=%d heap_free_bytes=%d gpu_execution=false' %
          ('REFUSED' if error else 'PASS',name.name,arch.architecture,arch.implementation,arch.revision,
           arch.subrevision,values.get(7,0),values.get(5,0),values.get(8,0),values.get(0x16,0)))
    print('NVRM_RM_MEMORY_PROBE %s cycles=%d created=%d freed=%d failures=%d gpu_execution=false' %
          ('REFUSED' if error else 'PASS',len(results),created,freed,len(memory_failures)))
    if not error and mapped!=6:error='incomplete mapping matrix'
    print('NVRM_RM_MAPPING_PROBE %s cycles=%d bytes_verified=%d gpu_execution=false' %
          ('REFUSED' if error else 'PASS',mapped,verified))
    if not error and (bound,unbound)!=(6,6):error='incomplete DMA matrix'
    print('NVRM_RM_DMA_PROBE %s bound=%d unbound=%d bytes_cpu_verified=%d gpu_execution=false' %
          ('REFUSED' if error else 'PASS',bound,unbound,verified))
    if not error and (groups,contexts)!=(3,3):error='incomplete channel preparation'
    print('NVRM_RM_CHANNEL_PREP_PROBE %s groups=%d contexts=%d created=%d freed=%d gpu_execution=false' %
          ('REFUSED' if error else 'PASS',groups,contexts,created,freed))
    print('NVRM_RM_GPFIFO_PROBE %s channels=%d created=%d freed=%d scheduled=false gpu_execution=false'%('REFUSED' if error else 'PASS',channels,created,freed))
    if not error and zero_verified!=0x1c2000+0x20000*execute_vram:error='incomplete zero verification'
    print('NVRM_CHANNEL_ZERO_PROBE %s bytes_verified=%d scheduled=false gpu_execution=false'%('REFUSED' if error else 'PASS',zero_verified))
    if not error and channel_controls!=(3 if notifier_index_ok else 2):error='incomplete channel controls'
    print('NVRM_RM_CHANNEL_CONTROL_PROBE %s controls=%d scheduled=false gpu_execution=false'%('REFUSED' if error else 'PASS',channel_controls))
    if not error and (schedule_cycles!=1 or scheduled):error='incomplete scheduling lifecycle'
    print(('NVRM_SUBMIT_SCHEDULE_PROBE' if execute_one else 'NVRM_EMPTY_SCHEDULE_PROBE')+' %s cycles=%d scheduled=%s gpu_execution=false'%('REFUSED' if error else 'PASS',schedule_cycles,'true' if scheduled else 'false'),flush=True)
    print('NVRM_NOTIFIER_PROBE %s index_accepted=%s gpu_execution=false'%('REFUSED' if error or not notifier_index_ok else 'PASS','true' if notifier_index_ok else 'false'),flush=True)
    if not error and not notifier_index_ok:error='notifier index rejected despite valid default token and cleanup'
    if not error and userd_checks!=(1 if execute_one else 2):error='incomplete GPPut verification'
    if not error and not notifier_read_ok:error='notifier slot did not confirm returned token/status'
    if probe_engines:
        if not error and (len(engine_results)!=4 or not all(engine_results)):error='one or more engine objects refused; see RM status'
        print('NVRM_ENGINE_OBJECT_PROBE %s accepted=%d/4 cleanup=%s gpu_execution=false'%('REFUSED' if error else 'PASS',sum(engine_results),str(created==freed and s.opened==s.closed).lower()),flush=True)
    if execute_one:
        if not error and (submit_rc!=0 or execution.failure or execution.timed_out or execution.completed!=expected or execution.value!=0x13579bdf+expected-1 or (execute_copy and execution.reserved!=(32768 if execute_vram else 16384))):error='GPU release sequence not confirmed; no retry'
        print(('NVRM_GPU_VRAM_PROBE' if execute_vram else 'NVRM_GPU_COPY_PROBE' if execute_copy else 'NVRM_GPU_WRAP_PROBE' if execute_wrap else 'NVRM_GPU_STRESS_PROBE' if execute_stress else 'NVRM_GPU_SERIES_PROBE' if execute_series else 'NVRM_GPU_RELEASE_PROBE')+' %s gpu_execution=%s cleanup=%s'%('REFUSED' if error else 'PASS',str(bool(execution.completed)).lower(),str(created==freed and s.opened==s.closed).lower()),flush=True)
    if error:print(error,file=sys.stderr)
    return 2 if error else 0
if __name__=='__main__':raise SystemExit(main())
