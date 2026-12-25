#!/usr/bin/env python3
"""tools/cuinit/fence_latency.py PROBE_LOG [PROBE_LOG_AFTER] : submit -> fence latency of a rt_probe run (2508c38b:docs/historico/fence-latency.md).

Reads the probe's own lines and nothing else:
  "LABEL: submit -> fence X ms"                 Vulkan submits (vkQueueSubmit -> vkWaitForFences), NGX evaluations included
  "cuda-MODE #i: submit -> fence X ms gpu Y ms" CUDA driver API (cuLaunchKernel -> cuStreamSynchronize), phase c
  "NGX_CYCLE k/n"                                splits the NGX samples by cycle
  "NVG_EVENT_POLL caller=... ready= waited_us="  guest polls on RM event files (NVG_EVENT_TRACE=1)
  "mapped NAME base=0x.. span=0x.."              the loader's module map, to name each poll's caller
Prints n, p50, p99, max and how many samples took >= 5 ms, per group and per NGX cycle; with two logs, before and after
side by side. Nothing is inferred beyond those lines: a group with no samples is absent, not zero."""
import re
import sys

SUBMIT = re.compile(r'^(?P<label>.+?): submit -> fence (?P<ms>[0-9.]+) ms(?: gpu (?P<gpu>-?[0-9.]+) ms)?')
CYCLE = re.compile(r'^NGX_CYCLE (\d+)/(\d+)')
MAPPED = re.compile(r'mapped (\S+) base=(0x[0-9a-f]+) span=(0x[0-9a-f]+)')
POLL = re.compile(r'NVG_EVENT_POLL caller=(0x[0-9a-f]+) thread=\S+ rm=(\d+) host=(\d+) timeout_ms=(-?\d+) ready=(\d+) '
                  r'waited_us=(-?\d+) error=(\d+)')


def group(label):
    l = label.lower()
    if l.startswith('cuda-'):
        return 'CUDA ' + l.split()[0][5:] + ' launch->sync'
    if l.startswith('nvx-'):
        return 'NVX ' + ('PTX' if 'ptx' in l else 'cubin') + ' kernel'
    if 'ray-query' in l:
        return 'ray query'
    if 'trace-rays' in l:
        return 'RT pipeline'
    kind = 'create' if 'create' in l else 'eval sustained' if 'sustain' in l else 'eval'
    if ' fg ' in l or ' mfg ' in l:
        return 'NGX FG/MFG ' + kind
    if ' rr ' in l:
        return 'NGX RR ' + kind
    if l.startswith('dlss') or l.startswith('dlaa'):
        return 'NGX SR/DLAA ' + kind
    return 'other: ' + re.sub(r' #?\d+$', '', label)


def pct(v, p):
    s = sorted(v)
    i = int(p * len(s))
    return s[min(i, len(s) - 1)]


def parse(path):
    mods, samples, polls, cycle = [], {}, {}, 0
    for line in open(path, errors='replace'):
        line = line.rstrip('\n')
        m = MAPPED.search(line)
        if m:
            name, base, span = m.group(1), int(m.group(2), 16), int(m.group(3), 16)
            mods = [x for x in mods if x[0] != name] + [(name, base, span)]
            continue
        m = CYCLE.match(line)
        if m:
            cycle = int(m.group(1))
            continue
        m = POLL.search(line)
        if m:
            addr = int(m.group(1), 16)
            owner = next((f'{n}+0x{addr - b:x}' for n, b, s in mods if b <= addr < b + s), 'host/unknown')
            key = (owner.split('+')[0], int(m.group(4)))
            p = polls.setdefault(key, {'calls': 0, 'ready': 0, 'empty_wait': 0, 'us': [], 'sites': set()})
            p['calls'] += 1
            p['sites'].add(owner)
            if int(m.group(5)):
                p['ready'] += 1
            elif int(m.group(4)) != 0:
                p['empty_wait'] += 1
            p['us'].append(int(m.group(6)))
            continue
        m = SUBMIT.match(line)
        if m:
            g = group(m.group('label'))
            c = cycle if g.startswith('NGX') else 0
            samples.setdefault((g, c), []).append(float(m.group('ms')))
    return samples, polls


def row(v):
    if not v:
        return 'n=0'
    return 'n=%-3d p50 %7.2f  p99 %7.2f  max %7.2f  >=5ms %d' % (len(v), pct(v, .5), pct(v, .99), max(v), sum(x >= 5 for x in v))


def report(path):
    samples, polls = parse(path)
    print('== %s' % path)
    for (g, c) in sorted(samples):
        print('  %-28s %s  %s' % (g, 'cycle %d' % c if c else '       ', row(samples[(g, c)])))
    if polls:
        print('  guest polls on RM event files (NVG_EVENT_TRACE=1):')
        for (mod, to), p in sorted(polls.items()):
            us = p['us']
            print('    %-40s timeout %5d ms  calls %5d  ready %5d  empty waits %5d  waited us p50 %d p99 %d max %d  sites %d'
                  % (mod, to, p['calls'], p['ready'], p['empty_wait'], pct(us, .5), pct(us, .99), max(us), len(p['sites'])))
    else:
        print('  no NVG_EVENT_POLL lines (run without NVG_EVENT_TRACE=1, or no guest polled an RM event file)')
    return samples


def main():
    if len(sys.argv) not in (2, 3):
        print(__doc__)
        return 2
    a = report(sys.argv[1])
    if len(sys.argv) == 3:
        b = report(sys.argv[2])
        print('== before -> after (all cycles together)')
        groups = sorted({g for g, _ in a} | {g for g, _ in b})
        for g in groups:
            va = [x for (k, _), v in a.items() if k == g for x in v]
            vb = [x for (k, _), v in b.items() if k == g for x in v]
            if va and vb:
                print('  %-28s p50 %7.2f -> %7.2f  p99 %7.2f -> %7.2f  >=5ms %d/%d -> %d/%d'
                      % (g, pct(va, .5), pct(vb, .5), pct(va, .99), pct(vb, .99), sum(x >= 5 for x in va), len(va),
                         sum(x >= 5 for x in vb), len(vb)))
            else:
                print('  %-28s %s' % (g, 'only before' if va else 'only after'))
    return 0


if __name__ == '__main__':
    sys.exit(main())
