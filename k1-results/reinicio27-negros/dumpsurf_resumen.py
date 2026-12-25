import re,collections,sys
P={};
for l in open(sys.argv[1]):
    m=re.search(r'dumpsurf (\d+)\.(\d+) (\d+)x(\d+) (\d+) B valid (\d+) writes (\d+) why (\d+) seed (\d+)/(\d+)\((\w+)\)(.*)',l)
    if m:
        g=m.groups();P[(int(g[0]),int(g[1]))]=dict(w=int(g[2]),h=int(g[3]),b=int(g[4]),v=int(g[5]),wr=int(g[6]),why=int(g[7]),s=int(g[8]),io=int(g[9]),d=g[11].strip(' \n'),ev=[],t=None);continue
    m=re.search(r'dumpsurf (\d+)\.(\d+)\s+(\w) (.+?)\[(\d+)\] valid (\d+) status (\S+) x(\d+) at (\d+) ms',l)
    if m:
        g=m.groups();P[(int(g[0]),int(g[1]))]['ev'].append((g[2],g[3],int(g[4]),int(g[5]),g[6],int(g[7]),int(g[8])))
print('planos',len(P))
print('letras',collections.Counter(e[0] for p in P.values() for e in p['ev']))
print('status!=0',collections.Counter((e[0],e[4]) for p in P.values() for e in p['ev'] if e[4]!='0'))
print('seed diff',collections.Counter(p['io']-p['s'] for p in P.values()))
for k,p in P.items():
    ev=p['ev']; let=''.join(e[0] for e in ev)
    ws=any(e[1].startswith('WindowServ') and e[0]=='G' for e in ev)
    who=collections.Counter(e[1] for e in ev)
    if p['io']-p['s']!=1 or not ws or 'R' in let and not any(e[1].startswith('WindowServ') for e in ev):
        print(k,p['w'],p['h'],'v',p['v'],'wr',p['wr'],'why',p['why'],'seed',p['s'],p['io'],p['d'],let,dict(who),ev[-1][6] if ev else None)
print('--- R por proceso', collections.Counter((e[1],) for p in P.values() for e in p['ev'] if e[0]=='R'))
now=4343941
for k,p in P.items():
    R=[e for e in p['ev'] if e[0]=='R']
    last=p['ev'][-1] if p['ev'] else None
    if last and last[6]>now-150000: print('rec',k,p['w'],p['h'],'v',p['v'],'wr',p['wr'],p['s'],p['io'],p['d'],''.join(e[0] for e in p['ev']),sorted({e[1] for e in p['ev']}),'R' if R else '',(now-last[6])//1000,'s')
