#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""K0b: behaviour facts for every RM <-> OS boundary function, read from NVIDIA's Linux OS layer (pista K).

  python3 -I gen_behavior.py OGKM_TREE ogkm-<version>-os-boundary.csv > ogkm-<version>-os-behavior.csv

For each function in the K0a inventory, finds its definition in OGKM_TREE/kernel-open (the Linux realisation, MIT) and
records facts only, never code:
  file (kernel-open for os_*/nv_*, src/nvidia/arch/nvalloc/unix for the rm_* entries the RM itself provides), return type, NV_STATUS values it can return, whether it may sleep (calls a sleeping Linux primitive),
  whether it checks its context (NV_MAY_SLEEP, in_interrupt, irqs_disabled), whether it allocates, and the Linux
  primitives it uses (so the XNU realisation can pick the matching IOKit/Mach one).
Context is a static, first-level reading of the body (direct calls only); the K0b document reviews it by hand."""
import csv
import pathlib
import re
import sys

SLEEPING = r'\b(mutex_lock|down|down_read|down_write|down_interruptible|msleep|ssleep|usleep_range|schedule|schedule_timeout\w*|wait_event\w*|wait_for_completion\w*|vmalloc|vzalloc|kvmalloc|kvzalloc|kthread_\w+|flush_\w+|cancel_work_sync|request_firmware\w*|filp_open|kernel_read|copy_from_user|copy_to_user|get_user_pages\w*|pin_user_pages\w*|dma_alloc_coherent|cond_resched)\s*\('
ATOMIC_OK = r'\b(spin_lock\w*|spin_unlock\w*|atomic\w*|udelay|ndelay|mdelay|ktime_get\w*|readl|writel|ioread\w+|iowrite\w+)\s*\('
CONTEXT = r'\b(NV_MAY_SLEEP|in_interrupt|in_atomic|irqs_disabled|in_irq|NV_IN_ATOMIC)\b'
ALLOC = r'\b(kmalloc|kzalloc|kcalloc|vmalloc|vzalloc|kvmalloc|kvzalloc|NV_KMALLOC\w*|NV_VMALLOC\w*|os_alloc_mem|alloc_pages\w*|__get_free_pages|dma_alloc\w*|nv_alloc_\w+)\s*\('
GFP_ATOMIC = r'\bGFP_ATOMIC\b|NV_GFP_ATOMIC|GFP_NOWAIT'
PRIMS = r'\b(spin_lock\w*|mutex_\w+|down\w*|up\w*|init_rwsem|wait_event\w*|complete\w*|kmalloc|kzalloc|vmalloc|dma_\w+|pci_\w+|ioremap\w*|iounmap|ktime_get\w*|msleep|udelay|mdelay|schedule_work|queue_work|kthread_\w+|request_firmware\w*|acpi_\w+|pm_\w+|get_user_pages\w*|pin_user_pages\w*|remap_pfn_range|vm_insert\w*|copy_from_user|copy_to_user|printk|nv_printf)\s*\('


def bodies(tree):
    src = {}
    roots = [tree / 'kernel-open', tree / 'src' / 'nvidia' / 'arch' / 'nvalloc' / 'unix']  # OS layer; RM's unix glue (rm_*)
    for root in roots:
        for p in sorted(list(root.rglob('*.c')) + list(root.rglob('*.h'))):
            if any(x in p.parts for x in ('nvidia-uvm', 'nvidia-drm', 'nvidia-modeset', 'nvidia-peermem')):
                continue
            src[p] = p.read_text(errors='replace')
    return src


def find(name, src):
    head = re.compile(r'^([A-Za-z_][\w \*]*?)\b' + re.escape(name) + r'\s*\(([^;{]*)\)\s*\{', re.M)
    for p, text in src.items():
        m = head.search(text)
        if not m:
            continue
        i, depth = m.end() - 1, 0
        for j in range(i, len(text)):
            if text[j] == '{':
                depth += 1
            elif text[j] == '}':
                depth -= 1
                if depth == 0:
                    return p, ' '.join(m.group(1).split()), text[i:j + 1]
    return None, '', ''


def main():
    tree, inv = pathlib.Path(sys.argv[1]), sys.argv[2]
    src = bodies(tree)
    w = csv.writer(sys.stdout, lineterminator='\n')
    w.writerow(['function', 'side', 'category', 'relevant_desktop_dgpu', 'linux_file', 'returns', 'nv_status',
                'may_sleep', 'checks_context', 'allocates', 'atomic_alloc', 'linux_primitives'])
    for row in csv.DictReader(open(inv)):
        name = row['function']
        p, ret, body = find(name, src)
        statuses = sorted(set(re.findall(r'\bNV_(?:OK|ERR_\w+|WARN_\w+)\b', body)))
        prims = sorted(set(m.group(1) for m in re.finditer(PRIMS, body)))
        w.writerow([name, row['side'], row['category'], row['relevant_desktop_dgpu'],
                    str(p.relative_to(tree)) if p else '', ret, ' '.join(statuses),
                    'yes' if re.search(SLEEPING, body) else ('no' if body else ''),
                    'yes' if re.search(CONTEXT, body) else ('no' if body else ''),
                    'yes' if re.search(ALLOC, body) else ('no' if body else ''),
                    'yes' if re.search(GFP_ATOMIC, body) else ('no' if body else ''),
                    ' '.join(prims[:12])])


if __name__ == '__main__':
    main()
