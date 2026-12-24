import gzip, json, sys, re, collections
f=sys.argv[1]; d=json.load(gzip.open(f))
ev=d['traceEvents'] if isinstance(d,dict) else d
pn={}; tn={}
for e in ev:
    if e.get('ph')=='M':
        if e['name']=='process_name': pn[e['pid']]=e['args']['name']
        if e['name']=='thread_name': tn[(e['pid'],e['tid'])]=e['args']['name']
pat=re.compile(r'Backpressure|ScheduleOverlay|CommitPresentedFrameToCA|pending.swaps|WaitForCommandsToBeScheduled|OnVSyncPresentation',re.I)
dur=collections.defaultdict(list); openB={}; openA={}
spans=[]  # (pid,tid,ts,dur,name) for X / B-E
for e in ev:
    ph=e.get('ph'); n=e.get('name',''); k=(e.get('pid'),e.get('tid'))
    if ph=='X':
        spans.append((k[0],k[1],e['ts'],e.get('dur',0),n))
        if pat.search(n): dur[(pn.get(k[0],k[0]),n)].append(e.get('dur',0)/1000)
    elif ph=='B': openB.setdefault(k,[]).append((e['ts'],n))
    elif ph=='E' and openB.get(k):
        ts,n0=openB[k].pop(); spans.append((k[0],k[1],ts,e['ts']-ts,n0))
        if pat.search(n0): dur[(pn.get(k[0],k[0]),n0)].append((e['ts']-ts)/1000)
    elif ph in('b','e'):
        key=(e.get('pid'),e.get('cat'),n,e.get('id',e.get('id2',{}).get('local') if isinstance(e.get('id2'),dict) else None))
        if ph=='b': openA[key]=e['ts']
        elif key in openA:
            t0=openA.pop(key); spans.append((key[0],'async',t0,e['ts']-t0,n))
            if pat.search(n): dur[(pn.get(key[0],key[0]),n)].append((e['ts']-t0)/1000)
    elif ph in('i','I','n') and pat.search(n): dur[(pn.get(k[0],k[0]),n+' [instant]')].append(0)
print("== eventos (veces, media ms, max ms)")
for (p,n),v in sorted(dur.items(), key=lambda x:-sum(x[1])):
    print(f"{len(v):5d} {sum(v)/len(v):8.2f} {max(v):8.2f}  {p}  {n}")
# slow DrawAndSwap
gpid=[p for p,v in pn.items() if v.startswith('GPU')]
das=[s for s in spans if s[4]=='Graphics.Pipeline.DrawAndSwap' and s[0] in gpid]
if not das: sys.exit()
das.sort(key=lambda s:-s[3]); med=sorted(das,key=lambda s:s[3])[len(das)//2]
s0=das[min(3,len(das)-1)]  # a slow one (4th slowest)
t0,t1=s0[2],s0[2]+s0[3]
print(f"\n== DrawAndSwap lento: {s0[3]/1000:.1f} ms (mediana {med[3]/1000:.1f}); línea temporal relativa (ms)")
for th in ('CrGpuMain','VizCompositorThread'):
    ss=sorted([s for s in spans if s[0] in gpid and s[1]!='async' and tn.get((s[0],s[1]),'')==th and s[2]<t1 and s[2]+s[3]>t0],key=lambda s:s[2])
    print(f"-- {th}: {len(ss)} eventos")
    # top-level: drop nested
    top=[]; end=-1
    for s in ss:
        if s[2]>=end: top.append(s); end=s[2]+s[3]
    prev=None; cur=t0
    for s in top:
        gap=(s[2]-cur)/1000
        if gap>5: print(f"   hueco {gap:6.1f} ms  tras «{prev[4] if prev else 'inicio'}»  antes de «{s[4]}» (@{(s[2]-t0)/1000:.1f})")
        if s[3]/1000>3: print(f"   @{(s[2]-t0)/1000:6.1f} {s[3]/1000:6.1f} ms {s[4]}")
        cur=max(cur,s[2]+s[3]); prev=s
    gap=(t1-cur)/1000
    if gap>5: print(f"   hueco {gap:6.1f} ms  tras «{prev[4] if prev else 'inicio'}» hasta el final")
asy=sorted([s for s in spans if s[0] in gpid and s[1]=='async' and s[2]<t1 and s[2]+s[3]>t0 and s[3]>5000],key=lambda s:s[2])
print("-- async >5 ms que se solapan:")
for s in asy[:15]: print(f"   @{(s[2]-t0)/1000:6.1f} {s[3]/1000:6.1f} ms {s[4]}")
# desglose de CrGpuMain durante el DrawAndSwap lento: tiempo propio por nombre
ss=sorted([s for s in spans if s[0] in gpid and s[1]!='async' and tn.get((s[0],s[1]),'')=='CrGpuMain' and s[2]>=t0 and s[2]<t1],key=lambda s:(s[2],-s[3]))
self_t=collections.Counter(); cnt=collections.Counter(); stack=[]
for s in ss:
    while stack and stack[-1][2]+stack[-1][3]<=s[2]: stack.pop()
    if stack: self_t[stack[-1][4]]-=s[3]
    self_t[s[4]]+=s[3]; cnt[s[4]]+=1; stack.append(s)
busy=sum(s[3] for s in ss if not any(p is not s and p[2]<=s[2] and p[2]+p[3]>=s[2]+s[3] for p in ss[:0]))
print(f"\n== CrGpuMain en ese DrawAndSwap: tiempo propio por evento (ms), ventana {(t1-t0)/1000:.0f} ms")
for n,v in self_t.most_common(15): print(f"   {v/1000:7.1f} ms  x{cnt[n]:4d}  {n}")
