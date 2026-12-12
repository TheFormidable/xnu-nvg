#!/usr/bin/env python3
"""Extract only ELF shared-library candidates from the pinned NVIDIA archive.
Never run the makeself shell header or extracted binaries. No root required.
"""
import argparse
import hashlib
import os
from pathlib import Path, PurePosixPath
import re
import shutil
import subprocess
import tarfile
import tempfile
VER="620.70.06"
NAME=f"NVIDIA-Linux-x86_64-{VER}.run"
URL=f"https://download.nvidia.com/XFree86/Linux-x86_64/{VER}/{NAME}"
SHA="29118e3abd08c07559bcca3d9c76238d039490af0362a2e5bcfcbe7204afd4b1"
# Same pin as reference package/fw_fetch.sh. Not an independent signature.
def digest(path):
    h=hashlib.sha256()
    with path.open("rb") as f:
        for b in iter(lambda:f.read(1048576),b""): h.update(b)
    return h.hexdigest()
def payload_offset(f):
    skip=None
    for _ in range(40):
        line=f.readline(65536)
        m=re.fullmatch(rb"skip=([0-9]+)\r?\n",line)
        if m: skip=int(m[1]);break
    if skip is None or not 1<skip<100000: raise ValueError("unsupported makeself header")
    f.seek(0)
    for _ in range(skip-1):
        line=f.readline(65536)
        if not line.endswith(b"\n"): raise ValueError("truncated or oversized header")
    offset=f.tell()
    if f.read(4)!=b"\x28\xb5\x2f\xfd": raise ValueError("expected zstd payload")
    f.seek(offset)
    return offset
def candidate(name):
    p=PurePosixPath(name)
    if p.is_absolute() or ".." in p.parts or not p.name: return None
    if not re.fullmatch(r"lib[^/]+\.so(?:\.[A-Za-z0-9_.+-]+)?",p.name): return None
    return Path(*p.parts)
def extract(archive,dest,zstd):
    # dest is a newly created private staging directory.
    links=[];count=0;total=0
    with archive.open("rb") as f:
        offset=payload_offset(f)
        # Popen inherits the OS file descriptor, not BufferedReader.tell().
        # Python may have read ahead, even after seek() within its buffer.
        # Synchronize the actual descriptor and do not read through f again.
        os.lseek(f.fileno(),offset,os.SEEK_SET)
        proc=subprocess.Popen([zstd,"-dc"],stdin=f,stdout=subprocess.PIPE)
        try:
            with tarfile.open(fileobj=proc.stdout,mode="r|") as tf:
                for member in tf:
                    rel=candidate(member.name)
                    if rel is None: continue
                    if member.issym():
                        link=PurePosixPath(member.linkname)
                        if not link.is_absolute() and ".." not in link.parts:
                            links.append((rel,Path(*link.parts)))
                        continue
                    if not member.isfile(): continue
                    count+=1;total+=member.size
                    if count>2048 or total>8*1024**3: raise ValueError("archive limits exceeded")
                    p=dest/rel;p.parent.mkdir(parents=True,exist_ok=True)
                    src=tf.extractfile(member)
                    if src is None: raise ValueError("missing member data")
                    with src,p.open("xb") as out: shutil.copyfileobj(src,out)
            # Consume any remaining compressed stream before waiting.
            while proc.stdout.read(1048576): pass
            if proc.wait()!=0: raise ValueError("zstd decompression failed")
        finally:
            if proc.poll() is None: proc.kill();proc.wait()
            proc.stdout.close()
    for rel,target in links:
        p=dest/rel;q=p.parent/target
        if q.is_file() and q.resolve().is_relative_to(dest.resolve()) and not p.exists():
            p.parent.mkdir(parents=True,exist_ok=True);p.symlink_to(target)
    if not any(dest.rglob("libEGL_nvidia.so*")): raise ValueError("no EGL ICD candidate extracted")
    return count
def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument("--archive",type=Path,default=Path.home()/"Downloads"/NAME)
    p.add_argument("--dest",type=Path,default=Path("vendor-local")/VER)
    p.add_argument("--download",action="store_true")
    a=p.parse_args()
    if os.geteuid()==0: p.error("do not run as root")
    if a.dest.exists(): p.error("destination already exists; choose an empty new path")
    zstd=shutil.which("zstd")
    if not zstd: p.error("zstd required (MacPorts: sudo port install zstd)")
    if not a.archive.is_file() and a.download:
        a.archive.parent.mkdir(parents=True,exist_ok=True)
        part=a.archive.with_name(a.archive.name+".part")
        subprocess.run(["curl","-fL","--proto","=https","--tlsv1.2","--retry","3","-C","-","-o",str(part),URL],check=True)
        if digest(part)!=SHA: raise SystemExit("download hash mismatch")
        part.rename(a.archive)
    if not a.archive.is_file(): p.error("archive absent; use --download or --archive")
    if digest(a.archive)!=SHA: p.error("archive SHA-256 differs from the reference-driver pin")
    a.dest.parent.mkdir(parents=True,exist_ok=True)
    with tempfile.TemporaryDirectory(dir=a.dest.parent,prefix=".nvg-") as tmp:
        stage=Path(tmp)/"libraries";stage.mkdir(mode=0o700)
        count=extract(a.archive,stage,zstd)
        if a.dest.exists(): raise SystemExit("destination appeared during extraction")
        stage.rename(a.dest)
    print(f"EXTRACTED_ONLY {count} regular libraries in {a.dest}; no driver executed")
if __name__=="__main__":main()
