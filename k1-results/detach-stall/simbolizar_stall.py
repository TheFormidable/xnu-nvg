import re, sys, subprocess, os, collections
S = os.path.dirname(os.path.abspath(__file__))
KEYS = re.compile(r'XnuNvgRM|nvxnu|NVGFramebuffer|NVGAccelerator|NVGDisplay|NVGRM|NVGAControl|IOGraphics|IONDRV|nvidia', re.I)
uuidx = {}
for l in open(os.path.join(S, 'uuidx.txt')):
    u, p = l.rstrip('\n').split(' ', 1)
    uuidx.setdefault(u, p)
SYSK = {'kernel': ('/System/Library/Kernels/kernel', 0xffffff8000200000),
        'IOGraphicsFamily': ('/System/Library/Extensions/IOGraphicsFamily.kext/Contents/MacOS/IOGraphicsFamily', 0),
        'IONDRVSupport': ('/System/Library/Extensions/IONDRVSupport.kext/Contents/MacOS/IONDRVSupport', 0)}
cache = {}
def atos(path, addrs):
    out = subprocess.run(['atos', '-arch', 'x86_64', '-o', path] + [hex(a) for a in addrs], capture_output=True, text=True).stdout.splitlines()
    return out

FR = re.compile(r'^(\s*)\*?(\d+)\s+(.*?)\s*\[0x[0-9a-f]+\](.*)$')
MOD = re.compile(r'\((\w[\w.-]*) \+ (\d+)\)')

def parse(fn):
    txt = open(fn, errors='replace').read().split('\n')
    # module uuid map from binary images lines
    muuid = {}
    for l in txt:
        m = re.search(r'com\.theformidable\.xnu-nvg\.(\w+) \(([^)]*)\)\s+<?([0-9A-F-]{36})', l)
        if m: muuid[m.group(1)] = m.group(3)
    threads = []  # (proc, header, frames[(indent, text, mod, off)])
    proc = None; cur = None
    for l in txt:
        if l.startswith('Process:'):
            proc = l.split(':', 1)[1].strip(); cur = None; continue
        m = re.match(r'^\s+Thread 0x[0-9a-f]+', l)
        if m and proc:
            cur = [proc, l.strip(), []]; threads.append(cur); continue
        if cur is None: continue
        fm = FR.match(l)
        if fm:
            mm = MOD.search(fm.group(3))
            cur[2].append((len(fm.group(1)), fm.group(3), fm.group(2), mm.group(1) if mm else None, int(mm.group(2)) if mm else None, fm.group(4)))
        elif l.strip() == '' or 'Binary Images' in l:
            if cur[2]: cur = None
    return txt, muuid, threads

def heavy(frames):
    path = []; last = -1
    for f in frames:
        if f[0] > last: path.append(f); last = f[0]
        else: break
    return path

def sym(path, muuid):
    out = []
    for ind, t, cnt, mod, off, tail in path:
        name = t
        if mod and t.startswith('???'):
            p = None; base = 0
            if mod in SYSK: p, base = SYSK[mod]
            elif mod in muuid and muuid[mod] in uuidx: p = uuidx[muuid[mod]]
            if p:
                k = (p, base + off)
                if k not in cache: cache[k] = (atos(p, [base + off]) or ['?'])[0]
                name = f'{cache[k]}  [{mod}+{off}]'
            else:
                name = f'{t} (sin binario para UUID)'
        out.append(f'{cnt:>4} {name}{tail}')
    return out

fn = sys.argv[1]
txt, muuid, threads = parse(fn)
print('#', os.path.basename(fn))
for l in txt[:40]:
    if l.startswith(('Date/Time', 'Time Since Boot', 'Boot args')): print(l)
sel = []
alltxt='\n'.join(txt)
reft=set(re.findall(r'(?:kernel_task \[0\]|WindowServer \[\d+\]) thread (0x[0-9a-f]+)', alltxt))
for th in threads:
    proc, hdr, fr = th
    hp = heavy(fr)
    tid=hdr.split()[1]
    blk=any('blocked by' in f[5] and 'spindump' not in f[5] for f in fr)
    if (proc.startswith(('kernel_task','WindowServer')) and tid in reft) or blk:
        sel.append(('blocked/ref', th, hp if any('blocked by' in f[5] for f in hp) or tid in reft else fr))
    elif 'shutdown has begun' in hdr or 'shutdown stall task' in hdr:
        sel.append(('launchd-reboot', th, hp))
    elif any(f[3] and KEYS.search(f[3]) for f in fr):
        # non-idle: include if any keyed frame anywhere
        sel.append(('key', th, hp if any(f[3] and KEYS.search(f[3]) for f in hp) else [f for f in fr]))
    elif proc.startswith('kernel_task') and len(hp) > 3 and not any('IOWorkLoop::threadMain' in x for x in []):
        sel.append(('kdeep', th, hp))
for kind, (proc, hdr, fr), path in sel:
    s = [x for x in sym(path, muuid) if not re.search(r'libdispatch|libsystem_pthread|^\s*\d+ \?\?\?( \(running\))?$', x)]
    if kind == 'kdeep' and (not any(re.search(r'IOPM|IOService::|PE_|halt|Restart|Shutdown|systemWill', x) for x in s) or any(re.search(r'terminateThread|waitForMatchingServiceWithToken', x) for x in s)):
        continue
    print(f'\n## [{kind}] {proc} :: {hdr[:140]}')
    # relevance: keyed frames + their neighbours, cap 30
    if len(s) > 30:
        idx = [i for i, f in enumerate(path) if f[3] and KEYS.search(f[3])] or list(range(len(s) - 30, len(s)))
        lo = max(0, min(idx) - 5); s = s[lo:lo + 30]
    print('\n'.join(s))
