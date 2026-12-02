#!/usr/bin/env python3
"""Sequential local test matrix; no privileged operations or installation."""
import argparse,datetime,json,os,platform,subprocess,sys,time
from pathlib import Path
ROOT=Path(__file__).resolve().parent
def main():
    ap=argparse.ArgumentParser()
    ap.add_argument('--repeat',type=int,default=1,choices=range(1,6))
    ap.add_argument('--no-hardware',action='store_true')
    ap.add_argument('--focus',choices=['channel-control'],help='run ABI gate and only the integrated channel-control physical probe')
    args=ap.parse_args()
    if hasattr(os,'geteuid') and os.geteuid()==0 and not args.no_hardware:
        ap.error('hardware tests must not run as root')
    stamp=datetime.datetime.now().strftime('%Y%m%d-%H%M%S')
    out=ROOT/'build'/('matrix-'+stamp);out.mkdir(parents=True,exist_ok=False)
    results=[]
    if not args.no_hardware and sys.platform!='darwin':ap.error('physical matrix requires macOS; use --no-hardware')
    def run(name,command,timeout):
        print('\n=== '+name+' ===',flush=True)
        start=time.monotonic()
        try:
            p=subprocess.run(command,cwd=ROOT,stdout=subprocess.PIPE,stderr=subprocess.STDOUT,timeout=timeout)
            data=p.stdout;status=p.returncode
        except subprocess.TimeoutExpired as exc:
            data=(exc.stdout or b'')+b'\nTIMEOUT\n';status=124
        except OSError as exc:
            data=str(exc).encode();status=127
        (out/(name+'.log')).write_bytes(data)
        print(data.decode(errors='replace'),end='\n',flush=True)
        results.append(dict(test=name,exit_code=status,log=name+'.log',state='pass' if status==0 else 'fail',seconds=round(time.monotonic()-start,3)))
        return status==0
    # ABI gate must pass before touching physical hardware.
    good=run('abi',['bash','run_abi_gate.sh'],900)
    if good and not args.no_hardware and sys.platform=='darwin':
        # Independent processes, serialized, no parallel access. Stop after
        # a hardware failure rather than try dependent operations blindly.
        for i in range(args.repeat):
            for name,cmd in (
                ('runtime',['bash','native/run_nvrm_vfd_probe.sh']),
                ('register',[sys.executable,'nvrm_register_probe.py']),
                ('root',[sys.executable,'nvrm_root_probe.py']),
                ('hierarchy',[sys.executable,'nvrm_hierarchy_probe.py']),
                ('capability',[sys.executable,'nvrm_capability_probe.py']),
                ('memory',[sys.executable,'nvrm_memory_probe.py']),
                ('mapping',[sys.executable,'nvrm_mapping_probe.py']),
                ('dma',[sys.executable,'nvrm_dma_probe.py']),
                ('channel-prep',[sys.executable,'nvrm_channel_prep_probe.py']),
                ('gpfifo',[sys.executable,'nvrm_gpfifo_probe.py']),
                ('channel-control',[sys.executable,'nvrm_channel_control_probe.py']),
            ):
                if args.focus and name!=args.focus:continue
                if not run(name+'-'+str(i+1),cmd,120):
                    good=False;break
            if not good:break
    expected=['abi']+[name+'-'+str(i+1) for i in range(args.repeat) for name in ('runtime','register','root','hierarchy','capability','memory','mapping','dma','channel-prep','gpfifo','channel-control') if not args.focus or name==args.focus]
    done={x['test'] for x in results}
    for name in expected:
        if name not in done:results.append(dict(test=name,state='skipped',reason='hardware disabled' if args.no_hardware else 'earlier gate failed'))
    for name in ('full-bind-abi.json','full-bind-guest.json','full-bind-worker-rw.json'):
        src=ROOT/name
        if results[0]['exit_code']==0 and src.is_file(): (out/name).write_bytes(src.read_bytes())
    revision=subprocess.run(['git','rev-parse','HEAD'],cwd=ROOT,capture_output=True,text=True).stdout.strip()
    report=dict(commit=revision,platform=platform.platform(),hardware_requested=not args.no_hardware,
                hardware_executed=any(x['test']!='abi' and x['state']!='skipped' for x in results),focus=args.focus,
                gpu_execution=False,passed=good,results=results)
    (out/'report.json').write_text(json.dumps(report,indent=2)+'\n')
    print('\nMATRIX '+('PASS' if good else 'REFUSED')+' report='+str(out/'report.json'),flush=True)
    return 0 if good else 1
if __name__=='__main__':raise SystemExit(main())
