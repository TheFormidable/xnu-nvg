#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Aggregate libobjc message logs (/tmp/msgSends-<pid>) into the SPI census of the Metal plugin.

  python3 -I aggregate.py --app MetalTest /tmp/msgSends-1234 [more logs] > census-MetalTest.json

A log line is "<+|-> <receiver class> <implementing class> <selector>". Kept: receivers whose class starts with one of
--prefix (default NVMTL, MTLIOAccel, _MTL). For each (receiver class, selector): count, the implementing class (the
plugin's own, or Apple's base class when the plugin does not implement it) and whether the selector is public API
(present in the SDK's Metal headers given with --sdk-headers) or SPI."""
import argparse
import collections
import json
import pathlib
import re


def public_selectors(headers):
    sels = set()
    for h in headers:
        for p in pathlib.Path(h).rglob('*.h'):
            text = p.read_text(errors='ignore')
            for decl in re.findall(r'^[-+]\s*\([^;{]*?\)\s*([^;{]+?)\s*(?:API_|NS_|MTL_|__|;|$)', text, re.M):
                parts = re.findall(r'(\w+)\s*:', decl)
                sels.add(''.join(x + ':' for x in parts) if parts else decl.split()[0])
            for prop in re.findall(r'@property[^;]*?(\w+)\s*(?:API_|NS_|;)', text):
                sels.add(prop)
    return sels


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('logs', nargs='+')
    ap.add_argument('--app', required=True)
    ap.add_argument('--prefix', action='append', default=None)
    ap.add_argument('--sdk-headers', action='append', default=[])
    a = ap.parse_args()
    prefixes = tuple(a.prefix or ['NVMTL', 'MTLIOAccel', '_MTL'])
    public = public_selectors(a.sdk_headers) if a.sdk_headers else None
    count = collections.Counter()
    impl = {}
    for log in a.logs:
        with open(log, errors='ignore') as f:
            for line in f:
                p = line.split()
                if len(p) != 4 or p[0] not in '+-' or not p[1].startswith(prefixes):
                    continue
                key = (p[0], p[1], p[3])
                count[key] += 1
                impl[key] = p[2]
    rows = []
    for (kind, cls, sel), n in sorted(count.items(), key=lambda kv: (kv[0][1], kv[0][2])):
        row = {'receiver': cls, 'kind': 'class' if kind == '+' else 'instance', 'selector': sel, 'count': n,
               'implemented_by': impl[(kind, cls, sel)]}
        if public is not None:
            row['api'] = 'public' if sel in public else 'spi'
        rows.append(row)
    print(json.dumps({'app': a.app, 'prefixes': prefixes, 'messages': rows}, indent=1))


if __name__ == '__main__':
    main()
