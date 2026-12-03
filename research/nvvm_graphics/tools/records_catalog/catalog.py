# Regenerate NVIDIA's reference GLVC records: GLSL -> glslang -> NVIDIA lowering (probe_stages) -> records.
# usage: CATALOG=out.json python3 catalog.py && CATALOG=out.json python3 catalog_more.py
import sys, json, struct
import os; sys.path.insert(0,os.path.dirname(os.path.abspath(__file__))); import recstudy
recstudy_dir='/tmp/rec'
H='#version 460\n#extension GL_EXT_shader_explicit_arithmetic_types_int64 : require\n#extension GL_EXT_scalar_block_layout : require\n#extension GL_EXT_samplerless_texture_functions : require\nlayout(location=0) out vec4 o;\n'
cases={}
def C(name, decl, body): cases[name]=H+decl+'\nvoid main(){'+body+'}\n'
C('tbl_ubo_std140_s0','layout(set=0,binding=640) uniform T { uint64_t a[31]; } t;','o=vec4(float(t.a[3]));')
C('tbl_ubo_scalar_s0','layout(set=0,binding=640,scalar) uniform T { uint64_t a[31]; } t;','o=vec4(float(t.a[3]));')
C('tbl_ubo_scalar_s1','layout(set=1,binding=640,scalar) uniform T { uint64_t a[31]; } t;','o=vec4(float(t.a[3]));')
C('tbl_ssbo_ro','layout(set=0,binding=640,std430) readonly buffer T { uint64_t a[31]; } t;','o=vec4(float(t.a[3]));')
C('tbl_ssbo_rw','layout(set=0,binding=640,std430) buffer T { uint64_t a[31]; } t;','t.a[2]=7ul; o=vec4(float(t.a[3]));')
C('pc_u12','layout(push_constant,std430) uniform P { uint w[12]; } p;','o=vec4(float(p.w[5]));')
C('pc_u12_scalar','layout(push_constant,scalar) uniform P { uint w[12]; } p;','o=vec4(float(p.w[5]));')
C('tex_unused','layout(set=0,binding=33) uniform texture2D t;','o=vec4(0);')
for ty,tid,coord in [('texture1D','t1','0'),('texture2D','t2','ivec2(0)'),('texture3D','t3','ivec3(0)'),('textureCube',None,None),
                     ('texture1DArray','t1a','ivec2(0)'),('texture2DArray','t2a','ivec3(0)'),('textureCubeArray',None,None),
                     ('texture2DMS','t2ms','ivec2(0),0'),('texture2DMSArray','t2msa','ivec3(0),0'),('textureBuffer','tb','0')]:
    for pre in ['','i','u']:
        nm=pre+ty
        if coord is None: C('tex_'+nm,f'layout(set=0,binding=37) uniform {nm} t; layout(set=0,binding=165) uniform sampler s;',
                            f'o=vec4(texture({pre}sampler{ty[7:]}(t,s),vec{4 if "Array" in ty else 3}(0.5)));')
        else:
            lod='' if ('MS' in ty or 'Buffer' in ty) else ',0'
            C('tex_'+nm,f'layout(set=0,binding=37) uniform {nm} t;',f'o=vec4(texelFetch(t,{coord}{lod}));')
C('sampler','layout(set=0,binding=37) uniform texture2D t; layout(set=0,binding=165) uniform sampler s;','o=texture(sampler2D(t,s),vec2(0.5));')
C('sampler_shadow','layout(set=0,binding=37) uniform texture2D t; layout(set=0,binding=165) uniform samplerShadow s;','o=vec4(texture(sampler2DShadow(t,s),vec3(0.5)));')
for ty,coord,v in [('image1D','0','vec4(1)'),('image2D','ivec2(1)','vec4(1)'),('image3D','ivec3(1)','vec4(1)'),('image2DArray','ivec3(1)','vec4(1)'),
                   ('imageBuffer','1','vec4(1)'),('imageCube','ivec3(1)','vec4(1)'),('uimage2D','ivec2(1)','uvec4(1)'),('iimage2D','ivec2(1)','ivec4(1)')]:
    for fmt in ['rgba8','']:
        if fmt=='' : q='writeonly '
        else: q=''
        f2 = fmt if not ty.startswith(('uimage','iimage')) or fmt=='' else ('rgba8ui' if ty[0]=='u' else 'rgba8i')
        lay=f'set=0,binding=482'+(','+f2 if f2 else '')
        C(f'img_{ty}_{fmt or "nofmt"}',f'layout({lay}) uniform {q}{ty} im;',f'imageStore(im,{coord},{v}); o=vec4(0);')
C('img_r32ui_atomic','layout(set=0,binding=482,r32ui) uniform uimage2D im;','o=vec4(float(imageAtomicAdd(im,ivec2(1),1u)));')
C('img_rw_load','layout(set=0,binding=482,rgba8) uniform image2D im;','o=imageLoad(im,ivec2(1));')
out={}
for n,src in cases.items():
    r=recstudy.build(n,src,'frag')
    if not r: out[n]=None; print('FAIL',n); continue
    names,recs,brs,g=r
    y=g['yaml'].decode()
    vb=[l for l in y.splitlines() if l.startswith('valueBindings')][0]
    out[n]={'src':src,'globals':names,'recs':[list(x) for x in recs],'brecs':[list(x) for x in brs],'valueBindings':vb}
    print(n, ' || '.join(' '.join(f'{j}:{v:x}' for j,v in enumerate(x) if v not in (0,0xffffffff) and j not in ()) for x in recs if x[2]!=0x500004))
json.dump(out,open(os.environ.get('CATALOG','catalog.json'),'w'))
