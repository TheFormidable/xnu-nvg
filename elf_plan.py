#!/usr/bin/env python3
"""ELFHost stage 1: non-executable image mapping and partial relocation.
Never executes constructors, resolves Darwin functions, or opens GPU clients.
Addresses are simulated. A successful plan is NOT a loadable ICD.
"""
import argparse
import hashlib
import json
from pathlib import Path
import re
import struct

MAX_IMAGE=2048*1024*1024   # libcublasLt.so.12 is 749 MB
MAX_RELOCS=2_000_000
PAGE=4096
MASK=(1<<64)-1
def require(ok,msg):
    if not ok: raise ValueError(msg)
def unpack(fmt,data,off):
    require(0<=off<=len(data)-struct.calcsize(fmt),"ELF range outside file/image")
    return struct.unpack_from(fmt,data,off)
class Image:
    def __init__(self,path,base):
        self.path=path; self.base=base
        require(path.stat().st_size<=MAX_IMAGE,"ELF file too large")
        raw=path.read_bytes()
        require(raw[:7]==b'\x7fELF\x02\x01\x01',"not little-endian ELF64")
        ty,mach,ver,entry,phoff,shoff,flags,ehsize,phsize,phnum,shsize,shnum,shstr=unpack('<HHIQQQIHHHHHH',raw,16)
        require((ty,mach,ver,ehsize,phsize,shsize)==(3,62,1,64,56,64),"unsupported ELF header")
        require(0<phnum<=1024 and 0<shnum<=65535,"unsupported extended/missing tables")
        require(phoff+phnum*56<=len(raw) and shoff+shnum*64<=len(raw),"truncated tables")
        self.phnum=phnum; self.phdr_bytes=raw[phoff:phoff+phnum*56]
        self.loads=[]; dynamic=[]; self.tls=None; self.module_id=0
        for i in range(phnum):
            typ,fl,off,va,pa,fs,ms,align=unpack('<IIQQQQQQ',raw,phoff+i*56)
            if typ==1:
                require(fs<=ms and off+fs<=len(raw) and va+ms<=MAX_IMAGE,"invalid PT_LOAD range")
                require(align in (0,1) or (align&(align-1)==0 and va%align==off%align),"PT_LOAD alignment")
                if ms: self.loads.append((va,va+ms,fl,off,fs))
            elif typ==2: dynamic.append((va,fs))
            elif typ==7:
                require(self.tls is None and 0<ms<=MAX_IMAGE and fs<=ms and off+fs<=len(raw),"invalid PT_TLS")
                align=max(1,align)
                # a .tbss-only segment (filesz 0) reads no file bytes: its offset need not be congruent (the DLSS
                # snippet's linker leaves it at 4 mod 8), but its address must still be aligned
                require(align&(align-1)==0 and align<=MAX_IMAGE and (va%align==off%align or (fs==0 and va%align==0)),"invalid TLS alignment")
                self.tls=dict(vaddr=va,filesz=fs,memsz=ms,alignment=align,file_offset=off)
        require(self.loads and len(dynamic)==1,"missing or ambiguous load/dynamic segment")
        self.loads.sort()
        if self.tls:
            t=self.tls
            # TBSS can overlap later non-TLS virtual data. Only the initialized
            # TLS template must have a corresponding file-backed load range.
            # an empty template (filesz 0) has no bytes to back: its address only has to lie in a loaded range
            require(any(a<=t['vaddr'] and t['vaddr']+t['filesz']<=a+fs
                        and t['file_offset']==off+t['vaddr']-a
                        for a,b,fl,off,fs in self.loads) or
                    (t['filesz']==0 and any(a<=t['vaddr']<=b for a,b,fl,off,fs in self.loads)),"TLS template not file-backed")
        require(all(a[1]<=b[0] for a,b in zip(self.loads,self.loads[1:])),"overlapping PT_LOAD bytes")
        self.span=(max(x[1] for x in self.loads)+PAGE-1)&~(PAGE-1)
        self.image=bytearray(self.span)
        for va,end,fl,off,fs in self.loads: self.image[va:va+fs]=raw[off:off+fs]
        self.sha256=hashlib.sha256(raw).hexdigest()
        daddr,dsz=dynamic[0]; self.check(daddr,dsz)
        require(dsz%16==0,"unaligned dynamic table")
        self.tags={}
        terminated=False
        for off in range(daddr,daddr+dsz,16):
            t,v=unpack('<qQ',self.image,off)
            if t==0: terminated=True;break
            self.tags.setdefault(t,[]).append(v)
        require(terminated,"unterminated dynamic table")
        self.strtab=self.tag(5); self.strsz=self.tag(10); self.symtab=self.tag(6)
        require(self.tag(11)==24 and self.strsz>0,"invalid symbol/string metadata")
        self.check(self.strtab,self.strsz)
        sections=[unpack('<IIQQQQIIQQ',raw,shoff+i*64) for i in range(shnum)]
        dynsyms=[s for s in sections if s[1]==11 and s[3]==self.symtab]
        require(len(dynsyms)==1,"missing/ambiguous dynamic symbol section")
        sym=dynsyms[0];require(sym[9]==24 and sym[5]%24==0,"invalid dynsym size")
        self.nsym=sym[5]//24; self.check(self.symtab,sym[5])
        self.versym=self.tag(0x6ffffff0,0)
        if self.versym:self.check(self.versym,self.nsym*2)
        self.exports={}; self.export_sizes={}
        self.default_exports={}   # name@@VERSION definitions (default version of one of the module's own nodes)
        for i in range(1,self.nsym):
            name,bind,typ,vis,ndx,val,size,version=self.symbol(i)
            if ndx not in (0,0xfff1,0xfff2) and bind in (1,2) and typ in (0,1,2) and vis in (0,3) and version<=1:
                if self.contains(val,1):
                    self.exports.setdefault(name,[]).append((val,bind))
                    self.export_sizes[(name,val)]=size if self.contains(val,size) else 0
            elif ndx not in (0,0xfff1,0xfff2) and bind in (1,2) and typ in (0,1,2) and vis in (0,3) and self.versym \
                 and not unpack('<H',self.image,self.versym+i*2)[0]&0x8000 and self.contains(val,1):
                self.default_exports.setdefault(name,[]).append((val,bind))
                self.export_sizes[(name,val)]=size if self.contains(val,size) else 0
        self.needed=[self.string(i) for i in self.tags.get(1,[])]
        self.raw_hints=sorted({m.decode('ascii') for m in re.findall(rb'lib[A-Za-z0-9_.+-]{1,100}\.so(?:\.[0-9.]+)?',raw)})
    def tls_definition(self,name):
        """Offset of this module's own exported thread-local variable, else None."""
        for i in range(1,self.nsym):
            n,bind,typ,vis,ndx,val,size,version=self.symbol(i)
            if n==name and typ==6 and ndx not in (0,0xfff1,0xfff2) and bind in (1,2) and vis in (0,3):return val
        return None
    def contains(self,va,n,flags=0):
        return n>=0 and any(a<=va and va+n<=b and fl&flags==flags for a,b,fl,_,_ in self.loads)
    def check(self,va,n,flags=0):
        require(self.contains(va,n,flags),f"{self.path.name}: unmapped range {va:#x}+{n:#x} flags={flags}")
    def tag(self,n,default=None):
        vals=self.tags.get(n,[])
        require(len(vals)<=1,f"duplicate DT tag {n}")
        if not vals:
            require(default is not None,f"missing DT tag {n}")
            return default
        return vals[0]
    def string(self,i):
        require(0<=i<self.strsz,"string index outside DT_STRTAB")
        start=self.strtab+i;end=self.image.find(0,start,self.strtab+self.strsz)
        require(end>=0,"unterminated string")
        return bytes(self.image[start:end]).decode('ascii','backslashreplace')
    def symbol(self,i):
        require(0<=i<self.nsym,"relocation symbol index out of bounds")
        n,info,other,ndx,val,size=unpack('<IBBHQQ',self.image,self.symtab+i*24)
        version=unpack('<H',self.image,self.versym+i*2)[0]&0x7fff if self.versym else 0
        return self.string(n),info>>4,info&15,other&3,ndx,val,size,version
    def relocations(self):
        require(not any(t in self.tags for t in (17,18,19,35,36,37,22)),"REL/RELR/textrel not supported")
        tables=[]
        for addr,sz in [(7,8),(23,2)]:
            n=self.tag(sz,0)
            if n:
                if addr==7:require(self.tag(9)==24,"invalid DT_RELAENT")
                else:require(self.tag(20)==7,"PLT is not RELA")
                start=self.tag(addr); self.check(start,n);require(n%24==0,"invalid RELA length")
                tables.append((start,start+n))
        tables.sort()
        require(all(a[1]<=b[0] for a,b in zip(tables,tables[1:])),"overlapping relocation tables")
        require(sum((b-a)//24 for a,b in tables)<=MAX_RELOCS,"too many relocations")
        seen=set()
        # Snapshot every table before writing any target.
        for a,b in tables:
            for off in range(a,b,24):
                dst,info,add=unpack('<QQq',self.image,off)
                typ=info&0xffffffff;si=info>>32
                if typ==0:continue
                self.check(dst,8,2)
                require(dst%8==0,"unaligned relocation target")
                require(dst not in seen,"duplicate relocation target")
                seen.add(dst)
                yield dst,typ,si,add
    def plan(self,others):
        records=list(self.relocations()); counts={}; pending=[]; applied=0; tls_records=[]
        for dst,typ,si,add in records:
            counts[str(typ)]=counts.get(str(typ),0)+1
            value=None
            if typ==8:
                require(si==0,"RELATIVE with symbol")
                value=self.base+add
                require(0<=value<=MASK,"relative address overflow")
            elif typ in (16,17):
                name,bind,st,vis,ndx,val,size,version=self.symbol(si)
                local_tls=bool(self.tls and si and ndx and ndx<0xff00 and st==6
                               and (bind==0 or vis in (2,3))
                               and val+size<=self.tls['memsz'])
                if typ==16 and (si==0 or local_tls) and self.tls:
                    require(add==0 and self.module_id>0,"invalid DTPMOD64")
                    value=self.module_id
                elif typ==17 and local_tls:
                    value=val+add
                    require(0<=value<self.tls['memsz'],"DTPOFF64 outside TLS block")
                if value is None:
                    pending.append(dict(target=hex(dst),type=typ,symbol=name,version_index=version,
                                        binding=bind,defined=bool(ndx),reason="unproven_tls_scope"))
                    continue
                tls_records.append(dict(target=hex(dst),type=typ,value=value))
            elif typ in (1,6,7):
                name,bind,st,vis,ndx,val,size,version=self.symbol(si)
                # No IFUNC, TLS, GNU unique, versioned cross-binding, or ELF interposition assumptions.
                if ndx and ndx<0xff00 and st in (0,1,2) and self.contains(val,1) and (bind==0 or vis in (2,3)):
                    value=self.base+val
                elif not ndx and version<=1 and st in (0,1,2):
                    matches=[(m.base+v,b) for m in others if m is not self and m.path.name in self.needed for v,b in m.exports.get(name,[])]
                    strong=[v for v,b in matches if b==1]
                    if len(matches)==1 and len(strong)==1:value=strong[0]
                if value is None:
                    pending.append(dict(target=hex(dst),type=typ,symbol=name,version_index=version,binding=bind,defined=bool(ndx),reason="host_or_unproven_symbol_scope"))
                    continue
                if typ==1:value+=add
            else:raise ValueError(f"unsupported relocation type {typ}")
            require(0<=value<=MASK,"relocated address overflow")
            struct.pack_into('<Q',self.image,dst,value);applied+=1
        init=self.tag(12,0); initarr=self.tag(25,0); initsz=self.tag(27,0)
        if init:self.check(init,1,1)
        if initsz:
            require(initsz%8==0,"invalid init array size");self.check(initarr,initsz)
        return dict(path=self.path.name,sha256=self.sha256,simulated_base=hex(self.base),image_bytes=self.span,
                    relocation_counts=counts,applied_simulated=applied,pending=pending,
                    constructors=dict(init=hex(init),init_array=hex(initarr),count=initsz//8,executed=False),
                    tls=dict(self.tls,module_id=self.module_id,runtime_ready=False) if self.tls else None,
                    tls_relocations=tls_records,
                    dynamic_library_name_hints=self.raw_hints,icd_exports={n:bool(self.exports.get(n)) for n in ('vk_icdGetInstanceProcAddr','vk_icdNegotiateLoaderICDInterfaceVersion')})

def build_plan(root,report):
    e=report['elf'];require(e['stage']=='STATIC_ONLY',"invalid inventory stage")
    images=[];base=0x100000000
    require(0<len(e['libraries'])<=128,"library count")
    for row in e['libraries']:
        p=(root/row['path']).resolve(strict=True)
        require(p.is_relative_to(root),"path escapes library root")
        m=Image(p,base);require(m.sha256==row['sha256'],"inventory hash differs: "+p.name)
        m.module_id=len(images)+1;images.append(m);base+=((m.span+0xffff)&~0xffff)+0x10000
    plans=[m.plan(images) for m in images]
    return dict(stage="NON_EXECUTABLE_RELOCATION_PLAN",gpu_execution=False,driver_execution=False,constructors_executed=False,images=plans,
                total_applied=sum(x['applied_simulated'] for x in plans),total_pending=sum(len(x['pending']) for x in plans),
                note="Simulated addresses only; no ABI binding, real dynamic linking, or executable memory. Hints are strings, not observed dlopen calls.")
def combine_inventories(primary,extras):
    """Explicitly add inspected dynamic candidates without pretending they were dlopened."""
    result=dict(primary); core=dict(primary['elf']); rows={}
    for inv in [primary,*extras]:
        require(inv['elf']['stage']=='STATIC_ONLY',"invalid inventory stage")
        for row in inv['elf']['libraries']:
            path=row['path']
            if path in rows:require(rows[path]['sha256']==row['sha256'],"conflicting inventory hash: "+path)
            else:rows[path]=row
    core['libraries']=list(rows.values()); result['elf']=core
    return result
def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('--driver-dir',type=Path,required=True);p.add_argument('--inventory',type=Path,required=True);p.add_argument('--extra-inventory',type=Path,action='append',default=[]);p.add_argument('--output',type=Path,default=Path('link-plan.json'));a=p.parse_args()
    try:
        result=build_plan(a.driver_dir.resolve(strict=True),combine_inventories(json.loads(a.inventory.read_text()),[json.loads(x.read_text()) for x in a.extra_inventory]))
    except (ValueError,OSError,KeyError,TypeError,struct.error) as exc:
        result=dict(stage="REFUSED",error=str(exc),driver_execution=False,gpu_execution=False)
    a.output.write_text(json.dumps(result,indent=2)+'\n')
    if result['stage']=='REFUSED':print("REFUSED:",result['error']);return 2
    print(f"NON_EXECUTABLE_RELOCATION_PLAN: applied={result['total_applied']} pending={result['total_pending']}; constructors=0")
    return 0
if __name__=='__main__':raise SystemExit(main())
