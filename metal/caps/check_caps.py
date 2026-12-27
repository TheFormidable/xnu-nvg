#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Check NVGMetal's capability table against what the driver really offers.

  python3 -I metal/caps/check_caps.py            print one line per claim and exit 1 on a rule violation

Inputs, all in metal/caps/: nvgmetal-caps.json (the claims), caps-620.70.06-decoded.json (nvg_caps_dump on the Mac,
feature bits named by native/inproc/decode_caps.py) and features-620.70.06.txt (the core VkPhysicalDeviceFeatures
words, which nvg_caps_dump does not print).

Each 'requires' entry resolves to yes, no or unknown:
  core:X.Y               the device's API version
  VK_*                   a device extension
  <featureName>          a feature bit, looked up in every decoded struct and in the core features
  module:*, air2nvvm:*, rmt:*, and anything with a comparison   unknown here (proved by the claim's own test)

Rules (exit 1 when broken):
  - a claim whose driver requirement is 'no' must be 'off';
  - a claim 'on' must name an 'evidence' run and have no driver requirement that is 'no' or unknown-by-driver;
  - every 'requires' entry that looks like a driver name must resolve (no typos silently reading as 'unknown');
  - a claim marked 'absent' (the hardware lacks it: ASTC, tile memory, sparse tier 2...) must be 'off';
  - a claim 'emulated' must not be 'absent', must say 'default': 'off' and 'opt_in': 'per-app', and must name an
    'evidence' run: emulation is never on by default and never stands in for a hardware claim;
  - 'frontal' ids (what NVGMetal's MTLDevice reads, metal/core/nvg_caps_claims.h) are unique, every 'needs' entry
    names one of them, and a claim 'on' needs every claim it 'needs' to be 'on'."""
import json
import pathlib
import re
import sys

HERE = pathlib.Path(__file__).resolve().parent
NOT_DRIVER = ('module:', 'air2nvvm:', 'rmt:')


def load_driver():
    caps = json.load(open(HERE / 'caps-620.70.06-decoded.json'))
    feats = {}
    for struct in caps['features_decoded'].values():
        feats.update(struct)
    for line in open(HERE / 'features-620.70.06.txt'):
        m = re.match(r'VkPhysicalDeviceFeatures (on|off)\(\d+\): (.*)', line)
        if m:
            for name in m.group(2).split():
                feats[name] = m.group(1) == 'on'
    api = tuple(int(x) for x in caps['device']['api'].split('.')[:2])
    return api, set(caps['device_extensions']), feats


def resolve(req, api, exts, feats):
    if req.startswith(NOT_DRIVER) or re.search(r'[<>=]', req):
        return 'unknown'
    if req.startswith('core:'):
        want = tuple(int(x) for x in req[5:].split('.'))
        return 'yes' if api >= want else 'no'
    if req.startswith('VK_'):
        return 'yes' if req in exts else 'no'
    if req in feats:
        return 'yes' if feats[req] else 'no'
    return 'unresolved'


def main():
    api, exts, feats = load_driver()
    table = json.load(open(HERE / 'nvgmetal-caps.json'))
    errors = 0
    frontal = {}
    for c in table['claims']:
        if 'frontal' in c:
            if c['frontal'] in frontal:
                print(f"FAIL frontal id {c['frontal']} used twice"); errors += 1
            frontal[c['frontal']] = c
    for c in table['claims']:
        res = {r: resolve(r, api, exts, feats) for r in c['requires']}
        driver = 'no' if 'no' in res.values() else ('yes' if all(v == 'yes' for v in res.values()) else 'partial')
        if c.get('absent'):
            driver = 'absent'
        problems = [f'unresolved requirement {r}' for r, v in res.items() if v == 'unresolved']
        if driver == 'no' and c['state'] != 'off':
            problems.append(f"driver lacks {[r for r, v in res.items() if v == 'no']} but state is {c['state']}")
        if c['state'] == 'on' and (not c.get('evidence') or driver == 'no'):
            problems.append("state 'on' needs an evidence run and a driver that offers every requirement")
        if c.get('absent') and c['state'] != 'off':
            problems.append(f"absent in the hardware but state is {c['state']}")
        if c['state'] == 'emulated' and (c.get('absent') or c.get('default') != 'off' or
                                         c.get('opt_in') != 'per-app' or not c.get('evidence')):
            problems.append("state 'emulated' needs default 'off', opt_in 'per-app', an evidence run and no 'absent'")
        for n in c.get('needs', []):
            if n not in frontal:
                problems.append(f'needs {n}, which no claim has as its frontal id')
            elif c['state'] == 'on' and frontal[n]['state'] != 'on':
                problems.append(f"state 'on' but it needs {n}, which is {frontal[n]['state']}")
        print(f"{'FAIL' if problems else 'ok  '} {c['state']:8s} driver={driver:8s} {c['metal']}" +
              ''.join(f'\n       {p}' for p in problems))
        errors += bool(problems)
    print(f"CAPS_CHECK {'PASS' if not errors else 'FAIL'} claims={len(table['claims'])} failures={errors}")
    return 1 if errors else 0


if __name__ == '__main__':
    sys.exit(main())
