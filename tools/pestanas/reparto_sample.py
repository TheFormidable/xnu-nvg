import re,sys,collections
import os; exec(open(os.path.join(os.path.dirname(os.path.abspath(__file__)),'arbol_sample.py')).read().split("th=[nd")[0])
main=[k for k,nd in enumerate(nodes) if nd[3] is None and 'main-thread' in nd[2]][0]
cat=collections.Counter(); sub=collections.Counter(); tot=0
def stack(k):
    s=[]
    while k is not None: s.append(nodes[k][2]); k=nodes[k][3]
    return s[::-1]
def walk(k):
    global tot
    nd=nodes[k]; s=nd[1]-sum(nodes[c][1] for c in nd[4])
    if s>0:
        st=stack(k); leaf=st[-1]; w=bool(WAIT.search(leaf)); tot+=s
        nv=[f for f in st if '(NVGMetal)' in f]
        lib=[f for f in st if re.search(r'libnvg|libnvidia|libvulkan|libGLX|nvidia',f)]
        if any('NVGMTLCommandBuffer commit' in f for f in st): c='NVGMetal commit'
        elif nv:
            top=next((f for f in nv if f.startswith('-[') or f.startswith('+[')), nv[0])
            c='NVGMetal fuera de commit'; sub[(top.split(' (')[0], 'espera' if w else 'CPU')]+=s
        elif lib: c='Vulkan/driver/libnvg sin NVGMetal'; sub[(lib[0].split(' (')[0],'espera' if w else 'CPU')]+=s
        elif w and not any('Brave Browser Framework' in f and 'ChromeMain' not in f for f in st[-3:]): c='espera ociosa (bucle)'
        elif any('Brave Browser Framework' in f for f in st): c='Brave/Dawn sin símbolos'
        else: c='otros'
        cat[(c,'espera' if w else 'CPU')]+=s
        if c=='otros': sub[('otros: '+leaf.split(' (')[0],'espera' if w else 'CPU')]+=s
    for ch in nd[4]: walk(ch)
walk(main)
print(f"CrGpuMain hojas: {tot}")
agg=collections.Counter()
for (c,w),v in cat.items(): agg[c]+=v
for c,v in agg.most_common():
    print(f"{v:6d} {100*v/tot:5.1f}%  {c}  (espera {cat[(c,'espera')]}, CPU {cat[(c,'CPU')]})")
print("-- detalle NVGMetal fuera de commit / driver / otros (top 30):")
for (n,w),v in sub.most_common(30): print(f"  {v:6d} {100*v/tot:5.1f}%  {w:6s} {n[:100]}")
