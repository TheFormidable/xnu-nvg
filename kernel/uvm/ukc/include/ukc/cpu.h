/* SPDX-License-Identifier: GPL-3.0-only */
/* ukc: CPUs, cpumasks, per-CPU data, NUMA as a one-node machine (linux/cpumask.h, smp.h, percpu.h, topology.h,
 * numa.h, nodemask.h, mmzone.h). XNU exposes no NUMA topology to kexts: ukc is Linux built without CONFIG_NUMA
 * (MAX_NUMNODES 1, node 0 has every CPU and all memory). src/ukc_cpu.c. */
#ifndef UKC_CPU_H
#define UKC_CPU_H

#define NR_CPUS 256
extern unsigned int nr_cpu_ids;
typedef struct cpumask { unsigned long bits[BITS_TO_LONGS(NR_CPUS)]; } cpumask_t;
typedef struct cpumask cpumask_var_t[1];
extern struct cpumask __cpu_possible_mask;
extern struct cpumask __cpu_online_mask;
#define cpu_possible_mask ((const struct cpumask *)&__cpu_possible_mask)
#define cpu_online_mask   ((const struct cpumask *)&__cpu_online_mask)
#define cpu_present_mask  cpu_possible_mask
#define cpumask_bits(m)   ((m)->bits)
static inline void cpumask_set_cpu(unsigned int c, struct cpumask *m) { set_bit(c, m->bits); }
static inline void cpumask_clear_cpu(unsigned int c, struct cpumask *m) { clear_bit(c, m->bits); }
static inline bool cpumask_test_cpu(int c, const struct cpumask *m) { return test_bit(c, m->bits); }
static inline void cpumask_clear(struct cpumask *m) { bitmap_zero(m->bits, nr_cpu_ids); }
static inline void cpumask_setall(struct cpumask *m) { bitmap_fill(m->bits, nr_cpu_ids); }
static inline bool cpumask_empty(const struct cpumask *m) { return bitmap_empty(m->bits, nr_cpu_ids); }
static inline unsigned int cpumask_weight(const struct cpumask *m) { return bitmap_weight(m->bits, nr_cpu_ids); }
static inline void cpumask_copy(struct cpumask *d, const struct cpumask *s) { bitmap_copy(d->bits, s->bits, nr_cpu_ids); }
static inline bool cpumask_subset(const struct cpumask *a, const struct cpumask *b) { return bitmap_subset(a->bits, b->bits, nr_cpu_ids); }
static inline bool cpumask_equal(const struct cpumask *a, const struct cpumask *b) { return bitmap_equal(a->bits, b->bits, nr_cpu_ids); }
static inline bool cpumask_intersects(const struct cpumask *a, const struct cpumask *b) { return bitmap_intersects(a->bits, b->bits, nr_cpu_ids); }
static inline bool cpumask_and(struct cpumask *d, const struct cpumask *a, const struct cpumask *b) { return bitmap_and(d->bits, a->bits, b->bits, nr_cpu_ids); }
static inline void cpumask_or(struct cpumask *d, const struct cpumask *a, const struct cpumask *b) { bitmap_or(d->bits, a->bits, b->bits, nr_cpu_ids); }
static inline unsigned int cpumask_first(const struct cpumask *m) { return (unsigned int)find_first_bit(m->bits, nr_cpu_ids); }
static inline unsigned int cpumask_next(int n, const struct cpumask *m) { return (unsigned int)find_next_bit(m->bits, nr_cpu_ids, n + 1); }
#define for_each_cpu(cpu, mask) for ((cpu) = -1; (cpu) = (int)cpumask_next((cpu), (mask)), (cpu) < (int)nr_cpu_ids;)
#define for_each_possible_cpu(cpu) for_each_cpu((cpu), cpu_possible_mask)
#define for_each_online_cpu(cpu)   for_each_cpu((cpu), cpu_online_mask)
#define for_each_present_cpu(cpu)  for_each_cpu((cpu), cpu_present_mask)
static inline bool zalloc_cpumask_var(cpumask_var_t *m, gfp_t f) { (void)f; cpumask_clear(*m); return true; }
static inline bool alloc_cpumask_var(cpumask_var_t *m, gfp_t f) { (void)f; return true; }
static inline void free_cpumask_var(cpumask_var_t m) { (void)m; }
#define num_possible_cpus() cpumask_weight(cpu_possible_mask)
#define num_online_cpus()   cpumask_weight(cpu_online_mask)
#define num_present_cpus()  num_possible_cpus()
#define cpu_online(c)       cpumask_test_cpu((c), cpu_online_mask)
#define cpu_possible(c)     cpumask_test_cpu((c), cpu_possible_mask)
unsigned int ukc_cpu_number(void);
#define raw_smp_processor_id() ((int)ukc_cpu_number())
#define smp_processor_id()     ((int)ukc_cpu_number())
#define get_cpu()              ({ preempt_disable(); smp_processor_id(); })
#define put_cpu()              preempt_enable()
/* runs fn on every CPU and, with wait, returns after all ran (nv_uvm_interface's flush_top_half). */
typedef void (*smp_call_func_t)(void *info);
void on_each_cpu(smp_call_func_t fn, void *info, int wait);
int  smp_call_function_single(int cpu, smp_call_func_t fn, void *info, int wait);

