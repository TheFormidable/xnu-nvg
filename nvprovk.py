#!/usr/bin/env python3
"""Static NVIDIA ELF inventory. Never loads or executes the inspected libraries."""
import argparse
import hashlib
import json
from pathlib import Path
import platform
import re
import shutil
import subprocess
import sys
import os
import struct
from collections import Counter, deque
ICD_EXPORTS=('vk_icdGetInstanceProcAddr','vk_icdNegotiateLoaderICDInterfaceVersion')
# These DT_NEEDED entries are supplied by xnu-nvg's reviewed Linux ABI layer,
# not by a missing Mach-O dylib. The ELF manifest still validates every symbol
# binding individually; this classification is inventory metadata only.
GUEST_ABI_PROVIDERS={'libpthread.so.0','librt.so.1','libc.so.6','libdl.so.2','libm.so.6'}
GUEST_LOADER_PROVIDERS={'ld-linux-x86-64.so.2'}
LEGACY_RELOCS={'R_X86_64_64','R_X86_64_GLOB_DAT','R_X86_64_JUMP_SLOT','R_X86_64_RELATIVE','R_X86_64_DTPMOD64','R_X86_64_DTPOFF64'}
DEVICE_CALLS=set('open open64 openat close ioctl mmap mmap64 munmap mprotect poll ppoll epoll_ctl epoll_wait eventfd syscall futex read write fcntl stat fstat readlink opendir dlopen dlsym __tls_get_addr'.split())
def run(args):
    p=subprocess.run(args,capture_output=True,text=True,errors='replace',timeout=60,env={**os.environ,'LC_ALL':'C'})
    if p.returncode: raise RuntimeError(p.stderr[:2000])
    return p.stdout
def parse(raw):
    imports=set(); exports=set(); relocs=Counter(); section=False
    for line in raw.splitlines():
        if line.startswith('Symbol table '): section=True
        elif line.startswith(('Relocation section','Version symbols','Version needs','Version definition','Dynamic section','Program Headers')): section=False
        if section:
            m=re.match(r'^\s*\d+:\s+[0-9a-fA-F]+\s+\d+\s+\S+\s+(\S+)\s+\S+\s+(\S+)\s+(\S+)',line)
            if m:
                bind,ndx,name=m.groups()
                if ndx=='UND': imports.add((name,bind))
                elif bind in ('GLOBAL','WEAK','UNIQUE'): exports.add(name.split('@')[0])
        for typ in re.findall(r'\bR_X86_64_[A-Z0-9_]+\b',line): relocs[typ]+=1
    return dict(needed=re.findall(r'\(NEEDED\).*?\[([^\]]+)\]',raw),
        imports=[dict(symbol=n,binding=b) for n,b in sorted(imports)],exports=sorted(exports),
        symbol_versions=sorted({v for n,_ in imports for v in re.findall(r'@{1,2}((?:GLIBC|GLIBCXX|CXXABI|GCC)_[\w.]+)',n)}),
        relocations=dict(relocs),unsupported_relocations=sorted(set(relocs)-LEGACY_RELOCS),
        device_imports=sorted({n.split('@')[0] for n,_ in imports}&DEVICE_CALLS),
        has_tls=bool(re.search(r'^\s*TLS\s+0x',raw,re.M)),has_init=bool(re.search(r'\((INIT|INIT_ARRAY)\)',raw)),
        is_x86_64=bool(re.search(r'Machine:.*x86-64',raw,re.I)),is_shared=bool(re.search(r'Type:\s+DYN\b',raw)))
def index(root):
    out={}
    for p in root.rglob('*.so*'):
        try:
            q=p.resolve(strict=True)
            if q.is_relative_to(root) and q.is_file(): out.setdefault(p.name,set()).add(q)
        except (OSError,RuntimeError): pass
    return out
