"""Stage 144: minimal, deterministic SPIR-V 1.0 binary assembler.

Only the opcodes needed by the offscreen graphics gates are encoded. The
module is standard SPIR-V input for the proprietary NVIDIA ICD; NAK is never
involved. Every module is checked structurally (header, word counts, id
bound, single definition of each id) before it is handed to the driver."""
import struct

MAGIC=0x07230203
VERSION_1_0=0x00010000
GENERATOR=0  # unregistered tool

OP=dict(Capability=17,FOrdGreaterThan=186,Select=169,ExtInstImport=11,MemoryModel=14,EntryPoint=15,ExecutionMode=16,
        Decorate=71,MemberDecorate=72,TypeVoid=19,TypeBool=20,TypeInt=21,TypeFloat=22,
        TypeVector=23,TypeMatrix=24,TypeImage=25,TypeSampledImage=27,TypeArray=28,
        TypeRuntimeArray=29,TypeStruct=30,TypePointer=32,TypeFunction=33,Constant=43,
        ConstantComposite=44,SpecConstant=50,Function=54,FunctionEnd=56,Variable=59,Load=61,
        Store=62,AccessChain=65,CompositeConstruct=80,CompositeExtract=81,
        ImageSampleImplicitLod=87,ConvertSToF=111,ConvertUToF=112,FNegate=127,IAdd=128,FAdd=129,
        IMul=132,FMul=133,FSub=131,FDiv=136,VectorTimesScalar=142,MatrixTimesVector=145,Dot=148,
        ExtInst=12,Label=248,Return=253,Name=5)
DEC=dict(Block=2,BufferBlock=3,ColMajor=5,ArrayStride=6,MatrixStride=7,BuiltIn=11,Flat=14,
         NonWritable=24,Location=30,Binding=33,DescriptorSet=34,Offset=35,SpecId=1)
BUILTIN=dict(Position=0,VertexIndex=42,InstanceIndex=43,FragCoord=15,GlobalInvocationId=28)
STORAGE=dict(UniformConstant=0,Input=1,Uniform=2,Output=3,Function=7,PushConstant=9,StorageBuffer=12)
MODEL=dict(Vertex=0,Fragment=4,GLCompute=5)

