#!/usr/bin/env python3
"""Stage 146: SPIR-V 1.4 compute shader for test_rt_probe.c, emitted word by word (no glslang on the Mac).

GLSL equivalent (local size 16x16, one workgroup, 256 rays):
    uvec2 g = gl_GlobalInvocationID.xy;
    vec3 o = vec3((vec2(g) + 0.5) * 0.125 - 1.0, -1.0);
    rayQueryInitializeEXT(q, tlas, gl_RayFlagsOpaqueEXT, 0xFF, o, 0.0, vec3(0, 0, 1), 10.0);
    rayQueryProceedEXT(q);                       // opaque geometry: one call commits the closest hit
    bool hit = rayQueryGetIntersectionTypeEXT(q, true) == gl_RayQueryCommittedIntersectionTriangleEXT;
    out[2i] = hit ? 1 : 0;  out[2i+1] = hit ? floatBitsToUint(rayQueryGetIntersectionTEXT(q, true)) : 0;
No control flow: the miss value is chosen with OpSelect. Writes native/inproc/rt_probe_spv.h."""
import struct,sys
from pathlib import Path
OP=dict(Extension=10,ExtInstImport=11,MemoryModel=14,EntryPoint=15,ExecutionMode=16,Capability=17,TypeVoid=19,TypeBool=20,
        TypeInt=21,TypeFloat=22,TypeVector=23,TypeRuntimeArray=29,TypeStruct=30,TypePointer=32,TypeFunction=33,Constant=43,
        ConstantComposite=44,Function=54,FunctionEnd=56,Variable=59,Load=61,Store=62,AccessChain=65,CompositeConstruct=80,
        CompositeExtract=81,ConvertUToF=112,IAdd=128,FAdd=129,FSub=131,IMul=132,FMul=133,Bitcast=124,Select=169,IEqual=170,
        Decorate=71,MemberDecorate=72,Label=248,Return=253,TypeRayQueryKHR=4472,RayQueryInitializeKHR=4473,
        RayQueryProceedKHR=4477,RayQueryGetIntersectionTypeKHR=4479,TypeAccelerationStructureKHR=5341,
        RayQueryGetIntersectionTKHR=6018)
ids={}
def i(n):
    if n not in ids:ids[n]=len(ids)+1
    return ids[n]
def s(t):
    b=t.encode()+b'\0';b+=b'\0'*((-len(b))%4);return list(struct.unpack('<%dI'%(len(b)//4),b))
def w(v):
    if isinstance(v,str) and v.startswith('%'):return [i(v)]
    if isinstance(v,str):return s(v)
    if isinstance(v,float):return [struct.unpack('<I',struct.pack('<f',v))[0]]
    return [v]
code=[]
def emit(op,*a):
    ws=[x for v in a for x in w(v)];code.append([(len(ws)+1)<<16|OP[op]]+ws)
emit('Capability',1);emit('Capability',4472)
emit('Extension','SPV_KHR_ray_query')
emit('MemoryModel',0,1)
emit('EntryPoint',5,'%main','main','%gid','%tlas','%out')
emit('ExecutionMode','%main',17,16,16,1)
emit('Decorate','%gid',11,28)
emit('Decorate','%tlas',34,0);emit('Decorate','%tlas',33,0)
emit('Decorate','%out',34,0);emit('Decorate','%out',33,1)
emit('Decorate','%rta',6,4);emit('Decorate','%Out',2);emit('MemberDecorate','%Out',0,35,0)
emit('TypeVoid','%void');emit('TypeFunction','%fn','%void');emit('TypeBool','%bool')
emit('TypeInt','%u32',32,0);emit('TypeFloat','%f32',32)
emit('TypeVector','%v3u','%u32',3);emit('TypeVector','%v3f','%f32',3)
emit('TypePointer','%p_in_v3u',1,'%v3u')
emit('TypeAccelerationStructureKHR','%as');emit('TypePointer','%p_as',0,'%as')
emit('TypeRayQueryKHR','%rq');emit('TypePointer','%p_rq',7,'%rq')
emit('TypeRuntimeArray','%rta','%u32');emit('TypeStruct','%Out','%rta')
emit('TypePointer','%p_out',12,'%Out');emit('TypePointer','%p_sb_u32',12,'%u32')
for n,v in (('%c0',0),('%c1',1),('%c2',2),('%c16',16),('%cff',0xff)):emit('Constant','%u32',n,v)
for n,v in (('%half',0.5),('%eighth',0.125),('%f1',1.0),('%fm1',-1.0),('%f0',0.0),('%f10',10.0)):emit('Constant','%f32',n,v)
emit('ConstantComposite','%v3f','%dir','%f0','%f0','%f1')
emit('Variable','%p_in_v3u','%gid',1);emit('Variable','%p_as','%tlas',0);emit('Variable','%p_out','%out',12)
emit('Function','%void','%main',0,'%fn');emit('Label','%entry')
emit('Variable','%p_rq','%q',7)
emit('Load','%v3u','%g','%gid')
emit('CompositeExtract','%u32','%gx','%g',0);emit('CompositeExtract','%u32','%gy','%g',1)
for a in 'xy':
    emit('ConvertUToF','%f32','%f'+a,'%g'+a);emit('FAdd','%f32','%a'+a,'%f'+a,'%half')
    emit('FMul','%f32','%b'+a,'%a'+a,'%eighth');emit('FSub','%f32','%'+a,'%b'+a,'%f1')
emit('CompositeConstruct','%v3f','%orig','%x','%y','%fm1')
emit('Load','%as','%asv','%tlas')
emit('RayQueryInitializeKHR','%q','%asv','%c1','%cff','%orig','%f0','%dir','%f10')
emit('RayQueryProceedKHR','%bool','%proceed','%q')
emit('RayQueryGetIntersectionTypeKHR','%u32','%type','%q','%c1')
emit('IEqual','%bool','%hit','%type','%c1')
emit('RayQueryGetIntersectionTKHR','%f32','%t','%q','%c1')
emit('Bitcast','%u32','%tb','%t')
emit('Select','%u32','%v0','%hit','%c1','%c0');emit('Select','%u32','%v1','%hit','%tb','%c0')
emit('IMul','%u32','%row','%gy','%c16');emit('IAdd','%u32','%idx','%row','%gx')
emit('IMul','%u32','%i0','%idx','%c2');emit('IAdd','%u32','%i1','%i0','%c1')
emit('AccessChain','%p_sb_u32','%p0','%out','%c0','%i0');emit('Store','%p0','%v0')
emit('AccessChain','%p_sb_u32','%p1','%out','%c0','%i1');emit('Store','%p1','%v1')
emit('Return');emit('FunctionEnd')
words=[0x07230203,0x00010400,0,len(ids)+1,0]+[x for c in code for x in c]
out=Path(sys.argv[1] if len(sys.argv)>1 else Path(__file__).with_name('rt_probe_spv.h'))
body=',\n'.join(', '.join('0x%08x'%x for x in words[k:k+8]) for k in range(0,len(words),8))
out.write_text('/* Generated by gen_rt_probe_spv.py; do not edit. SPIR-V 1.4, %d words, id bound %d. */\n'
               'static const uint32_t rt_probe_spv[] = {\n%s\n};\n'%(len(words),len(ids)+1,body))
print('RT_PROBE_SPV %d words bound %d -> %s'%(len(words),len(ids)+1,out))
