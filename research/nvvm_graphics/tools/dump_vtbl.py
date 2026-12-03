import sys; sys.path.insert(0, sys.argv[0].rsplit('/',1)[0])
from elfmem import Img
im = Img(sys.argv[1])
for spec in sys.argv[2:]:
    name, a = spec.split('=')
    a = int(a, 16); print('==', name, hex(a))
    for i in range(64):
        v = im.q(a + 8*i)
        if a + 8*i not in im.rel:
            print(f'  [{i}] raw {hex(v)} (end?)'); break
        print(f'  [{i}] +{8*i:#x} {v if isinstance(v,tuple) else hex(v)}')
