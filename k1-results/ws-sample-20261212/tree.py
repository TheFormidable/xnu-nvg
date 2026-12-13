import re,sys
from collections import Counter
IDLE=('mach_msg2_trap','cvwait','workq_kern','semaphore_timedwait','poll ','poll  ')
L=open('ws-sample.txt',errors='replace').read().split('Total number in stack')[0].split('\n')
N=[]
for l in L:
    m=re.match(r'^([ +!:|]*?)(\d+) (.*)$',l)
    if m: N.append((len(m[1]),int(m[2]),re.sub(r'\s+\[0x.*','',m[3]).strip()))
# self time per node, path
st=[];self_=[];kids=[0]*len(N);par=[-1]*len(N)
for i,(d,c,f) in enumerate(N):
    while st and N[st[-1]][0]>=d: st.pop()
    if st: par[i]=st[-1];kids[st[-1]]+=c
    st.append(i)
inc=Counter();th=Counter();leafs=Counter();tops=Counter();excl={}
def fn(s): return re.sub(r' \+ [\d,.]+$','',s)
for i,(d,c,f) in enumerate(N):
    s=c-kids[i]
    if s<=0: continue
    p=[];j=i
    while j>=0: p.append(j);j=par[j]
    t=N[p[-1]][2]
    g=fn(f); wait=any(x in g+' ' for x in IDLE)
    chain=[fn(N[x][2]) for x in p[:-1]]
    ours=any('NVGMetal' in x or 'libnvg' in x for x in chain)
    if wait and not any('xnvg_rm' in x or 'xnvg_unmap' in x or 'xnvg_map' in x for x in chain): continue
    th[t]+=s; tops[('*espera/IPC ' if wait else '')+g]+=s
    for x in set(chain): inc[x,t]+=s
print('== hilos (no espera ociosa)');[print(v,k) for k,v in th.most_common(8)]
print('== hojas');[print(v,k[:140]) for k,v in tops.most_common(22)]
print('== inclusivo');[print(v,k[1][:14],k[0][:150]) for k,v in inc.most_common(110)]
print('== categorias por hilo (exclusivas, la primera que case desde la hoja)')
cat=Counter();ct=Counter();depth=Counter()
def cl(ch,wait):
    s=' < '.join(ch)
    if 'memmove' in ch[0]: return 'memmove en '+('nvg_present_commit (P3)' if 'nvg_present' in s else 'otro')
    if 'bzero' in ch[0]: return 'bzero en '+('nvg_buffer_create (P3)' if 'nvg_buffer_create' in s else 'otro')
    for k,n in (('native_heap','RM: reservar memoria (NVG_HEAP)'),('free_root','RM: liberar memoria'),('unbind_dma','RM: desmapear VA'),('bind_dma','RM: mapear VA'),('xnvg_unmap','RM: quitar mapa CPU'),('xnvg_map','RM: mapa CPU')):
        if any(x.startswith(k+' ') for x in ch): return n
    if 'IOSurfaceLock' in s or 'IOSurfaceClient' in s: return 'IOSurface'
    if 'mutexwait' in ch[0]: return 'espera de mutex'
    if any('libnvg_abi' in x for x in ch): return 'libnvg_abi resto'
    if '???' in ch[0] or (len(ch)>1 and all('???' in x for x in ch[1:2])): return 'ICD NVIDIA (binario sin simbolos)'
    if any('NVGMetal' in x for x in ch[:6]): return 'NVGMetal resto'
    if any('SkyLight' in x or 'QuartzCore' in x or 'CoreDisplay' in x for x in ch): return 'SkyLight/CoreAnimation/CoreDisplay'
    return 'otro'
for i,(d,c,f) in enumerate(N):
    s=c-kids[i]
    if s<=0: continue
    p=[];j=i
    while j>=0: p.append(j);j=par[j]
    ch=[fn(N[x][2]) for x in p[:-1]]
    if not ch: continue
    w=any(x in ch[0]+' ' for x in IDLE)
    if w and not any(y in x for x in ch for y in ('xnvg_rm','xnvg_unmap','xnvg_map')): continue
    k=cl(ch,w);t=N[p[-1]][2][:28];cat[k]+=s;ct[t,k]+=s
T=sum(cat.values());print('total',T)
for k,v in cat.most_common(): print(f'{v} {100*v/T:.1f}% {k}')
print('-- por hilo');[print(v,k) for k,v in ct.most_common(24)]
