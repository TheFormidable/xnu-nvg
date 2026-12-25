#!/usr/bin/env python3
"""K0e: generate the honest stubs of the XNU layer from NVIDIA's own declarations.

Input: kernel/inventory/ogkm-620.70.06-rm-prototypes.csv (gen_rm_prototypes.py) and the K0b plan
(ogkm-620.70.06-rm-undefined.csv). Output: kernel/xnu/gen/nvxnu_stubs_<group>.c, one file per group of NVIDIA
headers, each including the headers that declare its functions, so the compiler checks every stub against NVIDIA's
prototype.

A stub never pretends the feature exists. Its value is, in this order:
  1. an explicit entry in POLICY below, which cites where the value comes from (the Linux implementation for a
     desktop dGPU without the feature, or NVIDIA's own non-Linux fallback in os-interface.h), or
  2. the "not supported" value of its return type (NV_ERR_NOT_SUPPORTED, NVL_ERR_NOT_SUPPORTED, false, NULL).
A stub returning a plain integer with no POLICY entry is an error: there is no honest default for an integer.
Every stub reports its first call through nvxnu_stub_hit(), as the reference driver kext does with "NVRM-xnu: STUB".

usage: gen_stubs.py <prototypes.csv> <plan.csv> <out-dir>
"""
import csv, os, sys
from collections import defaultdict

proto_csv, plan_csv, out = sys.argv[1:4]

# Fabric/NVLink/NVSwitch helpers that are plain utilities (memory, strings, locks, time, printing). They are
# implemented for real in kernel/xnu/src, not stubbed: a lock or a memcpy has no "not supported" answer.
FABRIC_UTIL = {
    'nvlink_acquireLock', 'nvlink_allocLock', 'nvlink_assert', 'nvlink_free', 'nvlink_freeLock',
    'nvlink_get_platform_time', 'nvlink_malloc', 'nvlink_memcpy', 'nvlink_memset', 'nvlink_releaseLock',
    'nvlink_sleep', 'nvlink_strcmp', 'nvlink_strcpy', 'nvlink_strlen',
    'nvswitch_os_assert_log', 'nvswitch_os_free', 'nvswitch_os_get_platform_time',
    'nvswitch_os_get_platform_time_epoch', 'nvswitch_os_malloc_trace', 'nvswitch_os_mem_read32',
    'nvswitch_os_mem_write32', 'nvswitch_os_memcpy', 'nvswitch_os_memset', 'nvswitch_os_print',
    'nvswitch_os_report_error', 'nvswitch_os_sleep', 'nvswitch_os_snprintf', 'nvswitch_os_strlen',
    'nvswitch_os_strncmp', 'nvswitch_os_vsnprintf', 'nvswitch_os_get_pid', 'nvswitch_os_get_os_version',
    'nvswitch_os_override_platform',
}
# Planned as stubs in K0b but with a real answer on macOS: implemented in kernel/xnu/src.
IMPLEMENT_INSTEAD = {
    'os_get_cpu_frequency',  # Linux measures it (cpufreq or TSC over 250 ms); XNU knows the TSC frequency
    # K-UVM U2: nv.c's UVM hooks are in src/nvxnu_device.c; nv_uvm_suspend/resume come from NVIDIA's
    # nv_uvm_interface.c when nvidia-uvm is linked, else from src/nvxnu_uvm_absent.c (NVIDIA's own non-UVM answer)
    'nv_schedule_uvm_drain_p2p', 'nv_schedule_uvm_isr', 'nv_schedule_uvm_resume_p2p', 'nv_uvm_resume', 'nv_uvm_suspend',
}

