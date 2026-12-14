import re,sys,collections
f=sys.argv[1]; L=open(f).read().splitlines()
sec=collections.OrderedDict(); seq=[]
def S(t): return sec.setdefault(t,collections.Counter())
pend=None
for l in L:
    m=re.match(r'\S+ (\d\d:\d\d:\d\d)\.(\d+)',l)
    if not m: continue
    t=m.group(1); c=S(t)
    if 'head scans a new plane' in l or 'head scans (rm' in l:
        g=re.search(r'flags\) (0x[0-9a-f]+) (0x[0-9a-f]+)',l); pend=(t+'.'+m.group(2)[:3],g.group(1),g.group(2)); c['scan']+=1
    elif '... b 0x' in l and pend:
        g=re.search(r'b (0x[0-9a-f]+) (0x[0-9a-f]+)',l); seq.append(pend+(g.group(1),g.group(2))); pend=None
    elif 'flip_ext' in l: c['fbflip']+=1
    elif 'present: txn' in l: c['present']+=1
    elif 'CPU route' in l: c['cpu']+=1
    elif 'nothing wrote' in l: c['unwritten']+=1
    elif 'revoke failed' in l: c['revoke']+=1
    elif 'plano viejo' in l: c['retired']+=1
    elif 'command buffer' in l and 'failed' in l: c['cbfail']+=1
    elif 'validateDetailedTiming' in l or 'setDetailedTiming' in l: c['timing']+=1
    elif 'imported: alloc' in l: c['import']+=1
for t,c in sec.items():
    if any(c.values()): print(t,' '.join(f'{k}={v}' for k,v in sorted(c.items())))
print('--- scan seq (time, rm|block, flags-a, b) first 40 and plane counts')
cnt=collections.Counter(s[3] for s in seq); print(cnt.most_common(8))
open(f+".seq","w").write("\n".join(" ".join(s) for s in seq)+"\n")
