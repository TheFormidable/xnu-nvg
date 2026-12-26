#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""U0 (K-UVM): classify every symbol nvidia-uvm 620.70.06 leaves undefined, for the ukc layer and nv_uvm_interface.

  python3 -I gen_uvm_inventory.py OUT/uvm-undefined.txt OUT/uvm-users.txt OGKM_TREE > ogkm-620.70.06-uvm-undefined.csv

Columns: symbol, family, plan, users (nvidia-uvm objects that reference it), rm_gpu_ops (for nvUvmInterface*: the RM
entry points NVIDIA's kernel-open/nvidia/nv_uvm_interface.c calls), note.
Plans:
  ukc          ukc implements it with Linux's behaviour, over nvxnu_kpi.h (the same KPI the RM's XNU layer uses)
  ukc-inline   only exists because of how Linux implements an inline or macro (static calls, tracepoints, per-CPU
               'current', paravirt, kmalloc internals, x86 memory layout); ukc's headers implement the inline, so the
               symbol never exists on XNU
  absent       a Linux feature XNU does not have; ukc answers the conftest as a Linux built without it, and anything
               left returns the error such a kernel returns (never pretends the feature is there)
  test-only    referenced only by nvidia-uvm's in-kernel self tests (UVM_TEST_* ioctls, not built for users)
  compiler     Linux build flags (retpoline, fentry, stack protector, UBSan, fortify, hardened usercopy): the XNU build
               uses its own flags and the symbol is not asked for
  interface    nvUvmInterface*: nv_uvm_interface for NVGRM (tramo U2), over the RM's rm_gpu_ops_*