# symbol -> (C expression returned, where the value comes from)
POLICY = {
    'nv_tegra_get_rm_interface_type': ('NV_ERR_NOT_SUPPORTED', 'kernel-open/nvidia/nv-ipc-soc.c, non-Tegra build'),
    'os_cgroup_implementation': ('OS_CGROUP_IMPL_NONE', 'os-interface.h, non-Linux fallback'),
    'os_cgroup_for_pid': ('NULL', 'os-interface.h, non-Linux fallback'),
    'os_cgroup_get_from_fd': ('NULL', 'os-interface.h, non-Linux fallback'),
    'os_cgroup_parent': ('NULL', 'os-interface.h, non-Linux fallback'),
    'os_dmem_cgroup_register_region': ('NULL', 'os-interface.h, non-Linux fallback'),
    'os_dmem_cgroup_try_charge': ('NV_OK', 'os-interface.h, non-Linux fallback: no cgroup controller, so no limit '
                                  'to exceed; memacct.c keeps the NULL pool and later uncharges it (empty stub)'),
    'os_dmem_cgroup_state_evict_valuable': ('NV_FALSE', 'os-interface.h, non-Linux fallback'),
    'os_get_grid_csp_support': ('0', 'kernel-open/nvidia/os-interface.c without NV_GRID_BUILD_CSP'),
    'os_imex_channel_count': ('0', 'kernel-open/nvidia/nv-caps-imex.c: NVreg_ImexChannelCount, 0 without IMEX'),
    'os_imex_channel_get': ('-1', 'kernel-open/nvidia/nv-caps-imex.c: -1 when the fd is not an IMEX channel'),
    'libspdm_x509_compare_date_time': ('-3', 'kernel-open/nvidia/libspdm_x509.c returns -3 on Linux too'),
    'nvlink_is_admin': ('0', 'no fabric manager on this machine: the caller is not its admin'),
    'nvlink_is_fabric_manager': ('0', 'no fabric manager on this machine'),
    'nvswitch_os_is_admin': ('0', 'no fabric manager on this machine: the caller is not its admin'),
    'nvswitch_os_is_fabric_manager': ('0', 'no fabric manager on this machine'),
}
# NVIDIA's non-Linux fallback for these is an empty macro, so they return nothing and pass no out-parameter.
EMPTY_OK = {'os_dmem_cgroup_unregister_region', 'os_dmem_cgroup_uncharge', 'os_dmem_cgroup_pool_state_put',
            'os_cgroup_put', 'os_cgroup_get'}
# os_dmem_cgroup_try_charge returns NV_OK, so its out-parameters must say "no pool" explicitly.
OUT_NULL = {'os_dmem_cgroup_try_charge': ['ret_pool', 'ret_limit_pool']}

DEFAULT = {'NV_STATUS': 'NV_ERR_NOT_SUPPORTED', 'NvlStatus': 'NVL_ERR_NOT_SUPPORTED',
           'NvBool': 'NV_FALSE', '_Bool': 'false', 'bool': 'false'}

GROUP = {  # declaring unit -> (file suffix, headers to include, relative to the tree root)
    'arch/nvalloc/unix/src/os.c': ('os', ['src/nvidia/arch/nvalloc/unix/include/os-interface.h',
                                          'src/nvidia/arch/nvalloc/unix/include/nv.h']),
    'src/kernel/vgpu/vgpu_events.c': ('os', []),
    'src/libraries/libspdm/3.5.0/library/spdm_crypt_lib/libspdm_crypt_cert.c':
        ('crypto', ['src/nvidia/src/libraries/libspdm/3.5.0/include/hal/base.h',
                    'src/nvidia/src/libraries/libspdm/3.5.0/include/hal/library/cryptlib.h',
                    'src/nvidia/src/libraries/libspdm/nvidia/nvspdm_cryptlib_extensions.h']),
    'src/kernel/gpu/conf_compute/ccsl.c': ('crypto', []),
    '../common/nvswitch/kernel/nvswitch.c': ('nvswitch', ['src/common/nvswitch/kernel/inc/common_nvswitch.h']),
    '../common/nvlink/kernel/nvlink/interface/nvlink_ioctl_entry.c':
        ('nvlink', ['src/common/nvlink/interface/nvlink_os.h']),
}

