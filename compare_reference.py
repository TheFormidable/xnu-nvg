#!/usr/bin/env python3
"""Compare observed operation families, not guessed compatibility or exact handle values."""
import argparse, collections, json, re
from pathlib import Path

FIELDS=re.compile(r"(\w+)=([^\s]+)")
def fields(line):return dict(FIELDS.findall(line))
def number(s,default=-1):
    try:return int(s,0)
    except (ValueError,TypeError):return default

def mac_events(run):
    pending={};status=-1
    for line in run.get("output","").splitlines():
        f=fields(line)
        if line.startswith("NVG_ALLOC64 "):
            pending=dict(kind="alloc",selector=number(f.get("class")),size=number(f.get("size")),flags=number(f.get("flags")));status=-1
        elif line.startswith("NVG_CONTROL "):
            pending=dict(kind="control",selector=number(f.get("cmd")),size=number(f.get("size")),flags=number(f.get("flags")));status=-1
        elif line.startswith("NVG_FREE "):
            pending=dict(kind="free",selector=-1);status=-1
        elif line.startswith("NVG_HEAP32_INPUT ") and "function" in f:
            pending=dict(kind="heap",selector=number(f.get("function")));status=-1
        elif line.startswith(("NVG_ALLOC64_RESULT ","NVG_DEVICE_ALLOC64_RESULT ","NVG_SUBDEVICE_ALLOC64_RESULT ","NVG_VASPACE_ALLOC64_RESULT ","NVG_CONTROL_RESULT ","NVG_FREE_RESULT ","NVG_HEAP32_RESULT ")):
            status=number(f.get("status"))
        elif line.startswith("NVG_IOCTL "):
            req=number(f.get("request"))
            expected={"alloc":{0xc030462b,0xc020462b},"control":{0xc020462a},"free":{0xc0104629},"heap":{0xc0b8464a}}
            event=pending if req in expected.get(pending.get("kind"),set()) else dict(kind="ioctl",selector=-1)
            yield dict(event,request=req,rc=number(f.get("rc")),errno=number(f.get("guest_errno")),status=status if event is pending else -1)
            pending={};status=-1

def key(e):
    req=e["request"];selector=e.get("selector",-1)
    if req in (0xc030462b,0xc020462b,0xc020462a,0xc0b8464a) and selector>=0:
        # Keep ioctl word/size distinct: NVOS21 != NVOS64, and controls with different sizes are distinct.
        return (req,selector,e.get("size",0) if req!=0xc0b8464a else 0,e.get("flags",0) if req!=0xc0b8464a else 0)
    return (req,-1,0,0)
def verdict(e):
    if e.get("rc")!=0:return "transport_error"
    if e.get("status",-1)<0:return "transport_only"
    if e["status"]!=0:return "rm_error"
    return "rm_success"
def label(k):
    return "0x%08x"%k[0]+(" selector=0x%x size=%d flags=0x%x"%k[1:] if k[1]>=0 else "")
def summarize(events):
    counts=collections.defaultdict(collections.Counter)
    for e in events:counts[key(e)][verdict(e)]+=1
    return counts
def compare(linux,mac):
    runs=[]
    for lr in linux["runs"]:
        l=summarize(lr["events"])
        for mr in mac["runs"]:
            m=summarize(mac_events(mr))
            rows=[]
            for k,lc in l.items():
                mc=m.get(k,{})
                if mc.get("rm_success"):state="mac_rm_success"
                elif mc.get("transport_only"):state="mac_transport_only"
                elif mc:state="mac_rejected_or_rm_error"
                elif (k[0],-1,0,0) in m:state="mac_request_seen_selector_unknown"
                else:state="not_observed_on_mac"
                rows.append(dict(operation=label(k),request=k[0],selector=k[1],size=k[2],flags=k[3],linux=dict(lc),mac=dict(mc),state=state))
            runs.append(dict(linux_mode=lr["mode"],linux_rc=lr["returncode"],mac_mode=mr["mode"],
                             mac_rc=mr["returncode"],operations=rows))
    return dict(stage="REFERENCE_COMPARISON",matching_target=linux.get("matching_target",False),
                warning="Absence in a shorter macOS run is not proof of unsupported operation. Preload does not cover all direct syscalls. No GPU execution inferred.",runs=runs)
def main():
    p=argparse.ArgumentParser(description=__doc__);p.add_argument("linux");p.add_argument("mac");p.add_argument("--out",default="reference-comparison.json")
    a=p.parse_args();l=json.loads(Path(a.linux).read_text());m=json.loads(Path(a.mac).read_text())
    r=compare(l,m);Path(a.out).write_text(json.dumps(r,indent=2)+"\n")
    for run in r["runs"]:
        counts=collections.Counter(x["state"] for x in run["operations"])
        print(run["linux_mode"],"vs",run["mac_mode"],dict(counts))
        for x in run["operations"]:
            if x["state"] in ("mac_rejected_or_rm_error","mac_request_seen_selector_unknown","not_observed_on_mac"):
                print(" ",x["state"],x["operation"])
    print(a.out)
if __name__=="__main__":main()
