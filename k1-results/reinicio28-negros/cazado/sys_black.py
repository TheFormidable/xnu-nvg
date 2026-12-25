import re,sys
P={};t=None
for l in open(sys.argv[1]):
    m=re.search(r'dumpsurf at (\d+) ms',l)
    if m: t=int(m[1]);P={};continue
    m=re.search(r'dumpsurf (\d+)\.(\d+) (\d+)x(\d+) \d+ B valid (\d+) writes (\d+) why \d+ seed (\d+)/(\d+)\(\w+\).*?sys-black (\d+)/256',l)
    if m: P[(int(m[1]),int(m[2]))]=[int(m[3]),int(m[4]),int(m[5]),int(m[6]),int(m[9]),[]];continue
    m=re.search(r'dumpsurf (\d+)\.(\d+)\s+(\w) (.+?)\[\d+\] valid \d+ status \S+ x\d+ at (\d+) ms',l)
    if m and (int(m[1]),int(m[2])) in P: P[(int(m[1]),int(m[2]))][5].append((m[3],m[4],int(m[5])))
def show(k,p):
    ev=p[5]; who=','.join(sorted({e[1] for e in ev})) if ev else '-'
    age=f'{(t-ev[-1][2])/1000:.1f}s' if ev else '-'
    print(f'{k[0]}.{k[1]} {p[0]}x{p[1]} v{p[2]} wr{p[3]} black {p[4]} {"".join(e[0] for e in ev)} {who} {age}')
print('planos',len(P))
print('== black>100');[show(k,p) for k,p in sorted(P.items()) if p[4]>100]
print('== teselas');[show(k,p) for k,p in sorted(P.items()) if (p[0],p[1]) in((512,512),(512,431))]
print('== 1546x943/971');[show(k,p) for k,p in sorted(P.items()) if p[0]==1546 and p[1] in(943,971)]
