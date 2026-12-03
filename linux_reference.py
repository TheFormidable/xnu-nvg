#!/usr/bin/env python3
"""Capture a real Linux NVIDIA reference. Requires Linux x86_64, no sudo.
No binaries copied, no driver installation. Raw strace remains a separate file."""
import argparse, ctypes, json, os, platform, shutil, signal, subprocess, sys
from pathlib import Path

ROOT=Path(__file__).resolve().parent
VERSION="620.70.06"
TARGET="0x2d8310de"

def direct(lib):
    dll=ctypes.CDLL(lib)
    f=dll.vk_icdNegotiateLoaderICDInterfaceVersion
    f.argtypes=[ctypes.POINTER(ctypes.c_uint32)];f.restype=ctypes.c_int32
    v=ctypes.c_uint32(5);rc=f(ctypes.byref(v))
    print(f"NVG_VK negotiate result={rc} version={v.value}",file=sys.stderr,flush=True)
    if rc!=0:return 2
    g=dll.vk_icdGetInstanceProcAddr
    g.argtypes=[ctypes.c_void_p,ctypes.c_char_p];g.restype=ctypes.c_void_p
    addr=g(None,b"vkEnumerateInstanceVersion")
    if addr:
        e=ctypes.CFUNCTYPE(ctypes.c_int32,ctypes.POINTER(ctypes.c_uint32))(addr)
        api=ctypes.c_uint32();rc=e(ctypes.byref(api))
        print(f"NVG_VK enumerate_version result={rc} api={api.value}",file=sys.stderr,flush=True)
        if rc:return 2
    else:print("NVG_VK enumerate_version unavailable",file=sys.stderr,flush=True)
    return 0

def parse_trace(output):
    events=[];bad=0
    for line in output.splitlines():
        if line.startswith("NVG_REF "):
            try:events.append(json.loads(line[8:]))
            except (ValueError,TypeError):bad+=1
    # Preserve completion order, with entry sequence per pid for concurrency analysis.
    return events,bad

def capture(name,cmd,env,out,timeout,use_strace):
    trace=out/(name+".strace")
    actual=["strace","-f","-qq","-yy","-e","trace=ioctl,openat,close,mmap,munmap",
            "-e","raw=ioctl","-o",str(trace),"--",*cmd] if use_strace else cmd
    # strace can have a live traced child on timeout: isolate and kill the
    # whole reference process group, never leave a test workload behind.
    with subprocess.Popen(actual,env=env,stdout=subprocess.PIPE,stderr=subprocess.PIPE,start_new_session=True) as proc:
        try:
            stdout,stderr=proc.communicate(timeout=timeout)
            rc=proc.returncode;timed=False
        except subprocess.TimeoutExpired:
            try:os.killpg(proc.pid,signal.SIGKILL)
            except ProcessLookupError:pass
            stdout,stderr=proc.communicate()
            rc=124;timed=True
    output=stderr.decode("utf-8","replace")
    (out/(name+".stdout")).write_bytes(stdout)
    (out/(name+".stderr")).write_bytes(stderr)
    ev,bad=parse_trace(output)
    return dict(mode=name,returncode=rc,timeout=timed,events=ev,malformed=bad,
                markers=[l[7:] for l in output.splitlines() if l.startswith("NVG_VK ")],
                strace=trace.name if trace.exists() else None)

