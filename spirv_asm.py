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
        IMul=132,FMul=133,FSub=131,VectorTimesScalar=142,MatrixTimesVector=145,Dot=148,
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
    'FMul','FSub','VectorTimesScalar','MatrixTimesVector','Dot','ExtInst','FOrdGreaterThan','Select')})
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
