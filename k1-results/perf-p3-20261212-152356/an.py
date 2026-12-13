import re,sys
from collections import Counter,defaultdict
def slots(f):
    t=open(f,errors='replace').read(); r={}
    for k in ('nvga-slots','nvga-copy-stats','nvga-wsurf','nvga-present','nvga-perf'):
        m=re.search(r'"%s" = (.*)'%k,t)
        if m: r[k]={a:int(b) for a,b in re.findall(r'"([^"]+)"=(\d+)',m[1])}
    return r
p=sys.argv[1]; T=[int(open(f'{p}-ioreg-{i}.time').read()) for i in (1,2,3)]; s=[slots(f'{p}-ioreg-{i}.txt') for i in (1,2,3)]
for k in s[0]:
    for a in sorted(s[2].get(k,{})):
        v=[x.get(k,{}).get(a,0) for x in s]
        if v[2]!=v[0]: print(f'{k} | {a} | {v} | {(v[1]-v[0])/(T[1]-T[0]):.1f}/s | {(v[2]-v[1])/(T[2]-T[1]):.1f}/s')
