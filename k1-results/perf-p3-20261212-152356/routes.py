import re
from collections import Counter,defaultdict
BOOT='2026-12-12 15:09:43'
for name,f in (('desde el arranque 15:09:43',lambda d:d>=BOOT),('arranque anterior (antes de 15:09:43)',lambda d:d<BOOT)):
    R=Counter();U=defaultdict(set);why=Counter();G=defaultdict(lambda:[0,set(),0]);first=last=None
    for l in open('log-30m.txt',errors='replace'):
        m=re.match(r'(\S+ \S+) +\S+ +(.+?)\[(\d+):\w+\].*?IOSurface (\d+) plane (\d+)(.*)',l)
        if not m or not f(m[1]): continue
        d,proc,pid,s,pl,rest=m.groups(); first=first or d; last=d
        route='P3' if 'by the CPU route' in rest else 'P2' if 'by the copy route' in rest else '?'
        fs=re.match(r' (\S+) (\d+x\d+): by',rest); fs=f'{fs[1]} {fs[2]}' if fs else '-'
        if 'lays a linear' in rest:
            a=re.search(r'rows of (\d+) bytes at offset \d+, not the (\d+)',rest); w='pitch'; det=f'{a[2]}->{a[1]}' if a else ''
        elif 'refused the import' in rest: w='import rechazado -2 (granted 0)' if 'granted 0' in rest else 'import rechazado -2 (granted>0)'; det=''
        else: w=rest.split("routes: ")[-1].split('refused: ')[-1].strip()[:110]; det=''
        R[route]+=1;U[route].add((pid,s,pl));why[route,w]+=1
        g=G[proc,route,fs,w,det]; g[0]+=1; g[1].add((pid,s,pl))
    print(f'## {name}  [{first} .. {last}]\n')
    for r in R: print(f'- {r}: {R[r]} texturas, {len(U[r])} planos de IOSurface distintos (pid+id+plano)')
    for k,v in why.most_common(): print(f'  - {k[0]} {k[1]}: {v}')
    print('\n| proceso | ruta | formato tamaño | motivo | pitch memoria->driver | texturas | planos |\n|---|---|---|---|---|---|---|')
    for k,v in sorted(G.items(),key=lambda x:-x[1][0]): print('|',' | '.join(k),'|',v[0],'|',len(v[1]),'|')
    print()
