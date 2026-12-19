import re,sys
S=sys.argv[1]
nv={l.split('\t')[0]:l.split('\t')[1].split(' (in ')[0].split('(')[0]+'+'+l.split(') + ')[-1].strip() if ') + ' in l else l.split('\t')[1].strip() for l in open(S+'/nvmap')}
km={}
for l in open(S+'/kmap'):
  p=l.rstrip('\n').split('\t'); off=p[0].split()[0]; km[off]=p[1].split(' (in ')[0].split('(')[0]
def rep(m):
  t,o=m.group(1),m.group(2)
  return ('NVGA:'+nv.get(o,o)) if t=='NVGAccelerator' else ('k:'+km.get(o,o))
for l in open(S+'/main.txt'):
  l=re.sub(r'\?\?\? \((NVGAccelerator|kernel) \+ (\d+)\) \[0x[0-9a-f]+\]',rep,l)
  sys.stdout.write(l)
