import re,sys,collections
L=open(sys.argv[1],errors='replace').read().split('\n')
s=L.index('Call graph:')+1; e=next(i for i,l in enumerate(L) if l.startswith('Total number in stack'))
rx=re.compile(r'^(\s*[+!:| ]*)(\d+) (.*)$')
OWN=('NVGMetal','libnvg_abi','air2nvvm','libnvidia','nvidia','<unknown binary>')
KEY=['nvg_present_commit','commit_main','refresh_used','wait_foreign_writers','alias_barrier','p2_copies','p3_copies','collect','nvg_hz_written','plane_ready','nanosleep','nvg_cb_commit']
threads=[];cur=None
for l in L[s:e]:
  m=rx.match(l)
  if not m: continue
  ind=len(m.group(1)); n=int(m.group(2)); txt=m.group(3)
  if txt.startswith('Thread_'):
    cur={'name':txt,'tot':n,'nodes':[]};threads.append(cur);continue
  fn=txt.split('  (in ')[0].split(' + ')[0].strip(); lib=re.search(r'\(in ([^)]*)\)',txt); lib=lib.group(1) if lib else ('<unknown binary>' if 'unknown' in txt or '???' in txt else '')
  cur['nodes'].append((ind,n,fn,lib))
G=sum(t['tot'] for t in threads)
def incl(t):
  inc=collect_=collections.Counter(); own=collections.Counter(); stack=[]; nvg=0; ownbin=0
  selfc=collections.Counter()
  nodes=t['nodes']
  for i,(ind,n,fn,lib) in enumerate(nodes):
    while stack and stack[-1][0]>=ind: stack.pop()
    anc=set(x[1] for x in stack); ancl=set(x[2] for x in stack)
    if fn not in anc: inc[fn]+=n
    key=lib+'`'+fn
    if any(o in lib for o in OWN[:5]) and key not in set(x[3] for x in stack): own[key]+=n
    isown=any(o in lib for o in OWN[:5])
    if isown and not any(any(o in a for o in OWN[:5]) for a in ancl): ownbin+=n
    if lib=='NVGMetal' and 'NVGMetal' not in ancl: nvg+=n
    stack.append((ind,fn,lib,key))
  return inc,own,nvg,ownbin
print('TOTAL samples (sum threads)',G,'threads',len(threads))
tot_inc=collections.Counter(); tot_own=collections.Counter()
for t in threads:
  inc,own,nvg,ownbin=incl(t); tot_inc+=inc; tot_own+=own
  if nvg or ownbin: print(f"{t['name'][:55]:55s} tot={t['tot']} NVGMetal={nvg} propio={ownbin}")
main=[t for t in threads if 'ws_main_thread' in t['name']][0]; rend=[t for t in threads if 'render-server' in t['name']][0]
mi=incl(main)[0]; ri=incl(rend)[0]
print('\nfunc | total | %WS | main | %main | render | %render')
for k in KEY:
  c=sum(v for f,v in tot_inc.items() if f==k)
  print(f"{k} | {c} | {100*c/G:.2f} | {mi[k]} | {100*mi[k]/main['tot']:.2f} | {ri[k]} | {100*ri[k]/rend['tot']:.2f}")
print('\nnanosleep under wait_foreign_writers:')
for t in threads:
  stack=[]
  for ind,n,fn,lib in t['nodes']:
    while stack and stack[-1][0]>=ind: stack.pop()
    if fn in('nanosleep','__semwait_signal') and any(x[1]=='wait_foreign_writers' for x in stack): print(' ',t['name'][:40],fn,n)
    stack.append((ind,fn))
print('\nTop 10 propias (inclusivo):')
for k,v in tot_own.most_common(10): print(f"{v} | {100*v/G:.2f} | {k}")
