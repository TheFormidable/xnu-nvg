#!/usr/bin/env python3
"""Read-only NVIDIA compiler boundary inventory and opt-in worker trace.

This module does not infer private signatures, call compiler entrypoints,
extract shader payloads or modify vendor text. Static matches are candidates;
runtime JUMP_SLOT entries are call evidence, not an IR-format identification.
"""
import argparse
from collections import Counter
import ctypes as C
import json
from pathlib import Path
from elf_plan import Image, require

PREFIXES=("libnvidia-eglcore.so.", "libnvidia-glcore.so.",
          "libnvidia-glvkspirv.so.", "libnvidia-gpucomp.so.")
def eligible(m):
    return m.path.name.startswith(PREFIXES)

def boundary_edges(images):
    """Enumerate direct dependencies with unique executable symbol providers."""
    providers={}
    for m in images:
        if eligible(m):
            for name, entries in m.exports.items():
                for va, bind in entries:
                    if m.contains(va,1,1):
                        providers.setdefault(name,[]).append((m,va,bind))
    for m in images:
        if not eligible(m):
            continue
        for dst,typ,si,add in m.relocations():
            if typ not in (6,7) or not si or add:
                continue
            name,bind,st,vis,ndx,val,size,version=m.symbol(si)
            if ndx or version>1 or st not in (0,2):
                continue
            matches=[(p,va,b) for p,va,b in providers.get(name,[])
                     if p is not m and p.path.name in m.needed]
            if len(matches)!=1 or matches[0][2]!=1:
                continue
            p,va,_=matches[0]
            yield m,p,dst,va,typ,name

def describe(edge):
    m,p,dst,va,typ,name=edge
    return dict(caller=m.path.name,provider=p.path.name,symbol=name,
                slot=hex(dst),entry=hex(va),relocation=typ,
                provider_sha256=p.sha256,caller_sha256=m.sha256)

def inventory(root,version):
    require(version and all(c.isdigit() or c=="." for c in version),"invalid version")
    images=[]
    for prefix in PREFIXES:
        p=root/(prefix+version)
        if p.is_file():
            images.append(Image(p,0))
    require(any(m.path.name.startswith(PREFIXES[2]) for m in images) and
            any(m.path.name.startswith(PREFIXES[3]) for m in images),
            "glvkspirv and gpucomp are required")
    return dict(stage="STATIC_COMPILER_BOUNDARY",driver_execution=False,
                gpu_execution=False,version=version,
                modules=[dict(name=m.path.name,sha256=m.sha256,
                              needed=m.needed,
                              soname=m.string(m.tag(14)) if 14 in m.tags else None,
                              nvvm_exports=[dict(name=n,entries=[hex(v) for v,b in es])
                                  for n,es in sorted(m.exports.items()) if "nvvm" in n.lower()])
                         for m in images],
                edges=[describe(e) for e in boundary_edges(images)],
                limitations=["only unique executable direct DT_NEEDED imports",
                             "does not resolve dlsym, local calls or function tables",
                             "no private signature or IR format inferred"])

def setup(images,emit):
    """Install only verified intermodule JUMP_SLOT entry counters before RELRO."""
    from import_trace import Trace
    slots=[];targets=[];labels=[]
    for edge in boundary_edges(images):
        m,p,dst,va,typ,name=edge
        if typ!=7:
            continue
        m.check(dst,8,2)
        addr=m.base+dst
        target=C.c_uint64.from_address(addr).value
        require(target==p.base+va,"compiler slot mismatch: "+name)
        slots.append(addr);targets.append(target);labels.append(describe(edge))
    require(len(slots)==len(set(slots)),"duplicate compiler slots")
    require(len(slots)<=8192,"compiler trace capacity")
    if not slots:
        emit("compiler_trace_plan",slots=0,entry_only=True,limitations="no candidate JUMP_SLOT edges")
        return None
    trace=Trace(targets)
    trace.install(slots)
    emit("compiler_trace_plan",slots=len(slots),capacity=trace.capacity,entry_only=True,
         labels=labels)
    return trace,labels

def report(state,images,emit):
    if state is None:
        return
    trace,labels=state
    n,entries=trace.snapshot()
    counts=Counter(idx for _,idx,_ in entries)
    emit("compiler_trace_summary",total=n,recorded=len(entries),overflow=n>trace.capacity,
         edges=[dict(**labels[idx-1],calls=count) for idx,count in sorted(counts.items())],
         note="Call counts only; not evidence of NVVM payload or callable private ABI")
    for seq,idx,pc in entries[-1024:]:
        caller=next((m for m in images if m.contains(pc-m.base,1,1)),None)
        emit("compiler_trace_entry",seq=seq,**labels[idx-1],
             return_module=caller.path.name if caller else None,
             return_offset=hex(pc-caller.base) if caller else None)

def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument("--driver-dir",type=Path,default=Path("vendor-local/620.70.06"))
    p.add_argument("--version",default="620.70.06")
    p.add_argument("--output",type=Path,default=Path("compiler-boundary.json"))
    a=p.parse_args()
    try:
        result=inventory(a.driver_dir.resolve(strict=True),a.version)
    except (ValueError,OSError) as e:
        p.exit(2,"REFUSED: "+str(e)+"\n")
    a.output.write_text(json.dumps(result,indent=2)+"\n")
    print("STATIC_COMPILER_BOUNDARY: %d modules, %d candidate edges; no driver execution" %
          (len(result["modules"]),len(result["edges"])))
if __name__=="__main__":
    main()
