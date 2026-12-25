import re,sys,collections
import os; exec(open(os.path.join(os.path.dirname(os.path.abspath(__file__)),'arbol_sample.py')).read().split("th=[nd")[0])
main=[k for k,nd in enumerate(nodes) if nd[3] is None and 'main-thread' in nd[2]][0]
pat=sys.argv[2]; c=collections.Counter()
def under(k):
    while k is not None:
        if k==main: return True
        k=nodes[k][3]
    return False
def walk(k,path):
    nd=nodes[k]; s=nd[1]-sum(nodes[ch][1] for ch in nd[4]); p=path+[nd[2].split(' (')[0][:45]]
    if s>0: c[' -> '.join(p[:7])]+=s
    for ch in nd[4]: walk(ch,p)
for k,nd in enumerate(nodes):
    if pat in nd[2] and under(k) and not (nodes[k][3] is not None and pat in nodes[nodes[k][3]][2]): walk(k,[])
for s,v in c.most_common(10): print(f"{v:6d}  {s}")