def is_elf64_x86(path):
    """Check ELF identity without relying on the directory name or readelf output."""
    try:
        with path.open('rb') as f: hdr=f.read(64)
        return (len(hdr)==64 and hdr[:7]==b'\x7fELF\x02\x01\x01'
                and struct.unpack_from('<HHI',hdr,16)==(3,62,1)
                and struct.unpack_from('<H',hdr,52)[0]==64)
    except OSError:
        return False
def index_x64(root):
    return {name: filtered for name, paths in index(root).items()
            if (filtered:={p for p in paths if is_elf64_x86(p)})}
def select_icd(root):
    choices=sorted({p for n,ps in index_x64(root).items()
                    if re.match(r'^libEGL_nvidia\.so(?:\.|$)',n) for p in ps})
    if len(choices)!=1:
        listed=', '.join(str(p.relative_to(root)) for p in choices) or '(none)'
        raise RuntimeError('select one x86-64 ICD using --icd; candidates: '+listed)
    return choices[0]
def classify_dependency(name,candidates):
    if len(candidates)==1: return 'local'
    if len(candidates)>1: return 'ambiguous'
    if name in GUEST_ABI_PROVIDERS: return 'guest_abi'
    if name in GUEST_LOADER_PROVIDERS: return 'guest_loader'
    return 'external_or_missing'

def inventory(root,icd,tool):
    idx=index_x64(root); seen={}; queue=deque([icd]); edges=[]; blockers=[]
    sonames={}
    def resolve_needed(name):
        exact=idx.get(name,set())
        if exact: return exact
        # NVIDIA archives may omit install-time SONAME symlinks. Verify the
        # actual DT_SONAME rather than assuming from a versioned filename.
        candidates={p for n,ps in idx.items() if n.startswith(name+'.') or name.startswith(n+'.') or n.split('.so')[0]==name.split('.so')[0] for p in ps}
        matches=set()
        for p in candidates:
            if p not in sonames:
                raw=run([tool,'--wide','--dynamic',str(p)])
                m=re.search(r'\(SONAME\).*?\[([^\]]+)\]',raw)
                sonames[p]=m.group(1) if m else None
            if sonames[p]==name: matches.add(p)
        return matches
    while queue:
        p=queue.popleft().resolve()
        if p in seen: continue
        if not p.is_relative_to(root) or len(seen)>=128: raise RuntimeError('dependency boundary exceeded')
        if not is_elf64_x86(p): raise RuntimeError('expected x86-64 ET_DYN: '+str(p))
        data=parse(run([tool,'--wide','--file-header','--program-headers','--dynamic','--dyn-syms','--relocs','--version-info',str(p)]))
        if not data['is_x86_64'] or not data['is_shared']: raise RuntimeError('expected x86-64 ET_DYN: '+str(p))
        h=hashlib.sha256()
        with p.open('rb') as f:
            for b in iter(lambda:f.read(1048576),b''): h.update(b)
        data.update(path=str(p.relative_to(root)),sha256=h.hexdigest(),size=p.stat().st_size)
        seen[p]=data
        if data['unsupported_relocations']: blockers.append(dict(path=data['path'],unsupported_relocations=data['unsupported_relocations']))
        for name in data['needed']:
            c=resolve_needed(name); target=None
            state=classify_dependency(name,c)
            if state=='local':
                dep=next(iter(c));queue.append(dep);target=str(dep.relative_to(root))
            edge=dict(source=data['path'],needed=name,state=state,target=target,candidates=sorted(str(q.relative_to(root)) for q in c));edges.append(edge)
            # Known Linux ABI providers are deliberately implemented by the guest
            # runtime. Only unknown/missing providers or ambiguous local matches block.
            if state not in ('local','guest_abi','guest_loader'): blockers.append(edge)
    entry=seen[icd.resolve()]; exports=set().union(*(set(x['exports']) for x in seen.values()))
    for x in seen.values(): x['imports_not_in_local_closure']=[n for n in x['imports'] if n['symbol'].split('@')[0] not in exports]
    required={n:n in entry['exports'] for n in ICD_EXPORTS}
    if not all(required.values()): blockers.append(dict(missing_icd_exports=required))
    return dict(stage='STATIC_ONLY',driver_execution=False,gpu_execution=False,icd=entry['path'],icd_exports=required,libraries=list(seen.values()),dependencies=edges,blockers=blockers,note='Local dependency matching only. guest_abi/guest_loader entries are serviced by xnu-nvg Linux runtime; exact symbol bindings are validated separately by inproc_manifest.py. Runtime dlopen and direct-syscall behavior are not validated by this inventory.')
