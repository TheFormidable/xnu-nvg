"""Disassemble range, annotate RIP-relative refs with strings/symbols (static only)."""
import sys, re, subprocess; sys.path.insert(0, sys.argv[0].rsplit('/',1)[0])
from elfmem import Img
lib, start, n = sys.argv[1], int(sys.argv[2],16), int(sys.argv[3],16)
im = Img(lib)
out = subprocess.run(['objdump','-d','--no-show-raw-insn','-M','intel',lib,f'--start-address={start:#x}',f'--stop-address={start+n:#x}'],capture_output=True,text=True).stdout
for line in out.splitlines()[6:]:
    m = re.search(r'# ([0-9a-f]+)', line)
    note=''
    if m:
        a=int(m.group(1),16)
        s=im.cstr(a,120)
        if len(s)>=4 and all(32<=ord(c)<127 for c in s): note=f'  "{s}"'
        elif a in im.rel: note=f'  ->{im.rel[a]}'
    m2 = re.search(r'call\s+([0-9a-f]+) <([^>]+)>', line)
    if m2 and '@plt' in m2.group(2): note='  '+m2.group(2)
    print(re.sub(r' <[^>]*@@Base\+0x[0-9a-f]+>','',re.sub(r'\s+# [0-9a-f]+ <[^>]+>','',line))+note)
