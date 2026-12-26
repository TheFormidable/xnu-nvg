#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""K0c: the exact symbols NVIDIA's RM needs from the OS layer, from a real build of nv-kernel.o (pista K).

  make -C OGKM_TREE/src/nvidia -j$(nproc)            # NVIDIA's own build of the OS-independent RM, unmodified
  nm -u OGKM_TREE/src/nvidia/_out/Linux_x86_64/nv-kernel.o | awk '{print $2}' | sort -u > rm-undefined.txt
  python3 -I gen_rm_undefined.py rm-undefined.txt ogkm-<version>-os-behavior.csv > ogkm-<version>-rm-undefined.csv

Every undefined symbol of nv-kernel.o is something the controller has to provide, at least so that it links. Each one
gets a 'plan':
  implement     an os_*/nv_* function the K0a/K0b inventory marks relevant for a desktop dGPU
  stub          referenced, but the inventory marks it Tegra/SoC, NVLink/P2P, vGPU, cgroup, NUMA, confidential or UVM:
                it must exist and return NV_ERR_NOT_SUPPORTED / NV_FALSE (never pretend the feature is there)
  constant      page size and similar values
  crypto        libspdm_* crypto backend (Linux: kernel-open/nvidia/libspdm_*.c over the Linux crypto API)
  fabric-stub   nvswitch_os_* / nvlink_*: no NVSwitch or NVLink on this machine
  compiler      x86 retpoline thunks the Linux flags ask for; the XNU build changes the flag instead
  review        anything else, reviewed by hand"""
import csv
import re
import sys

CONST = {'os_page_size', 'os_page_mask', 'os_page_shift', 'os_max_page_size'}
OFF = re.compile(r'^os_(cc_|tdisp|imex|dma_buf)|^nv_uvm_')


def plan(name, inv):
    if name.startswith('__x86_indirect_thunk'):
        return 'compiler'
    if name.startswith('libspdm_'):
        return 'crypto'
    if name.startswith(('nvswitch_', 'nvlink_')):
        return 'fabric-stub'
    if name in CONST:
        return 'constant'
    row = inv.get(name)
    if row:
        return 'implement' if row['relevant_desktop_dgpu'] == 'yes' else 'stub'
    if OFF.search(name):
        return 'stub'
    return 'review'


def main():
    inv = {r['function']: r for r in csv.DictReader(open(sys.argv[2]))}
    w = csv.writer(sys.stdout, lineterminator='\n')
    w.writerow(['symbol', 'plan', 'category', 'may_sleep', 'checks_context', 'nv_status'])
    for name in sorted(l.strip() for l in open(sys.argv[1]) if l.strip()):
        r = inv.get(name, {})
        w.writerow([name, plan(name, inv), r.get('category', ''), r.get('may_sleep', ''), r.get('checks_context', ''),
                    r.get('nv_status', '')])


if __name__ == '__main__':
    main()
