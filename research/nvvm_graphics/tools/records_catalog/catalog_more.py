import sys, json
import os; sys.path.insert(0,os.path.dirname(os.path.abspath(__file__))); import recstudy
exec(open(os.path.join(os.path.dirname(os.path.abspath(__file__)),'catalog.py')).read().split('cases={}')[0])
cases={}
def C(name, decl, body): cases[name]=H+decl+'\nvoid main(){'+body+'}\n'
for ty,coord,v in [('image1DArray','ivec2(1)','vec4(1)'),('imageCubeArray','ivec3(1)','vec4(1)'),('image2DMS','ivec2(1),0','vec4(1)'),('image2DMSArray','ivec3(1),0','vec4(1)')]:
    for p,vv in [('',v),('i','i'+v),('u','u'+v)]:
        C(f'img_{p}{ty}',f'layout(set=0,binding=482) uniform writeonly {p}{ty} im;',f'imageStore(im,{coord},{vv}); o=vec4(0);')
for ty,coord,v in [('image1D','1','vec4(1)'),('image3D','ivec3(1)','vec4(1)'),('imageCube','ivec3(1)','vec4(1)'),('image2DArray','ivec3(1)','vec4(1)'),('imageBuffer','1','vec4(1)')]:
    for p,vv in [('i','i'+v),('u','u'+v)]:
        C(f'img_{p}{ty}',f'layout(set=0,binding=482) uniform writeonly {p}{ty} im;',f'imageStore(im,{coord},{vv}); o=vec4(0);')
for ty,s,c in [('textureCube','samplerCubeShadow','vec4(0.5)'),('texture2DArray','sampler2DArrayShadow','vec4(0.5)'),('texture1D','sampler1DShadow','vec3(0.5)'),('textureCubeArray','samplerCubeArrayShadow','vec4(0.5),0.5')]:
    C('shadow_'+ty,f'layout(set=0,binding=37) uniform {ty} t; layout(set=0,binding=165) uniform samplerShadow s;',f'o=vec4(texture({s}(t,s),{c}));')
out=json.load(open(os.environ.get('CATALOG','catalog.json')))
for n,src in cases.items():
    r=recstudy.build(n,src,'frag')
    if not r: print('FAIL',n); continue
    names,recs,brs,g=r; y=g['yaml'].decode()
    out[n]={'src':src,'globals':names,'recs':[list(x) for x in recs],'brecs':[list(x) for x in brs],'valueBindings':[l for l in y.splitlines() if l.startswith('valueBindings')][0]}
    print(n, ' || '.join(' '.join(f'{j}:{v:x}' for j,v in enumerate(x) if v not in (0,0xffffffff)) for x in recs if x[2]!=0x500004))
json.dump(out,open(os.environ.get('CATALOG','catalog.json'),'w'))
