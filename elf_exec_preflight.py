#!/usr/bin/env python3
"""Static ELF W^X/RELRO and initializer dependency preflight.
Never grants execute permission to vendor images; never calls vendor code."""
import argparse,json,struct,mmap,ctypes
from pathlib import Path
from elf_plan import Image,require,combine_inventories,PAGE
HOST={'libc.so.6','libm.so.6','libpthread.so.0','libdl.so.2','librt.so.1','ld-linux-x86-64.so.2'}
def page_permissions(m):
    pages={}
    for start,end,flags,_,_ in m.loads:
        for p in range(start//PAGE*PAGE,(end+PAGE-1)//PAGE*PAGE,PAGE):
            pages[p]=pages.get(p,0)|(flags&7)
    conflicts=[hex(p) for p,f in pages.items() if f&3==3]
    relro=[]
    for i in range(m.phnum):
        typ,flags,off,va,pa,fs,ms,align=struct.unpack_from('<IIQQQQQQ',m.phdr_bytes,i*56)
        if typ==0x6474e552:
            # Match ELF page rounding: only full pages ending before RELRO end.
            for p in range(va//PAGE*PAGE,(va+ms)//PAGE*PAGE,PAGE):
                require(p in pages,'RELRO outside PT_LOAD')
                relro.append(p)
    init=m.tag(12,0);arr=m.tag(25,0);n=m.tag(27,0)
    if init:m.check(init,1,1)
    if n:
        require(n%8==0,'unaligned init array');m.check(arr,n)
    final={p:f&~2 if p in relro else f for p,f in pages.items()}
    return final,conflicts,relro,init,arr,n

def page_plan(m):
    final,conflicts,relro,init,arr,n=page_permissions(m)
    counts={str(f):sum(1 for x in final.values() if x==f) for f in sorted(set(final.values()))}
    return dict(path=m.path.name,needed=m.needed,init=hex(init),init_array=hex(arr),init_array_count=n//8,
                page_flags_counts=counts,relro_pages=len(set(relro)),wx_conflicts=conflicts,
                unmapped_pages=m.span//PAGE-len(final))
def dependency_plan(images):
    by={m.path.name:m for m in images};order=[];active=set();done=set();missing=set();cycles=[]
    def visit(name):
        if name in done:return
        if name in active:cycles.append(name);return
        active.add(name)
        for dep in by[name].needed:
            if dep in by:visit(dep)
            elif dep not in HOST:missing.add(dep)
        active.remove(name);done.add(name);order.append(name)
    for name in by:visit(name)
    return order,sorted(missing),cycles
def synthetic_rx():
    # Fixed local x86-64 fixture: mov eax,42; ret. No vendor mapping.
    import platform
    require(platform.machine().lower() in ('x86_64','amd64'),'x86-64 required')
    with mmap.mmap(-1,PAGE,flags=mmap.MAP_PRIVATE|mmap.MAP_ANON,prot=mmap.PROT_READ|mmap.PROT_WRITE) as buf:
        buf[:6]=b'\xb8\x2a\x00\x00\x00\xc3'
        base=ctypes.addressof(ctypes.c_char.from_buffer(buf))
        host=ctypes.CDLL(None,use_errno=True)
        protect=host.mprotect;protect.argtypes=[ctypes.c_void_p,ctypes.c_size_t,ctypes.c_int];protect.restype=ctypes.c_int
        require(protect(base,PAGE,mmap.PROT_READ|mmap.PROT_EXEC)==0,'host RX transition refused: '+str(ctypes.get_errno()))
        require(ctypes.CFUNCTYPE(ctypes.c_int)(base)()==42,'synthetic RX result mismatch')
    print('ELF_SYNTHETIC_RX_FIXTURE PASS result=42 vendor_execution=false')
def main():
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('--driver-dir',type=Path,required=True);p.add_argument('--inventory',type=Path,required=True);p.add_argument('--extra-inventory',type=Path,action='append',default=[]);p.add_argument('--output',type=Path,default=Path('elf-exec-preflight.json'));a=p.parse_args()
    root=a.driver_dir.resolve(strict=True)
    inv=combine_inventories(json.loads(a.inventory.read_text()),[json.loads(x.read_text()) for x in a.extra_inventory])
    images=[]
    for row in inv['elf']['libraries']:
        path=(root/row['path']).resolve(strict=True);require(path.is_relative_to(root),'path escape')
        m=Image(path,0);require(m.sha256==row['sha256'],'hash mismatch');images.append(m)
    rows=[page_plan(m) for m in images];order,missing,cycles=dependency_plan(images)
    report=dict(stage='ELF_EXEC_STATIC_PREFLIGHT',driver_execution=False,gpu_execution=False,constructors_executed=False,images=rows,dependency_order=order,missing_dependencies=missing,dependency_cycles=cycles)
    a.output.write_text(json.dumps(report,indent=2)+'\n')
    for row in rows:print('ELF_EXEC_PLAN module=%s init=%s init_array=%d wx_conflicts=%d relro_pages=%d'%(row['path'],row['init'],row['init_array_count'],len(row['wx_conflicts']),row['relro_pages']))
    print('ELF_INIT_ORDER '+','.join(order))
    if missing or cycles or any(x['wx_conflicts'] for x in rows):
        print('ELF_EXEC_STATIC_PREFLIGHT REFUSED missing=%r cycles=%r'%(missing,cycles));return 2
    synthetic_rx()
    print('ELF_EXEC_STATIC_PREFLIGHT PASS vendor_execution=false')
    return 0
if __name__=='__main__':raise SystemExit(main())