/* per-CPU data: an array of nr_cpu_ids copies */
#define DEFINE_PER_CPU(type, name)  __typeof__(type) name[NR_CPUS]
#define DECLARE_PER_CPU(type, name) extern __typeof__(type) name[NR_CPUS]
#define per_cpu(var, cpu)           ((var)[cpu])
#define per_cpu_ptr(ptr, cpu)       (&(ptr)[cpu])
#define this_cpu_ptr(ptr)           (&(ptr)[smp_processor_id()])
#define get_cpu_ptr(ptr)            ({ preempt_disable(); this_cpu_ptr(ptr); })
#define put_cpu_ptr(ptr)            preempt_enable()
#define get_cpu_var(var)            (*({ preempt_disable(); &(var)[smp_processor_id()]; }))
#define put_cpu_var(var)            preempt_enable()

/* NUMA: one node */
#define MAX_NUMNODES   1
#define NODES_SHIFT    0
#define NUMA_NO_NODE   (-1)
#define nr_node_ids    1u
#define first_online_node 0
typedef struct { unsigned long bits[1]; } nodemask_t;
#define NODE_MASK_NONE ((nodemask_t){ { 0 } })
#define NODE_MASK_ALL  ((nodemask_t){ { 1UL } })
enum node_states { N_POSSIBLE, N_ONLINE, N_NORMAL_MEMORY, N_HIGH_MEMORY = N_NORMAL_MEMORY, N_MEMORY, N_CPU,
                   N_GENERIC_INITIATOR, NR_NODE_STATES };
extern nodemask_t ukc_node_states[NR_NODE_STATES];   /* node 0 in every state */
static inline int node_state(int node, enum node_states s) { return node >= 0 && node < MAX_NUMNODES && test_bit(node, ukc_node_states[s].bits); }
static inline int node_online(int node) { return node_state(node, N_ONLINE); }
static inline int node_possible(int node) { return node_state(node, N_POSSIBLE); }
#define node_possible_map (ukc_node_states[N_POSSIBLE])
#define node_online_map   (ukc_node_states[N_ONLINE])
static inline unsigned int __nodes_weight(const nodemask_t *m, unsigned int bits) { return bitmap_weight(m->bits, bits); }
#define num_possible_nodes() 1
static inline unsigned long node_start_pfn(int nid) { (void)nid; return 0; }
unsigned long ukc_max_pfn(void);
static inline unsigned long node_end_pfn(int nid) { (void)nid; return ukc_max_pfn(); }
#define node_isset(n, m)        test_bit((n), (m).bits)
#define node_set(n, m)          __set_bit((n), (m).bits)
#define node_clear(n, m)        __clear_bit((n), (m).bits)
#define node_test_and_set(n, m) __test_and_set_bit((n), (m).bits)
#define nodes_clear(m)          bitmap_zero((m).bits, MAX_NUMNODES)
#define nodes_empty(m)          bitmap_empty((m).bits, MAX_NUMNODES)
#define nodes_weight(m)         bitmap_weight((m).bits, MAX_NUMNODES)
#define first_node(m)           ((int)find_first_bit((m).bits, MAX_NUMNODES))
#define next_node(n, m)         ((int)find_next_bit((m).bits, MAX_NUMNODES, (n) + 1))
#define for_each_node_mask(n, m) for ((n) = first_node(m); (n) < MAX_NUMNODES; (n) = next_node((n), (m)))
#define for_each_node_state(n, s) for ((n) = 0; (n) < 1; (n)++)
#define for_each_online_node(n)   for_each_node_state(n, N_ONLINE)
#define for_each_node(n)          for_each_node_state(n, N_POSSIBLE)
static inline int numa_node_id(void) { return 0; }
static inline int numa_mem_id(void) { return 0; }
static inline int cpu_to_node(int cpu) { (void)cpu; return 0; }
static inline int dev_to_node(void *dev) { (void)dev; return NUMA_NO_NODE; }
#define node_distance(a, b)  ((a) == (b) ? 10 : 20)
#define LOCAL_DISTANCE  10
#define REMOTE_DISTANCE 20
#define cpumask_of_node(n) cpu_online_mask
#define num_online_nodes() 1

#endif
