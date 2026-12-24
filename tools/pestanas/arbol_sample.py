import re,sys,collections
L=open(sys.argv[1]).read().split('\n')
# locate call graph
i=next(k for k,l in enumerate(L) if l.startswith('Call graph:'))
rx=re.compile(r'^([ +!:|]*)(\d+) (.*)$')
nodes=[]  # (depth,count,name,parent)
stack=[]
for l in L[i+1:]:
    if not l.strip(): break
    m=rx.match(l)
    if not m: continue
    d=len(m.group(1)); c=int(m.group(2)); n=m.group(3)
    n=re.sub(r'\s+\[0x[0-9a-f]+\].*$','',n); n=re.sub(r'\s+\+ \d+$','',n); n=re.sub(r'\s+\(in ([^)]+)\)\s*\+?\s*\d*',r' (\1)',n).strip()
    while stack and nodes[stack[-1]][0]>=d: stack.pop()
    p=stack[-1] if stack else None
    nodes.append([d,c,n,p,[]]);
    if p is not None: nodes[p][4].append(len(nodes)-1)
    stack.append(len(nodes)-1)
def thread_of(k):
    while nodes[k][3] is not None: k=nodes[k][3]
    return nodes[k][2]
WAIT=re.compile(r'psynch|ulock|mach_msg|__ioctl|kevent|semaphore_wait|_os_unfair_lock_lock_slow|cvwait|mutexwait|poll ')
def report(root_pat):
    roots=[k for k,nd in enumerate(nodes) if root_pat in nd[2] and 'main-thread' in thread_of(k)]
    # drop nested roots
    rs=set(roots); top=[]
    for k in roots:
        p=nodes[k][3]; nested=False
        while p is not None:
            if p in rs: nested=True;break
            p=nodes[p][3]
        if not nested: top.append(k)
    tot=sum(nodes[k][1] for k in top)
    incl=collections.Counter(); leaf=collections.Counter()
    def walk(k,seen):
        nd=nodes[k]; nm=nd[2]
        if nm not in seen: incl[nm]+=nd[1]
        s=nd[1]-sum(nodes[c][1] for c in nd[4])
        if s>0: leaf[nm]+=s
        for c in nd[4]: walk(c,seen|{nm})
    for k in top: walk(k,frozenset())
    w=sum(v for n,v in leaf.items() if WAIT.search(n)); 
    print(f"\n### {root_pat}: {tot} muestras en CrGpuMain ({len(top)} raíces); espera {w} ({100*w/max(tot,1):.0f} %), CPU {tot-w} ({100*(tot-w)/max(tot,1):.0f} %)")
    print("-- inclusivo por función (top 40):")
    for n,v in incl.most_common(40): print(f"  {v:6d} {100*v/tot:5.1f}%  {n[:110]}")
    print("-- hojas (tiempo propio) top 20:")
    for n,v in leaf.most_common(20): print(f"  {v:6d} {100*v/tot:5.1f}%  {'[ESPERA] ' if WAIT.search(n) else ''}{n[:110]}")
th=[nd for nd in nodes if nd[3] is None and 'main-thread' in nd[2]]
print("CrGpuMain total", sum(nd[1] for nd in th))
for p in sys.argv[2:]: report(p)
