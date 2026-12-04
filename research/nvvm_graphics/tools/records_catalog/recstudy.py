import subprocess, sys, struct, os, re
sys.path.insert(0,os.path.join(os.path.dirname(os.path.abspath(__file__)),'..')); import glvc
P=os.environ.get('PROBE','/home/user/nv/probe_stages3'); L=os.environ.get('NVLIB','/home/user/nv/L')
MODEL={'vert':0,'frag':4,'comp':5}
def build(name, src, stage):
    d=os.environ.get('RECDIR','/tmp/rec'); os.makedirs(d,exist_ok=True); f=f'{d}/{name}.{stage}'; open(f,'w').write(src)
    r=subprocess.run(['glslangValidator','-V','--target-env','vulkan1.3','-o',f+'.spv',f],capture_output=True,text=True)
    if r.returncode: print(r.stdout); return None
    env=dict(os.environ,NOTRACE='1',COPY='creq:8<out:20',STAGES='lower,glvc',GLVCOUT=f+'.glvc')
    subprocess.run([P,L,'3',f'in:0=@{f}.spv','in:70=smain',f'in:78=d{MODEL[stage]}','creq:10=d1200','in:48=L2:700'],env=env,capture_output=True)
    if not os.path.exists(f+'.glvc'): print('== %s: NO GLVC (lower failed)'%name); return None
    g=glvc.split(open(f+'.glvc','rb').read())
    open(f+'.bc','wb').write(g['bc'])
    ll=subprocess.run(['llvm-dis-18',f+'.bc','-o','-'],capture_output=True,text=True).stdout
    m=re.search(r'!glvc\.bindings = !\{!(\d+)\}',ll); names=[]
    if m:
        node=re.search(r'^!%s = !\{(.*)\}$'%m.group(1),ll,re.M).group(1)
        names=re.findall(r'@([\w.]+)',node)
    n=g['info']['entry_points']; t=g['tables']
    recs=[struct.unpack('<66I',t[1+264*i:1+264*(i+1)]) for i in range(n)]
    nb=g['info']['binding_records']; brs=[struct.unpack('<66I',t[1+264*n+264*i:1+264*n+264*(i+1)]) for i in range(nb)]
    return names, recs, brs, g
def show(name, src, stage, only=None):
    res=build(name,src,stage)
    if not res: return
    names,recs,brs,g=res
    print(f'== {name}  bindings={names} binding_records={len(brs)}')
    import re as _re
    y=g['yaml'].decode(); print('  ', ' | '.join(l.strip() for l in y.splitlines() if _re.match(r'^(valueBindings|TypeIdBindings)',l)))
    for i,r in enumerate(recs):
        print(f'  rec{i:<2d}', ' '.join(f'{j}:{v:x}' for j,v in enumerate(r) if v not in (0,0xffffffff)))
    for i,r in enumerate(brs):
        print(f'  [brec{i}]', ' '.join(f'{j}:{v:x}' for j,v in enumerate(r) if v not in (0,0xffffffff)))
