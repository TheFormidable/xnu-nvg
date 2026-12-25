#!/usr/bin/env python3
"""Safely extract NVIDIA libraries, their data files and GSP firmware from a version-pinned .run archive.

Never execute the makeself shell header or any vendor binary. The firmware
manifest is generated from the extracted bytes and tied to driver_versions.py.
"""
from __future__ import annotations
import argparse, hashlib, json, os, re, shutil, subprocess, tarfile, tempfile
from pathlib import Path, PurePosixPath
from driver_versions import DEFAULT_VERSION,FIRMWARE_FILES,REQUIRED_FIRMWARE_FILES,get_driver_info

def digest(path,algorithm="sha256"):
    h=hashlib.new(algorithm)
    with path.open("rb") as f:
        for block in iter(lambda:f.read(1048576),b""): h.update(block)
    return h.hexdigest()

def payload_offset(f):
    skip=None
    for _ in range(40):
        line=f.readline(65536); m=re.fullmatch(rb"skip=([0-9]+)\r?\n",line)
        if m: skip=int(m[1]); break
    if skip is None or not 1<skip<100000: raise ValueError("unsupported makeself header")
    f.seek(0)
    for _ in range(skip-1):
        line=f.readline(65536)
        if not line.endswith(b"\n"): raise ValueError("truncated/oversized makeself header")
    offset=f.tell()
    if f.read(4)!=b"\x28\xb5\x2f\xfd": raise ValueError("expected zstd payload")
    f.seek(offset); return offset

def library_candidate(name):
    p=PurePosixPath(name)
    if p.is_absolute() or ".." in p.parts or not p.name: return None
    if not re.fullmatch(r"lib[^/]+\.so(?:\.[A-Za-z0-9_.+-]+)?",p.name): return None
    return Path(*p.parts)

def candidate(name):
    return library_candidate(name)


DATA_FILES={"nvoptix.bin"}   # read by the libraries from /usr/share/nvidia on Linux: the weights of OptiX's denoiser

def data_candidate(name):
    p=PurePosixPath(name)
    if p.is_absolute() or ".." in p.parts or len(p.parts)!=1 or p.name not in DATA_FILES: return None
    return Path(p.name)

def firmware_candidate(name):
    p=PurePosixPath(name)
    if p.is_absolute() or ".." in p.parts or not p.name: return None
    if "firmware" not in p.parts or p.name not in FIRMWARE_FILES: return None
    return Path("firmware")/p.name

def extract(archive,dest,zstd):
    links=[]; count=0; total=0
    with archive.open("rb") as f:
        offset=payload_offset(f)
        os.lseek(f.fileno(),offset,os.SEEK_SET)
        proc=subprocess.Popen([zstd,"-dc"],stdin=f,stdout=subprocess.PIPE)
        try:
            with tarfile.open(fileobj=proc.stdout,mode="r|") as tf:
                for member in tf:
                    rel=library_candidate(member.name); plain=False   # firmware and data: regular files, never links
                    if rel is None:
                        rel=firmware_candidate(member.name) or data_candidate(member.name); plain=rel is not None
                    if rel is None: continue
                    if member.issym():
                        if plain: continue
                        target=PurePosixPath(member.linkname)
                        if not target.is_absolute() and ".." not in target.parts:
                            links.append((rel,Path(*target.parts)))
                        continue
                    if not member.isfile(): continue
                    count+=1; total+=member.size
                    if count>4096 or total>10*1024**3: raise ValueError("archive extraction limits exceeded")
                    out=dest/rel; out.parent.mkdir(parents=True,exist_ok=True)
                    source=tf.extractfile(member)
                    if source is None: raise ValueError(f"missing archive data: {member.name}")
                    with source,out.open("xb") as target: shutil.copyfileobj(source,target)
            while proc.stdout.read(1048576): pass
            if proc.wait()!=0: raise ValueError("zstd decompression failed")
        finally:
            if proc.poll() is None: proc.kill(); proc.wait()
            if proc.stdout: proc.stdout.close()
    for rel,target in links:
        p=dest/rel; q=p.parent/target
        if q.is_file() and q.resolve().is_relative_to(dest.resolve()) and not p.exists():
            p.parent.mkdir(parents=True,exist_ok=True); p.symlink_to(target)
    if not any(dest.rglob("libEGL_nvidia.so*")): raise ValueError("no NVIDIA EGL shared library extracted")
    return count

def write_firmware_manifest(dest,version,archive_sha):
    fw=dest/"firmware"; records={}
    for name in FIRMWARE_FILES:
        path=fw/name
        if path.is_symlink(): raise ValueError(f"refusing symlink firmware {name}")
        if not path.is_file(): continue
        records[name]={"size":path.stat().st_size,"sha256":digest(path),"sha1":digest(path,"sha1")}
    missing=set(REQUIRED_FIRMWARE_FILES)-set(records)
    if missing: raise ValueError("runfile missing required Blackwell firmware: "+", ".join(sorted(missing)))
    manifest={"schema":1,"driver_version":version,"archive_sha256":archive_sha,"files":records}
    fw.mkdir(parents=True,exist_ok=True)
    (fw/"manifest.json").write_text(json.dumps(manifest,indent=2,sort_keys=True)+"\n",encoding="utf-8")
    return len(records)

def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument("--version",default=None,help="NVIDIA version; default 620.85.02")
    p.add_argument("--archive",type=Path)
    p.add_argument("--dest",type=Path)
    p.add_argument("--download",action="store_true")
    a=p.parse_args()
    if os.geteuid()==0: p.error("do not run as root")
    try: info=get_driver_info(a.version or DEFAULT_VERSION)
    except ValueError as e: p.error(str(e))
    version=info["version"]
    archive=a.archive or (Path.home()/"Downloads"/info["runfile"])
    dest=a.dest or (Path("vendor-local")/version)
    if dest.exists(): p.error(f"destination already exists; use a new empty path: {dest}")
    zstd=shutil.which("zstd")
    if not zstd: p.error("zstd required (MacPorts: sudo port install zstd)")
    if not archive.is_file() and a.download:
        archive.parent.mkdir(parents=True,exist_ok=True)
        part=archive.with_name(archive.name+".part")
        subprocess.run(["curl","-fL","--proto","=https","--tlsv1.2","--retry","3","-C","-","-o",str(part),info["url"]],check=True)
        if digest(part)!=info["archive_sha256"]: raise SystemExit("download SHA-256 mismatch; partial file retained")
        part.rename(archive)
    if not archive.is_file(): p.error("archive absent; pass --download or --archive")
    archive_sha=digest(archive)
    if archive_sha!=info["archive_sha256"]:
        p.error(f"{version} runfile hash mismatch: {archive_sha}; expected {info['archive_sha256']} ({info['sha256_source']})")
    dest.parent.mkdir(parents=True,exist_ok=True)
    with tempfile.TemporaryDirectory(dir=dest.parent,prefix=".xnvg-") as temp:
        stage=Path(temp)/"driver"; stage.mkdir(mode=0o700)
        count=extract(archive,stage,zstd)
        firmware_count=write_firmware_manifest(stage,version,archive_sha)
        if dest.exists(): raise SystemExit("destination appeared during extraction")
        stage.rename(dest)
    print(f"EXTRACTED_ONLY version={version} regular_members={count} firmware_files={firmware_count} archive_sha256={archive_sha} dest={dest}; no NVIDIA binary executed")
    return 0
if __name__=="__main__": raise SystemExit(main())
