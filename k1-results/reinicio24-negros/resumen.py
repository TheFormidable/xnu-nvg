import re,sys
R=re.compile(r'^\S+ (\S+) .*NVGA: (?:diag tile (\w+): superficie (\d+) plano (\d+) por (.+?), valid (\d+), \+0xc (\d+), \+0x10 (\d+))')
W=re.compile(r'^\S+ (\S+) .*CPU write of a tile not uploaded again \(valid, why\) (0x[0-9a-f]+) (0x[0-9a-f]+)')
s={}
for l in open('kernel-nvga.log'):
    m=R.match(l)
    if m:
        t,op,sf,pl,who,v,c,c2=m.groups(); e=s.setdefault(int(sf),{'ev':[],'ref':[]}); e['ev'].append((t,op,who,int(v),int(c),int(c2))); continue
    m=W.match(l)
    if m:
        t,a,v=m.groups(); sf=int(a,16)>>32; s.setdefault(sf,{'ev':[],'ref':[]})['ref'].append(t)
print('superficie refused primera..ultima | dirty(quien) upload | ultimo evento | refused tras ultimo upload')
for k,e in sorted(s.items(),key=lambda x:-len(x[1]['ref'])):
    if not e['ref']: continue
    d=[x for x in e['ev'] if x[1]=='DIRTY']; u=[x for x in e['ev'] if x[1]=='upload']
    who=sorted({x[2].split('[')[0] for x in d})
    last=e['ev'][-1] if e['ev'] else None
    lu=u[-1][0] if u else ''
    print(k,len(e['ref']),e['ref'][0],e['ref'][-1],'| D',len(d),who,'U',len(u),'|',last and (last[1],last[0],last[2]),'|',sum(1 for t in e['ref'] if t>lu))