plan = {r['symbol']: r['plan'] for r in csv.DictReader(open(plan_csv))}
files, report = defaultdict(list), []
for r in csv.DictReader(open(proto_csv)):
    s = r['symbol']
    p = plan.get(s)
    if p not in ('stub', 'fabric-stub', 'crypto') or s in FABRIC_UTIL or s in IMPLEMENT_INSTEAD:
        continue
    suffix, _ = GROUP[r['unit']]
    if r['kind'] == 'variable':
        # a feature flag the RM reads: the feature does not exist on this machine (no confidential computing, ...)
        if r['ret'] not in DEFAULT:
            sys.exit(f'K0E {s}: stub variable of type {r["ret"]} needs a POLICY entry')
        val = POLICY.get(s, (DEFAULT[r['ret']], 'feature absent'))
        files[suffix].append((p, s, val[1], f'{r["ret"]} {s} = {val[0]};', None))
        report.append((s, p, r['ret'], val[0], val[1]))
        continue
    ret = r['ret']
    if s in POLICY:
        val, why = POLICY[s]
    elif ret == 'void':
        val, why = None, 'void' if s not in EMPTY_OK else 'os-interface.h, non-Linux fallback (empty)'
    elif ret in DEFAULT:
        val, why = DEFAULT[ret], 'not supported'
    elif ret.rstrip().endswith('*'):
        val, why = 'NULL', 'not supported'
    else:
        sys.exit(f'K0E {s} returns {ret}: an integer stub needs an explicit POLICY entry')
    params = [] if r['params'] == 'void' else r['params'].split(' | ')
    named, outs = [], []
    for i, prm in enumerate(params):
        if prm == '...':
            named.append('...'); continue
        t, _, nm = prm.rpartition(' ')
        if not t or nm in ('*', '**') or not nm.isidentifier() or nm in ('const', 'void', 'char', 'int', 'NvU32',
                                                                          'NvU64', 'NvBool', 'NvLength', 'va_list'):
            t, nm = prm, f'a{i}'  # unnamed in NVIDIA's header
        named.append(f'{t} {nm}' if not t.endswith('*') else f'{t}{nm}')
        if nm in OUT_NULL.get(s, []):
            outs.append(nm)
    if r['variadic'] == '1':
        named.append('...')
    body = [f'    NVXNU_STUB_HIT("{s}");']
    body += [f'    if ({o} != NULL) *{o} = NULL;' for o in outs]
    body += [f'    return {val};'] if val is not None else []
    cc = ' NV_API_CALL' if suffix == 'os' else ''  # the calling-convention macro of os-interface.h/nv.h
    files[suffix].append((p, s, why, f'{ret}{cc} {s}({", ".join(named) or "void"})', body))
    report.append((s, p, ret, val if val is not None else '(void)', why))

os.makedirs(out, exist_ok=True)
hdrs = defaultdict(list)
for unit, (suffix, h) in GROUP.items():
    hdrs[suffix] += h
for suffix, stubs in sorted(files.items()):
    with open(os.path.join(out, f'nvxnu_stubs_{suffix}.c'), 'w') as f:
        f.write('/* Generated by kernel/xnu/gen_stubs.py from NVIDIA\'s own declarations. Do not edit.\n'
                ' * Honest stubs: none of these pretends the feature exists. See 2508c38b:docs/historico/diseno/K0e-capa-xnu.md. */\n')
        for h in hdrs[suffix]:
            f.write(f'#include "{h}"\n')
        f.write('#include "nvxnu_stub.h"\n\n')
        for p, s, why, decl, body in stubs:
            if body is None:
                f.write(f'/* {p}: {why} */\n{decl}\n\n')
            else:
                f.write(f'/* {p}: {why} */\n{decl}\n{{\n' + '\n'.join(body) + '\n}\n\n')
with open(os.path.join(out, 'stubs.csv'), 'w', newline='') as f:
    w = csv.writer(f, lineterminator='\n')
    w.writerow(['symbol', 'plan', 'returns', 'value', 'source'])
    w.writerows(report)
print(f'K0E stubs {len(report)} files {len(files)} fabric_util {len(FABRIC_UTIL)} implement_instead {len(IMPLEMENT_INSTEAD)}')
