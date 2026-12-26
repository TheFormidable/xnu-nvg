// SPDX-License-Identifier: GPL-3.0-only
// ukc: CPU count and masks, the single NUMA node, on_each_cpu (ukc/cpu.h).
#include "ukc_internal.h"

unsigned int nr_cpu_ids = 1;
struct cpumask __cpu_possible_mask;
struct cpumask __cpu_online_mask;
nodemask_t ukc_node_states[NR_NODE_STATES];

int ukc_cpu_init(void)
{
    unsigned int n = nvxnu_kpi_cpu_count(), i;
    if (n == 0) n = 1;
    if (n > NR_CPUS) n = NR_CPUS;
    nr_cpu_ids = n;
    memset(&__cpu_possible_mask, 0, sizeof(__cpu_possible_mask));
    memset(&__cpu_online_mask, 0, sizeof(__cpu_online_mask));
    for (i = 0; i < n; i++) { __set_bit(i, __cpu_possible_mask.bits); __set_bit(i, __cpu_online_mask.bits); }
    for (i = 0; i < NR_NODE_STATES; i++) { ukc_node_states[i].bits[0] = 1UL; }
    return 0;
}

unsigned int ukc_cpu_number(void)
{
    unsigned int c = nvxnu_kpi_cpu_number();
    return c < nr_cpu_ids ? c : 0;
}

void on_each_cpu(smp_call_func_t fn, void *info, int wait)
{
    (void)wait;   /* the rendezvous always waits, which is the stronger answer */
    might_sleep();
    ukc_kpi_on_each_cpu(fn, info);
}

int smp_call_function_single(int cpu, smp_call_func_t fn, void *info, int wait)
{
    (void)cpu; (void)fn; (void)info; (void)wait;
    return -ENXIO;   /* no KPI to run a function on one chosen CPU; nvidia-uvm does not call it (U1 gate) */
}

/* the highest page frame of RAM, for node_end_pfn on the one node: the 46-bit physical space x86_64 XNU maps */
unsigned long ukc_max_pfn(void) { return (unsigned long)((1ULL << 46) >> PAGE_SHIFT); }