def print_blockers(report):
    """Print actionable blocker details; STATIC_ONLY itself is not a failure or a runtime verdict."""
    blockers=report.get('blockers',[])
    if not blockers:
        print('  INVENTORY_BLOCKERS none')
    for b in blockers:
        if 'unsupported_relocations' in b:
            print('  INVENTORY_BLOCKER unsupported-relocations path=%s types=%s' %
                  (b.get('path','?'), ','.join(b['unsupported_relocations'])))
        elif 'missing_icd_exports' in b:
            missing=[n for n,ok in b['missing_icd_exports'].items() if not ok]
            print('  INVENTORY_BLOCKER missing-icd-exports names=%s' % ','.join(missing))
        else:
            print('  INVENTORY_BLOCKER dependency source=%s needed=%s state=%s candidates=%s' %
                  (b.get('source','?'), b.get('needed','?'), b.get('state','?'),
                   ','.join(b.get('candidates',[])) or '-'))
    for lib in report.get('libraries',[]):
        outside=lib.get('imports_not_in_local_closure',[])
        if outside:
            print('  INVENTORY_IMPORTS_OUTSIDE_LOCAL_CLOSURE path=%s count=%d (name-only; not a binding verdict)' %
                  (lib.get('path','?'),len(outside)))

def host():
    x=dict(os=platform.system(),machine=platform.machine(),version=platform.release(),read_only=True)
    if x['os']=='Darwin':
        for key,cmd in [('nvrm',['/usr/sbin/ioreg','-r','-c','NVRM','-d','1']),('kexts',['/usr/bin/kmutil','showloaded'])]:
            try:
                x[key]='\n'.join(l for l in run(cmd).splitlines() if re.search(r'NVRM|XnuNvg|NVGA|NVIDIA',l,re.I))[:16000]
            except (OSError,RuntimeError,subprocess.TimeoutExpired) as e: x[key+'_error']=str(e)
    return x
def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('--host-only',action='store_true');p.add_argument('--driver-dir',type=Path);p.add_argument('--icd',type=Path);p.add_argument('--readelf');p.add_argument('--output',type=Path,default=Path('nvprovk-report.json'));a=p.parse_args()
    report={'host':host()};rc=0
    try:
        if a.host_only: report['stage']='HOST_ONLY'
        else:
            if not a.driver_dir: p.error('--driver-dir required')
            root=a.driver_dir.resolve(strict=True)
            if not root.is_dir(): raise RuntimeError('not a directory')
            tool=a.readelf or next((shutil.which(n) for n in ('greadelf','llvm-readelf','readelf') if shutil.which(n)),None)
            if not tool: raise RuntimeError('GNU or LLVM readelf required')
            if a.icd: icd=(root/a.icd).resolve(strict=True)
            else: icd=select_icd(root)
            report['elf']=inventory(root,icd,tool)
    except (OSError,RuntimeError,subprocess.TimeoutExpired) as e: report['error']=str(e);rc=2
    a.output.write_text(json.dumps(report,indent=2)+'\n');print(a.output)
    if 'elf' in report:
        e=report['elf']
        print(f"STATIC_ONLY: {len(e['libraries'])} libraries, {len(e['blockers'])} blockers, exports={e['icd_exports']}")
        print_blockers(e)
    if rc: print(report['error'],file=sys.stderr)
    return rc
if __name__=='__main__': raise SystemExit(main())
