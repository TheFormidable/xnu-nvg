#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Regenerate the RM <-> OS boundary inventory of NVIDIA open-gpu-kernel-modules (pista K, K0a).

  python3 -I gen_os_boundary.py OGKM_TREE [REF_NVRM_DIR] > ogkm-<version>-os-boundary.csv

OGKM_TREE is a checkout of NVIDIA/open-gpu-kernel-modules at the version the userland uses. REF_NVRM_DIR (optional) is
the reference driver's kexts/NVRM: only function *names* are looked up there, to mark which ones its port names; no code is read
into the output. Categories come from name patterns and are a starting point for the hand review of K0b."""
import csv
import pathlib
import re
import sys

RULES = [  # first match wins
    ('grid|vgx|hyper|vgpu|xen|sriov', 'virtualization'),
    ('soc|tegra|dsi|gpio|imp_|host1x|bpmp|carveout|clk|dpaux|freq|pg_mask|syncpoint|sor_lane|dp_uphy|window_head|hdcp|emu_seg',
     'soc-tegra'),
    ('nvswitch|nvlink|cray|imex|p2p|peer|egm|coherent_gpu', 'fabric-p2p'),
    ('cgroup|dmem', 'linux-cgroup'),
    ('tdisp|tdi_|spdm|cert|digest', 'confidential'),
    ('numa', 'numa'),
    ('uvm', 'uvm'),
    ('^rm_', 'rm-entry'),
    ('monotonic|time|timer|delay|clock|tick|nano', 'time'),
    ('semaphore|lock|spin|mutex|cond|rwlock|acquire|release|wait|wake|event|signal', 'sync'),
    ('device_vm_present|gpu_accessible|adapter_state|ctl_state|parent|match_gpu|state_ptr', 'device-state'),
    ('acpi|dsm', 'acpi'),
    ('process|pid|_ns$|_ns_|check_access|file_private|nvfp|dev_minor', 'process-security'),
    ('open_and_read_file|readonly_file|read_file|write_file|close_file', 'file-io'),
    ('firmware|gsp', 'firmware'),
    ('pci|bar|flr|config', 'pci'),
    ('get_page|put_page|offline_page|sgt|dma|iommu|sysmem|pages|phys|vtophys', 'dma-memory'),
    ('cpu', 'cpu'),
    ('io_read|io_write', 'port-io'),
    ('map|usermap|mmap', 'mapping'),
    ('alloc|free|memcpy|memset|mem|kmalloc|vmalloc', 'memory'),
    ('thread|queue|schedule|work|kthread|bh|isr|interrupt|msi|irq', 'threads-irq'),
    ('power|pm|suspend|resume|s2idle|rtd3|gc6|idle|holdoff', 'power'),
    ('registry|param', 'registry'),
    ('i2c|ddc|backlight', 'display-io'),
    ('console|screen_info', 'console'),
    ('efi|smbios|version_info|chassis|s0ix|is_openrm', 'platform'),
    ('log|print|dbg|crash|record|err|assert|bug_check|dump_stack', 'logging'),
    ('string|str|snprintf|random', 'libc'),
    ('cap|caps|security|uid|admin', 'security'),
    ('user', 'user-memory'),
]
NOT_DESKTOP = {'soc-tegra', 'virtualization', 'fabric-p2p', 'linux-cgroup', 'confidential', 'numa', 'uvm'}


def names(path, prefix):
    text = path.read_text(errors='ignore')
    return sorted(set(re.findall(r'NV_API_CALL\s+(' + prefix + r'_[a-z0-9_]+)', text)))


def category(fn):
    short = fn.split('_', 1)[1] if not fn.startswith('rm_') else fn
    for pattern, cat in RULES:
        if re.search(pattern, short):
            return cat
    return 'other'


def main():
    tree = pathlib.Path(sys.argv[1])
    reference = ''
    if len(sys.argv) > 2:
        reference = '\n'.join(p.read_text(errors='ignore') for p in pathlib.Path(sys.argv[2]).glob('*.c*'))
    os_h = tree / 'src/nvidia/arch/nvalloc/unix/include/os-interface.h'
    nv_h = tree / 'kernel-open/common/inc/nv.h'
    out = csv.writer(sys.stdout, lineterminator='\n')
    out.writerow(['function', 'side', 'category', 'relevant_desktop_dgpu', 'named_in_ref_port'])
    for side, header in (('os', os_h), ('nv', nv_h), ('rm', nv_h)):
        for fn in names(header, side):
            cat = category(fn)
            named = 'yes' if reference and re.search(r'[\s*]' + fn + r'\s*\(', reference) else ('no' if reference else '')
            out.writerow([fn, side, cat, 'no' if cat in NOT_DESKTOP else 'yes', named])


if __name__ == '__main__':
    main()
