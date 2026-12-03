import sys; sys.path.insert(0, sys.argv[0].rsplit('/',1)[0])
from elfmem import Img
im = Img(sys.argv[1]); base = int(sys.argv[2], 16)
i = 0
while True:
    n = im.q(base + 16*i); f = im.q(base + 16*i + 8)
    if not n or isinstance(n, tuple): break
    fn = f if not isinstance(f, tuple) else f
    print(f"{i:3d} {im.cstr(n):40s} {fn if isinstance(fn,tuple) else hex(fn)} {im.syms.get(fn,'') if not isinstance(fn,tuple) else ''}")
    i += 1