"""
import csv
import re
import sys

# (regex, family, plan, note). First match wins.
RULES = [
    (r'^nvUvmInterface', 'interface', 'interface', 'U2: over rm_gpu_ops with NVGRM state'),
    (r'^__x86_indirect_thunk_|^__x86_return_thunk$', 'compiler', 'compiler', 'retpoline/return thunks'),
    (r'^__fentry__$', 'compiler', 'compiler', 'ftrace entry (-mfentry)'),
    (r'^__stack_chk_fail$', 'compiler', 'compiler', 'stack protector; XNU kexts have their own'),
    (r'^__ubsan_', 'compiler', 'compiler', 'UBSan of the distro kernel config'),
    (r'^fortify_panic$|^__check_object_size$', 'compiler', 'compiler', 'FORTIFY_SOURCE / hardened usercopy'),
    (r'^__this_module$', 'module', 'ukc-inline', 'THIS_MODULE'),
    (r'^param_ops_', 'module', 'ukc-inline', 'module_param: ukc keeps the default values (no boot-args yet)'),
    (r'^__SCT__', 'sched', 'ukc-inline', 'static calls behind cond_resched/might_sleep/preempt'),
    (r'^__tracepoint_|_do_trace_', 'mm', 'ukc-inline', 'mmap_lock tracepoints inside Linux inlines'),
    (r'^pv_ops$|^pcpu_hot$|^this_cpu_off$', 'arch', 'ukc-inline', 'paravirt and per-CPU current'),
    (r'^(page_offset_base|vmemmap_base|phys_base|sme_me_mask|__default_kernel_pte_mask|__virt_addr_valid)$', 'arch',
     'ukc-inline', 'x86 direct map / vmemmap layout behind __va, virt_to_page, pfn_to_page'),
    (r'^(kmalloc_caches|kmalloc_trace|random_kmalloc_seed|__kmalloc)$', 'memory', 'ukc', 'kmalloc'),
    (r'^(kfree|krealloc|ksize|kmem_cache_\w+)$', 'memory', 'ukc', 'slab'),
    (r'^(vmalloc|vzalloc|vfree|vmap|vunmap|is_vmalloc_addr|vmalloc_to_page)$', 'memory', 'ukc', 'vmalloc'),
    (r'^(alloc_pages|__alloc_pages|__free_pages|__folio_put|__folio_lock|unlock_page|set_page_dirty)$', 'memory', 'ukc',
     'struct page allocator'),
    (r'^(memcmp|memcpy|memset|strcmp|strrchr|snprintf|vsnprintf)$', 'libc', 'ukc', 'XNU exports most; ukc only adds the missing'),
    (r'^(_printk|___ratelimit|dump_stack|panic|BUG_func|__warn_printk)$', 'printk', 'ukc', 'printk/WARN/BUG over nvxnu_kpi_log'),
    (r'^(_copy_from_user|_copy_to_user)$', 'uaccess', 'ukc', 'copyin/copyout'),
    (r'^(__mutex_init|mutex_lock|mutex_trylock|mutex_unlock|ww_mutex_lock|ww_mutex_unlock)$', 'sync', 'ukc', 'mutex'),
    (r'^_raw_spin_', 'sync', 'ukc', 'spinlock'),
    (r'^(__init_rwsem|down_read|down_read_trylock|down_write|downgrade_write|up_read|up_write)$', 'sync', 'ukc', 'rwsem'),
    (r'^(down|down_interruptible|down_trylock|up)$', 'sync', 'ukc', 'semaphore'),
    (r'^(complete|wait_for_completion)$', 'sync', 'ukc', 'completion'),
    (r'^(__init_waitqueue_head|__wake_up|prepare_to_wait_event|finish_wait|init_wait_entry|schedule|wake_up_process)$',
     'sync', 'ukc', 'wait queues'),
    (r'^(bit_wait|out_of_line_wait_on_bit_lock|wake_up_bit)$', 'sync', 'ukc', 'wait_on_bit_lock'),
    (r'^(__rcu_read_lock|__rcu_read_unlock)$', 'sync', 'ukc', 'RCU read side'),
    (r'^(kthread_create_on_node|kthread_should_stop|kthread_stop|set_cpus_allowed_ptr)$', 'thread', 'ukc', 'kthreads'),
    (r'^(init_timer_key|delayed_work_timer_fn|queue_delayed_work_on|cancel_delayed_work|cancel_delayed_work_sync|'
     r'system_percpu_wq)$', 'workqueue', 'ukc', 'delayed work and timers'),
    (r'^(ktime_get_raw|__udelay|msleep|usleep_range_state|__usecs_to_jiffies)$', 'time', 'ukc', 'time and delays'),
    (r'^(rb_erase|rb_first|rb_insert_color)$', 'tree', 'ukc', 'rbtree (own implementation)'),
    (r'^radix_tree_', 'tree', 'ukc', 'radix tree (own implementation)'),
    (r'^mtree_load$', 'tree', 'absent', 'maple tree: only HMM uses it'),
    (r'^(__bitmap_|_find_)', 'bitmap', 'ukc', 'bitmaps and find_bit'),
    (r'^(__sw_hweight32|__sw_hweight64|sort)$', 'lib', 'ukc', 'hweight, sort'),
    (r'^(alloc_chrdev_region|unregister_chrdev_region|cdev_)', 'chardev', 'ukc',
     'the device node is XnuNvgUVM (U3); ukc keeps nvidia-uvm\'s registration as bookkeeping'),
    (r'^(fget|fput)$', 'file', 'ukc', 'UVM_MM_INITIALIZE.uvmFd and tools: the per-process descriptor table of XnuNvgUVM'),
    (r'^(proc_|seq_|single_open|single_release)', 'procfs', 'absent',
     'no procfs on XNU: proc_mkdir returns NULL as Linux without CONFIG_PROC_FS'),
    (r'^(__task_pid_nr_ns)$', 'sched', 'ukc', 'task pid'),
    (r'^(mmput|__mmdrop)$', 'mm', 'ukc', 'mm_struct reference (one per XNU task)'),
    (r'^(find_vma|find_vma_intersection|handle_mm_fault|get_user_pages_remote|pin_user_pages|pin_user_pages_remote|'
     r'unpin_user_page|vm_insert_page|remap_pfn_range|unmap_mapping_range|vm_get_page_prot|address_space_init_once)$',
     'mm', 'ukc', 'user mappings: needed by managed memory and mmap of /dev/nvidia-uvm (later tranche)'),
    (r'^(hmm_range_fault|make_device_exclusive_range|migrate_|memremap_pages|memunmap_pages|devm_memunmap_pages|'
     r'get_dev_pagemap|zone_device_page_init|request_free_mem_region|__put_devmap_managed_page_refs|devmap_managed_key|'
     r'mmu_interval_|__mmu_notifier_register)', 'hmm', 'absent', 'HMM/ZONE_DEVICE/mmu_notifier: not on XNU'),
    (r'^(node_data|node_states|numa_node|__node_distance|nr_node_ids|node_to_cpumask_map)$', 'numa', 'absent',
     'one node, as Linux without CONFIG_NUMA'),
    (r'^(nr_cpu_ids|__cpu_possible_mask)$', 'cpu', 'ukc', 'CPU count and masks'),
    (r'^iommu_sva_', 'iommu', 'absent', 'ATS/SVA: no IOMMU SVA on XNU'),
    (r'^dma_buf_', 'dmabuf', 'absent', 'no dma-buf on XNU'),
    (r'^pci_p2pdma_', 'pci', 'absent', 'PCI P2PDMA'),
    (r'^(pci_dev_put|pci_device_is_present|pci_get_domain_bus_and_slot)$', 'pci', 'ukc', 'pci_dev lookup over nvxnu_kpi_pci'),
    (r'^(dma_alloc_attrs|dma_free_attrs|dma_map_page_attrs|dma_unmap_page_attrs|dma_map_sg_attrs|dma_unmap_sg_attrs|'
     r'dma_map_sgtable|dma_sync_sg_for_cpu|dma_sync_sg_for_device)$', 'dma', 'ukc', 'DMA mapping over nvxnu_kpi_dma_map'),
    (r'^(sg_|__sg_page_iter_)', 'dma', 'ukc', 'scatterlist'),
    (r'^(get_mem_cgroup_from_mm|int_active_memcg)$', 'memcg', 'absent', 'memory cgroups'),
    (r'^cc_mkdec$', 'cc', 'absent', 'confidential computing'),
    (r'^hugetlb_optimize_vmemmap_key$', 'mm', 'ukc-inline', 'page_fixed_fake_head inline'),
    (r'^(ioremap_cache|iounmap|memset_io|__release_region|iomem_resource)$', 'io', 'ukc', 'ioremap over nvxnu_kpi_map_range'),
]


def rm_gpu_ops(tree):
    src = open(f'{tree}/kernel-open/nvidia/nv_uvm_interface.c').read()
    out = {}
    for m in re.finditer(r'^\w[\w \*]*?\b(nvUvmInterface\w+)\s*\(', src, re.M):
        start = src.find('{', m.end())
        depth, i = 0, start
        while True:
            if src[i] == '{':
                depth += 1
            elif src[i] == '}':
                depth -= 1
                if depth == 0:
                    break
            i += 1
        out[m.group(1)] = sorted(set(re.findall(r'\b(rm_gpu_ops_\w+|nv_uvm_\w+|rm_\w+)\s*\(', src[start:i])))
    return out


def main():
    undef = [l.strip() for l in open(sys.argv[1]) if l.strip()]
    users = {}
    for l in open(sys.argv[2]):
        s, o = l.split()
        users.setdefault(s, []).append(o)
    ops = rm_gpu_ops(sys.argv[3])
    w = csv.writer(sys.stdout, lineterminator='\n')
    w.writerow(['symbol', 'family', 'plan', 'users', 'rm_gpu_ops', 'note'])
    bad = []
    for s in undef:
        fam = plan = note = None
        for rx, f, p, n in RULES:
            if re.search(rx, s):
                fam, plan, note = f, p, n
                break
        if fam is None:
            bad.append(s)
            fam, plan, note = 'review', 'review', ''
        u = sorted(set(users.get(s, [])))
        if plan in ('ukc', 'absent') and u and all('test' in x for x in u):
            plan = 'test-only'
        w.writerow([s, fam, plan, ' '.join(u), ' '.join(ops.get(s, [])), note])
    if bad:
        sys.stderr.write('unclassified: ' + ' '.join(bad) + '\n')
        sys.exit(1)


if __name__ == '__main__':
    main()