def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument("--out",default="linux-reference")
    p.add_argument("--icd",default="/usr/share/vulkan/icd.d/nvidia_icd.json")
    p.add_argument("--egl-lib",default="libEGL_nvidia.so.0")
    p.add_argument("--timeout",type=int,default=90)
    p.add_argument("--no-strace",action="store_true")
    p.add_argument("--allow-version-mismatch",action="store_true",help="diagnostic only, never a matching reference")
    p.add_argument("--direct-child",help=argparse.SUPPRESS)
    a=p.parse_args()
    if a.direct_child:return direct(a.direct_child)
    if platform.system()!="Linux" or platform.machine()!="x86_64":p.error("requires native x86_64 Linux")
    if os.geteuid()==0:p.error("run as an ordinary user, not root")
    if a.timeout<10:p.error("timeout must be >=10 seconds")
    for exe in ("cc","nvidia-smi"):
        if not shutil.which(exe):p.error("missing "+exe)
    use_strace=not a.no_strace and bool(shutil.which("strace"))
    if not use_strace:print("WARNING: no strace coverage for direct syscalls",file=sys.stderr)
    smi=subprocess.check_output(["nvidia-smi","--query-gpu=driver_version,pci.device_id,name","--format=csv,noheader"],text=True,timeout=15)
    rows=[x.strip().split(",",2) for x in smi.splitlines() if x.strip()]
    matching=any(len(x)==3 and x[0].strip()==VERSION and x[1].strip().lower()==TARGET for x in rows)
    if not matching and not a.allow_version_mismatch:p.error("expected RTX 5050 PCI 10de:2d83 and driver "+VERSION+"; use --allow-version-mismatch only for diagnostic capture")
    icd=Path(a.icd).resolve()
    manifest=json.loads(icd.read_text())
    if "nvidia" not in str(manifest["ICD"]["library_path"]).lower():p.error("manifest is not NVIDIA")
    out=Path(a.out).resolve()
    out.mkdir(parents=True,exist_ok=False)
    shim=out/"linux_ioctl_trace.so";smoke=out/"linux_vulkan_smoke"
    subprocess.run(["cc","-std=c11","-O2","-Wall","-Wextra","-shared","-fPIC",str(ROOT/"native/linux_ioctl_trace.c"),"-o",str(shim),"-ldl","-pthread"],check=True)
    build=subprocess.run(["cc","-std=c11","-O2","-Wall","-Wextra",str(ROOT/"native/linux_vulkan_smoke.c"),"-o",str(smoke),"-lvulkan"],capture_output=True,text=True)
    (out/"smoke-build.log").write_text(build.stdout+build.stderr)
    env=os.environ.copy()
    env["LD_PRELOAD"]=str(shim)
    # Avoid an inherited driver filter affecting the controlled run.
    for k in ("VK_LOADER_DRIVERS_SELECT","VK_LOADER_DRIVERS_DISABLE","VK_INSTANCE_LAYERS","VK_LAYER_PATH","VK_ADD_LAYER_PATH","VK_ADD_DRIVER_FILES"):
        env.pop(k,None)
    env["VK_LOADER_LAYERS_DISABLE"]="~implicit~"
    report=dict(stage="LINUX_REFERENCE",expected_version=VERSION,matching_target=matching,
                smi=smi.strip(),strace_enabled=use_strace,smoke_build=build.returncode,runs=[])
    def run(name,cmd,icd_path):
        e=dict(env,VK_DRIVER_FILES=str(icd_path),VK_ICD_FILENAMES=str(icd_path))
        result=capture(name,cmd,e,out,a.timeout,use_strace)
        report["runs"].append(result)
        (out/"reference.json").write_text(json.dumps(report,indent=2)+"\n")
        print(name,"rc",result["returncode"],"ioctls",len(result["events"]),flush=True)
    run("egl-negotiate",[sys.executable,str(Path(__file__).resolve()),"--direct-child",a.egl_lib],icd)
    egl=json.loads(json.dumps(manifest));egl["ICD"]["library_path"]=a.egl_lib
    eglpath=out/"egl_icd.json";eglpath.write_text(json.dumps(egl))
    if build.returncode==0:
        run("egl-vulkan-smoke",[str(smoke)],eglpath)
        run("official-vulkan-smoke",[str(smoke)],icd)
    elif shutil.which("vulkaninfo"):
        run("egl-vulkaninfo",["vulkaninfo","--summary"],eglpath)
        run("official-vulkaninfo",["vulkaninfo","--summary"],icd)
    else:print("No smoke build or vulkaninfo; install Vulkan headers/loader development package.",file=sys.stderr)
    print(out/"reference.json")
    # Success requires exact target and genuine EGL smoke GPU readback.
    return 0 if matching and any(r["mode"]=="egl-vulkan-smoke" and r["returncode"]==0 and any("READBACK_PASS" in x for x in r["markers"]) for r in report["runs"]) else 2

if __name__=="__main__":raise SystemExit(main())