def _string(s):
    b=s.encode()+b'\0'
    b+=b'\0'*((-len(b))%4)
    return list(struct.unpack('<%dI'%(len(b)//4),b))

class Module:
    """Symbolic ids: any str operand that starts with '%' is an id."""
    def __init__(self):
        self.ids={};self.sections=[[] for _ in range(9)]
    def id(self,name):
        if name not in self.ids:self.ids[name]=len(self.ids)+1
        return self.ids[name]
    def _words(self,operands):
        out=[]
        for v in operands:
            if isinstance(v,str) and v.startswith('%'):out.append(self.id(v))
            elif isinstance(v,str):out+=_string(v)
            elif isinstance(v,float):out.append(struct.unpack('<I',struct.pack('<f',v))[0])
            else:
                if not 0<=v<1<<32:raise ValueError('SPIR-V literal out of range')
                out.append(v)
        return out
    def emit(self,section,op,*operands):
        words=self._words(operands)
        n=len(words)+1
        if n>=1<<16:raise ValueError('SPIR-V instruction too long')
        self.sections[section].append([(n<<16)|OP[op]]+words)
    # Logical layout sections (SPIR-V 2.4).
    def cap(self,c):self.emit(0,'Capability',c)
    def ext(self,result,name):self.emit(1,'ExtInstImport',result,name)
    def memory_model(self):self.emit(2,'MemoryModel',0,1)  # Logical, GLSL450
    def entry(self,model,fn,name,*iface):self.emit(3,'EntryPoint',MODEL[model],fn,name,*iface)
    def mode(self,fn,mode,*lits):self.emit(4,'ExecutionMode',fn,mode,*lits)
    def name(self,target,text):self.emit(5,'Name',target,text)
    def decorate(self,target,dec,*lits):self.emit(6,'Decorate',target,DEC[dec],*lits)
    def member_decorate(self,target,member,dec,*lits):self.emit(6,'MemberDecorate',target,member,DEC[dec],*lits)
    def type(self,op,result,*operands):self.emit(7,op,result,*operands)
    def const(self,op,rtype,result,*operands):self.emit(7,op,rtype,result,*operands)
    def var(self,ptype,result,storage):self.emit(7,'Variable',ptype,result,STORAGE[storage])
    def code(self,op,*operands):self.emit(8,op,*operands)
    def assemble(self):
        body=[w for sec in self.sections for ins in sec for w in ins]
        words=[MAGIC,VERSION_1_0,GENERATOR,len(self.ids)+1,0]+body
        blob=struct.pack('<%dI'%len(words),*words)
        validate(blob)
        return blob

RESULT_AT={k:1 for k in ('ExtInstImport','TypeVoid','TypeBool','TypeInt','TypeFloat','TypeVector','TypeMatrix',
    'TypeImage','TypeSampledImage','TypeArray','TypeRuntimeArray','TypeStruct','TypePointer','TypeFunction','Label')}
RESULT_AT.update({k:2 for k in ('Constant','ConstantComposite','SpecConstant','Function','Variable','Load','AccessChain',
    'CompositeConstruct','CompositeExtract','ImageSampleImplicitLod','ConvertSToF','ConvertUToF','FNegate','IAdd','FAdd','IMul',
    'FMul','FSub','FDiv','VectorTimesScalar','MatrixTimesVector','Dot','ExtInst','FOrdGreaterThan','Select')})
NAMES={v:k for k,v in OP.items()}
def validate(blob):
    """Structural validation: header, instruction bounds, ids < bound and
    each result id defined exactly once. Not a substitute for spirv-val
    semantics, so the driver result is always recorded as-is."""
    if len(blob)%4 or len(blob)<20:raise ValueError('SPIR-V size')
    w=struct.unpack('<%dI'%(len(blob)//4),blob)
    if w[0]!=MAGIC or w[1]!=VERSION_1_0 or w[4]!=0:raise ValueError('SPIR-V header')
    bound=w[3];i=5;defined=set();functions=0;ends=0;entry=0
    while i<len(w):
        n=w[i]>>16;op=w[i]&0xffff
        if n==0 or i+n>len(w):raise ValueError('SPIR-V word count at %d'%i)
        name=NAMES.get(op)
        if name is None:raise ValueError('SPIR-V opcode %d not reviewed'%op)
        at=RESULT_AT.get(name)
        if at is not None:
            rid=w[i+at]
            if not 0<rid<bound or rid in defined:raise ValueError('SPIR-V result id %d'%rid)
            defined.add(rid)
        functions+=name=='Function';ends+=name=='FunctionEnd';entry+=name=='EntryPoint'
        i+=n
    if functions!=ends or not functions or not entry:raise ValueError('SPIR-V function structure')
    if len(defined)!=bound-1:raise ValueError('SPIR-V ids referenced but never defined: %d of %d'%(len(defined),bound-1))
    return True

def _common(m,float_vec=True):
    m.cap(1)  # Shader
    m.memory_model()
    m.type('TypeVoid','%void');m.type('TypeFunction','%fnvoid','%void')
    m.type('TypeFloat','%f32',32);m.type('TypeVector','%v4','%f32',4)
    m.type('TypeInt','%i32',32,1);m.type('TypeInt','%u32',32,0)

def vertex_triangle(positions,colors):
    """Three hard-coded clip-space vertices indexed by gl_VertexIndex, with a
    per-vertex color output at location 0 (no vertex buffers)."""
    if len(positions)!=3 or len(colors)!=3:raise ValueError('triangle needs three vertices')
    m=Module();_common(m)
    m.entry('Vertex','%main','main','%pv','%vid','%color')
    m.decorate('%vid','BuiltIn',BUILTIN['VertexIndex'])
    m.member_decorate('%PerVertex',0,'BuiltIn',BUILTIN['Position'])
    m.decorate('%PerVertex','Block')
    m.decorate('%color','Location',0)
    m.const('Constant','%u32','%u3',3)
    m.type('TypeArray','%arr','%v4','%u3')
    m.type('TypeStruct','%PerVertex','%v4')
    m.type('TypePointer','%p_out_pv',STORAGE['Output'],'%PerVertex')
    m.type('TypePointer','%p_in_i32',STORAGE['Input'],'%i32')
    m.type('TypePointer','%p_out_v4',STORAGE['Output'],'%v4')
    m.type('TypePointer','%p_fn_arr',STORAGE['Function'],'%arr')
    m.type('TypePointer','%p_fn_v4',STORAGE['Function'],'%v4')
    m.const('Constant','%i32','%i0',0)
    floats={}
    def f(v):
        v=float(v)
        key='%%f_%08x'%struct.unpack('<I',struct.pack('<f',v))[0]
        if key not in floats:floats[key]=v;m.const('Constant','%f32',key,v)
        return key
    vecs=[]
    for tag,rows in (('p',positions),('c',colors)):
        names=[]
        for k,row in enumerate(rows):
            if len(row)!=4:raise ValueError('vec4 expected')
            comps=[f(x) for x in row]
            m.const('ConstantComposite','%v4','%%%s%d'%(tag,k),*comps);names.append('%%%s%d'%(tag,k))
        m.const('ConstantComposite','%arr','%%%sarr'%tag,*names);vecs.append(names)
    m.var('%p_out_pv','%pv','Output');m.var('%p_in_i32','%vid','Input');m.var('%p_out_v4','%color','Output')
    m.code('Function','%void','%main',0,'%fnvoid');m.code('Label','%entry')
    m.code('Variable','%p_fn_arr','%posv',STORAGE['Function'],'%parr')
    m.code('Variable','%p_fn_arr','%colv',STORAGE['Function'],'%carr')
    m.code('Load','%i32','%i','%vid')
    m.code('AccessChain','%p_fn_v4','%pp','%posv','%i');m.code('Load','%v4','%p','%pp')
    m.code('AccessChain','%p_out_v4','%dst','%pv','%i0');m.code('Store','%dst','%p')
    m.code('AccessChain','%p_fn_v4','%cp','%colv','%i');m.code('Load','%v4','%c','%cp')
    m.code('Store','%color','%c')
    m.code('Return');m.code('FunctionEnd')
    return m.assemble()

def fragment_passthrough():
    """Writes the interpolated location-0 input to color attachment 0."""
    m=Module();_common(m)
    m.entry('Fragment','%main','main','%cin','%out')
    m.mode('%main',7)  # OriginUpperLeft
    m.decorate('%cin','Location',0);m.decorate('%out','Location',0)
    m.type('TypePointer','%p_in_v4',STORAGE['Input'],'%v4')
    m.type('TypePointer','%p_out_v4',STORAGE['Output'],'%v4')
    m.var('%p_in_v4','%cin','Input');m.var('%p_out_v4','%out','Output')
    m.code('Function','%void','%main',0,'%fnvoid');m.code('Label','%entry')
    m.code('Load','%v4','%c','%cin');m.code('Store','%out','%c')
    m.code('Return');m.code('FunctionEnd')
    return m.assemble()

def vertex_mvp_tint():
    """layout(set=0,binding=0) uniform U{mat4 mvp;}; push_constant{vec4 tint;};
    in vec3 pos(0), vec3 col(1); out vec4 color(0) = vec4(col,1)*tint;
    gl_Position = mvp*vec4(pos,1)."""
    m=Module();_common(m)
    m.entry('Vertex','%main','main','%pv','%pos','%col','%color')
    m.member_decorate('%PerVertex',0,'BuiltIn',BUILTIN['Position']);m.decorate('%PerVertex','Block')
    m.decorate('%pos','Location',0);m.decorate('%col','Location',1);m.decorate('%color','Location',0)
    m.member_decorate('%U',0,'ColMajor');m.member_decorate('%U',0,'Offset',0);m.member_decorate('%U',0,'MatrixStride',16)
    m.decorate('%U','Block');m.decorate('%ubo','DescriptorSet',0);m.decorate('%ubo','Binding',0)
    m.member_decorate('%PC',0,'Offset',0);m.decorate('%PC','Block')
    m.type('TypeVector','%v3','%f32',3);m.type('TypeMatrix','%m4','%v4',4)
    m.type('TypeStruct','%PerVertex','%v4');m.type('TypeStruct','%U','%m4');m.type('TypeStruct','%PC','%v4')
    m.type('TypePointer','%p_out_pv',STORAGE['Output'],'%PerVertex')
    m.type('TypePointer','%p_in_v3',STORAGE['Input'],'%v3')
    m.type('TypePointer','%p_out_v4',STORAGE['Output'],'%v4')
    m.type('TypePointer','%p_u',STORAGE['Uniform'],'%U');m.type('TypePointer','%p_u_m4',STORAGE['Uniform'],'%m4')
    m.type('TypePointer','%p_pc',STORAGE['PushConstant'],'%PC');m.type('TypePointer','%p_pc_v4',STORAGE['PushConstant'],'%v4')
    m.const('Constant','%i32','%i0',0);m.const('Constant','%f32','%one',1.0)
    m.var('%p_out_pv','%pv','Output');m.var('%p_in_v3','%pos','Input');m.var('%p_in_v3','%col','Input')
    m.var('%p_out_v4','%color','Output');m.var('%p_u','%ubo','Uniform');m.var('%p_pc','%pc','PushConstant')
    m.code('Function','%void','%main',0,'%fnvoid');m.code('Label','%entry')
    m.code('Load','%v3','%p3','%pos')
    for k,c in enumerate('xyz'):m.code('CompositeExtract','%f32','%p'+c,'%p3',k)
    m.code('CompositeConstruct','%v4','%p4','%px','%py','%pz','%one')
    m.code('AccessChain','%p_u_m4','%mp','%ubo','%i0');m.code('Load','%m4','%mvp','%mp')
    m.code('MatrixTimesVector','%v4','%clip','%mvp','%p4')
    m.code('AccessChain','%p_out_v4','%dst','%pv','%i0');m.code('Store','%dst','%clip')
    m.code('Load','%v3','%c3','%col')
    for k,c in enumerate('rgb'):m.code('CompositeExtract','%f32','%c'+c,'%c3',k)
    m.code('CompositeConstruct','%v4','%c4','%cr','%cg','%cb','%one')
    m.code('AccessChain','%p_pc_v4','%tp','%pc','%i0');m.code('Load','%v4','%tint','%tp')
    m.code('FMul','%v4','%out','%c4','%tint');m.code('Store','%color','%out')
    m.code('Return');m.code('FunctionEnd')
    return m.assemble()

def vertex_quad_uv(rect):
    """Two triangles covering rect=(x0,y0,x1,y1) in clip space, emitting
    vec2 uv (location 0) from (0,0) at (x0,y0) to (1,1) at (x1,y1)."""
    x0,y0,x1,y1=rect
    corners=[(x0,y0,0,0),(x1,y0,1,0),(x1,y1,1,1),(x0,y0,0,0),(x1,y1,1,1),(x0,y1,0,1)]
    m=Module();_common(m)
    m.entry('Vertex','%main','main','%pv','%vid','%uv')
    m.decorate('%vid','BuiltIn',BUILTIN['VertexIndex'])
    m.member_decorate('%PerVertex',0,'BuiltIn',BUILTIN['Position']);m.decorate('%PerVertex','Block')
    m.decorate('%uv','Location',0)
    m.type('TypeVector','%v2','%f32',2)
    m.const('Constant','%u32','%u6',6)
    m.type('TypeArray','%arr4','%v4','%u6');m.type('TypeArray','%arr2','%v2','%u6')
    m.type('TypeStruct','%PerVertex','%v4')
    m.type('TypePointer','%p_out_pv',STORAGE['Output'],'%PerVertex')
    m.type('TypePointer','%p_in_i32',STORAGE['Input'],'%i32')
    m.type('TypePointer','%p_out_v4',STORAGE['Output'],'%v4');m.type('TypePointer','%p_out_v2',STORAGE['Output'],'%v2')
    m.type('TypePointer','%p_fn_arr4',STORAGE['Function'],'%arr4');m.type('TypePointer','%p_fn_arr2',STORAGE['Function'],'%arr2')
    m.type('TypePointer','%p_fn_v4',STORAGE['Function'],'%v4');m.type('TypePointer','%p_fn_v2',STORAGE['Function'],'%v2')
    m.const('Constant','%i32','%i0',0)
    fl={}
    def f(v):
        k='%%f_%08x'%struct.unpack('<I',struct.pack('<f',float(v)))[0]
        if k not in fl:fl[k]=1;m.const('Constant','%f32',k,float(v))
        return k
    pos=[];uvs=[]
    for i,(x,y,u,v) in enumerate(corners):
        m.const('ConstantComposite','%v4','%%P%d'%i,f(x),f(y),f(0),f(1));pos.append('%%P%d'%i)
        m.const('ConstantComposite','%v2','%%T%d'%i,f(u),f(v));uvs.append('%%T%d'%i)
    m.const('ConstantComposite','%arr4','%parr',*pos);m.const('ConstantComposite','%arr2','%tarr',*uvs)
    m.var('%p_out_pv','%pv','Output');m.var('%p_in_i32','%vid','Input');m.var('%p_out_v2','%uv','Output')
    m.code('Function','%void','%main',0,'%fnvoid');m.code('Label','%entry')
    m.code('Variable','%p_fn_arr4','%pvar',STORAGE['Function'],'%parr')
    m.code('Variable','%p_fn_arr2','%tvar',STORAGE['Function'],'%tarr')
    m.code('Load','%i32','%i','%vid')
    m.code('AccessChain','%p_fn_v4','%pp','%pvar','%i');m.code('Load','%v4','%p','%pp')
    m.code('AccessChain','%p_out_v4','%dst','%pv','%i0');m.code('Store','%dst','%p')
    m.code('AccessChain','%p_fn_v2','%tp','%tvar','%i');m.code('Load','%v2','%t','%tp')
    m.code('Store','%uv','%t')
    m.code('Return');m.code('FunctionEnd')
    return m.assemble()

def fragment_texture():
    """out = texture(sampler2D(set 0, binding 0), uv)."""
    m=Module();_common(m)
    m.entry('Fragment','%main','main','%uv','%out')
    m.mode('%main',7)
    m.decorate('%uv','Location',0);m.decorate('%out','Location',0)
    m.decorate('%tex','DescriptorSet',0);m.decorate('%tex','Binding',0)
    m.type('TypeVector','%v2','%f32',2)
    m.type('TypeImage','%img','%f32',1,0,0,0,1,0)
    m.type('TypeSampledImage','%simg','%img')
    m.type('TypePointer','%p_uc',STORAGE['UniformConstant'],'%simg')
    m.type('TypePointer','%p_in_v2',STORAGE['Input'],'%v2');m.type('TypePointer','%p_out_v4',STORAGE['Output'],'%v4')
    m.var('%p_uc','%tex','UniformConstant');m.var('%p_in_v2','%uv','Input');m.var('%p_out_v4','%out','Output')
    m.code('Function','%void','%main',0,'%fnvoid');m.code('Label','%entry')
    m.code('Load','%simg','%s','%tex');m.code('Load','%v2','%c','%uv')
    m.code('ImageSampleImplicitLod','%v4','%r','%s','%c');m.code('Store','%out','%r')
    m.code('Return');m.code('FunctionEnd')
    return m.assemble()


def vertex_instanced_lit():
    """UBO {mat4 viewproj; vec4 light;}; per-vertex pos(0), normal(1);
    per-instance offset(2), color(3). color = col*(0.25+0.75*max(dot(n,L),0))."""
    m=Module();_common(m)
    m.ext('%glsl','GLSL.std.450')
    m.entry('Vertex','%main','main','%pv','%pos','%nrm','%off','%col','%color')
    m.member_decorate('%PerVertex',0,'BuiltIn',BUILTIN['Position']);m.decorate('%PerVertex','Block')
    for k,n in enumerate(('%pos','%nrm','%off','%col')):m.decorate(n,'Location',k)
    m.decorate('%color','Location',0)
    m.member_decorate('%U',0,'ColMajor');m.member_decorate('%U',0,'Offset',0);m.member_decorate('%U',0,'MatrixStride',16)
    m.member_decorate('%U',1,'Offset',64);m.decorate('%U','Block');m.decorate('%ubo','DescriptorSet',0);m.decorate('%ubo','Binding',0)
    m.type('TypeVector','%v3','%f32',3);m.type('TypeMatrix','%m4','%v4',4)
    m.type('TypeStruct','%PerVertex','%v4');m.type('TypeStruct','%U','%m4','%v4')
    m.type('TypePointer','%p_out_pv',STORAGE['Output'],'%PerVertex');m.type('TypePointer','%p_in_v3',STORAGE['Input'],'%v3')
    m.type('TypePointer','%p_out_v4',STORAGE['Output'],'%v4');m.type('TypePointer','%p_u',STORAGE['Uniform'],'%U')
    m.type('TypePointer','%p_u_m4',STORAGE['Uniform'],'%m4');m.type('TypePointer','%p_u_v4',STORAGE['Uniform'],'%v4')
    m.const('Constant','%i32','%i0',0);m.const('Constant','%i32','%i1',1)
    m.const('Constant','%f32','%one',1.0);m.const('Constant','%f32','%zero',0.0)
    m.const('Constant','%f32','%amb',0.25);m.const('Constant','%f32','%dif',0.75)
    m.var('%p_out_pv','%pv','Output')
    for n in ('%pos','%nrm','%off','%col'):m.var('%p_in_v3',n,'Input')
    m.var('%p_out_v4','%color','Output');m.var('%p_u','%ubo','Uniform')
    m.code('Function','%void','%main',0,'%fnvoid');m.code('Label','%entry')
    m.code('Load','%v3','%p3','%pos');m.code('Load','%v3','%o3','%off');m.code('FAdd','%v3','%w3','%p3','%o3')
    for k,c in enumerate('xyz'):m.code('CompositeExtract','%f32','%w'+c,'%w3',k)
    m.code('CompositeConstruct','%v4','%w4','%wx','%wy','%wz','%one')
    m.code('AccessChain','%p_u_m4','%mp','%ubo','%i0');m.code('Load','%m4','%vp','%mp')
    m.code('MatrixTimesVector','%v4','%clip','%vp','%w4')
    m.code('AccessChain','%p_out_v4','%dst','%pv','%i0');m.code('Store','%dst','%clip')
    m.code('AccessChain','%p_u_v4','%lp','%ubo','%i1');m.code('Load','%v4','%l4','%lp')
    for k,c in enumerate('xyz'):m.code('CompositeExtract','%f32','%l'+c,'%l4',k)
    m.code('CompositeConstruct','%v3','%l3','%lx','%ly','%lz')
    m.code('Load','%v3','%n3','%nrm');m.code('Dot','%f32','%nl','%n3','%l3')
    m.code('ExtInst','%f32','%cl','%glsl',40,'%nl','%zero')  # FMax
    m.code('FMul','%f32','%d','%cl','%dif');m.code('FAdd','%f32','%k','%d','%amb')
    m.code('Load','%v3','%c3','%col');m.code('VectorTimesScalar','%v3','%lit','%c3','%k')
    for k,c in enumerate('rgb'):m.code('CompositeExtract','%f32','%o'+c,'%lit',k)
    m.code('CompositeConstruct','%v4','%out','%or','%og','%ob','%one');m.code('Store','%color','%out')
    m.code('Return');m.code('FunctionEnd')
    return m.assemble()

def compute_scale_add(local=64):
    """layout(local_size_x=local) in; layout(constant_id=0) const uint K=1;
    buffer B{uint v[];}  (set 0, binding 0): v[i] = v[i]*K + i."""
    m=Module();_common(m)
    m.entry('GLCompute','%main','main','%gid')
    m.mode('%main',17,local,1,1)  # LocalSize
    m.decorate('%gid','BuiltIn',BUILTIN['GlobalInvocationId'])
    m.decorate('%K','SpecId',0)
    m.decorate('%rta','ArrayStride',4);m.member_decorate('%B',0,'Offset',0);m.decorate('%B','BufferBlock')
    m.decorate('%buf','DescriptorSet',0);m.decorate('%buf','Binding',0)
    m.type('TypeVector','%uv3','%u32',3)
    m.type('TypeRuntimeArray','%rta','%u32');m.type('TypeStruct','%B','%rta')
    m.type('TypePointer','%p_b',STORAGE['Uniform'],'%B');m.type('TypePointer','%p_u',STORAGE['Uniform'],'%u32')
    m.type('TypePointer','%p_in_uv3',STORAGE['Input'],'%uv3')
    m.const('Constant','%i32','%i0',0);m.const('SpecConstant','%u32','%K',1)
    m.var('%p_b','%buf','Uniform');m.var('%p_in_uv3','%gid','Input')
    m.code('Function','%void','%main',0,'%fnvoid');m.code('Label','%entry')
    m.code('Load','%uv3','%g','%gid');m.code('CompositeExtract','%u32','%x','%g',0)
    m.code('AccessChain','%p_u','%ep','%buf','%i0','%x');m.code('Load','%u32','%v','%ep')
    m.code('IMul','%u32','%vk','%v','%K');m.code('IAdd','%u32','%r','%vk','%x');m.code('Store','%ep','%r')
    m.code('Return');m.code('FunctionEnd')
    return m.assemble()


def _pbr_ubo(m):
    """UBO {mat4 viewproj; vec4 cam; vec4 light_pos; vec4 light_color;}."""
    m.member_decorate('%U',0,'ColMajor');m.member_decorate('%U',0,'Offset',0);m.member_decorate('%U',0,'MatrixStride',16)
    for k in (1,2,3):m.member_decorate('%U',k,'Offset',48+16*k)
    m.decorate('%U','Block');m.decorate('%ubo','DescriptorSet',0);m.decorate('%ubo','Binding',0)
    m.type('TypeVector','%v3','%f32',3);m.type('TypeMatrix','%m4','%v4',4)
    m.type('TypeStruct','%U','%m4','%v4','%v4','%v4')
    m.type('TypePointer','%p_u',STORAGE['Uniform'],'%U');m.type('TypePointer','%p_u_m4',STORAGE['Uniform'],'%m4')
    m.type('TypePointer','%p_u_v4',STORAGE['Uniform'],'%v4')
    m.type('TypePointer','%p_in_v3',STORAGE['Input'],'%v3')
    for k in range(4):m.const('Constant','%i32','%%i%d'%k,k)

def _ssa(m):
    n=[0];consts={}
    def op(name,ty,*args):
        n[0]+=1;r='%%s%d'%n[0];m.code(name,ty,r,*args);return r
    def f(v):
        v=float(v);key='%%k_%08x'%struct.unpack('<I',struct.pack('<f',v))[0]
        if key not in consts:consts[key]=1;m.const('Constant','%f32',key,v)
        return key
    def v3(v):
        key='%%k3_%08x'%struct.unpack('<I',struct.pack('<f',float(v)))[0]
        if key not in consts:c=f(v);consts[key]=1;m.const('ConstantComposite','%v3',key,c,c,c)
        return key
    return op,f,v3

def vertex_pbr():
    """in vec3 pos(0), nrm(1), albedo(2), mat(3) -> out world pos, normal,
    albedo, material (locations 0..3); gl_Position = viewproj*vec4(pos,1)."""
    m=Module();_common(m)
    m.entry('Vertex','%main','main','%pv','%pos','%nrm','%alb','%mat','%owp','%onr','%oal','%oma')
    m.member_decorate('%PerVertex',0,'BuiltIn',BUILTIN['Position']);m.decorate('%PerVertex','Block')
    for k,(i,o) in enumerate((('%pos','%owp'),('%nrm','%onr'),('%alb','%oal'),('%mat','%oma'))):
        m.decorate(i,'Location',k);m.decorate(o,'Location',k)
    _pbr_ubo(m)
    m.type('TypeStruct','%PerVertex','%v4')
    m.type('TypePointer','%p_out_pv',STORAGE['Output'],'%PerVertex');m.type('TypePointer','%p_out_v4',STORAGE['Output'],'%v4')
    m.type('TypePointer','%p_out_v3',STORAGE['Output'],'%v3')
    m.var('%p_out_pv','%pv','Output');m.var('%p_u','%ubo','Uniform')
    for n in ('%pos','%nrm','%alb','%mat'):m.var('%p_in_v3',n,'Input')
    for n in ('%owp','%onr','%oal','%oma'):m.var('%p_out_v3',n,'Output')
    op,f,_=_ssa(m)
    m.code('Function','%void','%main',0,'%fnvoid');m.code('Label','%entry')
    p=op('Load','%v3','%pos')
    xyz=[op('CompositeExtract','%f32',p,k) for k in range(3)]
    w4=op('CompositeConstruct','%v4',*xyz,f(1.0))
    vp=op('Load','%m4',op('AccessChain','%p_u_m4','%ubo','%i0'))
    clip=op('MatrixTimesVector','%v4',vp,w4)
    m.code('Store',op('AccessChain','%p_out_v4','%pv','%i0'),clip)
    m.code('Store','%owp',p)
    for i,o in (('%nrm','%onr'),('%alb','%oal'),('%mat','%oma')):m.code('Store',o,op('Load','%v3',i))
    m.code('Return');m.code('FunctionEnd')
    return m.assemble()

PI=3.14159265358979
def fragment_pbr():
    """Cook-Torrance: GGX D, Smith-Schlick G (k=(r+1)^2/8), Schlick F with
    F0=mix(0.04,albedo,metallic), Lambert diffuse, point light, ambient
    0.03*albedo, Reinhard c/(c+1). Lambert + Blinn-Phong, then Reinhard."""
    m=Module();_common(m);m.ext('%glsl','GLSL.std.450')
    m.entry('Fragment','%main','main','%iwp','%inr','%ial','%ima','%out')
    m.mode('%main',7)
    for k,n in enumerate(('%iwp','%inr','%ial','%ima')):m.decorate(n,'Location',k)
    m.decorate('%out','Location',0)
    _pbr_ubo(m)
    m.type('TypePointer','%p_out_v4',STORAGE['Output'],'%v4')
    m.var('%p_u','%ubo','Uniform');m.var('%p_out_v4','%out','Output')
    for n in ('%iwp','%inr','%ial','%ima'):m.var('%p_in_v3',n,'Input')
    op,f,v3=_ssa(m)
    X=lambda ty,n,*a:op('ExtInst',ty,'%glsl',n,*a)
    norm=lambda v:X('%v3',69,v)
    fmax=lambda a,b:X('%f32',40,a,b)
    m.code('Function','%void','%main',0,'%fnvoid');m.code('Label','%entry')
    def ubo3(k):
        v=op('Load','%v4',op('AccessChain','%p_u_v4','%ubo','%%i%d'%k))
        return op('CompositeConstruct','%v3',*[op('CompositeExtract','%f32',v,i) for i in range(3)])
    wp=op('Load','%v3','%iwp');nr=op('Load','%v3','%inr');alb=op('Load','%v3','%ial');mat=op('Load','%v3','%ima')
    met=op('CompositeExtract','%f32',mat,0);r=op('CompositeExtract','%f32',mat,1)
    cam,lp,lc=ubo3(1),ubo3(2),ubo3(3)
    N=norm(nr);V=norm(op('FSub','%v3',cam,wp));L=norm(op('FSub','%v3',lp,wp));H=norm(op('FAdd','%v3',V,L))
    NdL=fmax(op('Dot','%f32',N,L),f(0.0));NdV=fmax(op('Dot','%f32',N,V),f(1e-4))
    NdH=fmax(op('Dot','%f32',N,H),f(0.0));VdH=fmax(op('Dot','%f32',V,H),f(0.0))
    a=op('FMul','%f32',r,r);a2=op('FMul','%f32',a,a)
    d=op('FAdd','%f32',op('FMul','%f32',op('FMul','%f32',NdH,NdH),op('FSub','%f32',a2,f(1.0))),f(1.0))
    D=op('FDiv','%f32',a2,op('FMul','%f32',f(PI),op('FMul','%f32',d,d)))
    rp=op('FAdd','%f32',r,f(1.0));k=op('FMul','%f32',op('FMul','%f32',rp,rp),f(0.125));omk=op('FSub','%f32',f(1.0),k)
    G1=lambda x:op('FDiv','%f32',x,op('FAdd','%f32',op('FMul','%f32',x,omk),k))
    G=op('FMul','%f32',G1(NdV),G1(NdL))
    metv=op('CompositeConstruct','%v3',met,met,met)
    F0=X('%v3',46,v3(0.04),alb,metv)  # FMix
    om=op('FSub','%f32',f(1.0),VdH);o2=op('FMul','%f32',om,om);p5=op('FMul','%f32',op('FMul','%f32',o2,o2),om)
    F=op('FAdd','%v3',F0,op('VectorTimesScalar','%v3',op('FSub','%v3',v3(1.0),F0),p5))
    den=op('FAdd','%f32',op('FMul','%f32',op('FMul','%f32',f(4.0),NdV),NdL),f(1e-4))
    spec=op('VectorTimesScalar','%v3',F,op('FDiv','%f32',op('FMul','%f32',D,G),den))
    kd=op('VectorTimesScalar','%v3',op('FSub','%v3',v3(1.0),F),op('FSub','%f32',f(1.0),met))
    diff=op('VectorTimesScalar','%v3',op('FMul','%v3',kd,alb),f(1/PI))
    c=op('VectorTimesScalar','%v3',op('FMul','%v3',op('FAdd','%v3',diff,spec),lc),NdL)
    c=op('FAdd','%v3',c,op('VectorTimesScalar','%v3',alb,f(0.03)))
    t=op('FDiv','%v3',c,op('FAdd','%v3',c,v3(1.0)))
    out=op('CompositeConstruct','%v4',*[op('CompositeExtract','%f32',t,i) for i in range(3)],f(1.0))
    m.code('Store','%out',out)
    m.code('Return');m.code('FunctionEnd')
    return m.assemble()
