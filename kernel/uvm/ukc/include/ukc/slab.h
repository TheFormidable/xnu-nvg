/* SPDX-License-Identifier: GPL-3.0-only */
/* ukc: kernel heap (linux/slab.h, kmalloc, kmem_cache, kvmalloc). src/ukc_slab.c.
 * Blocking requests (gfp allows direct reclaim) come from nvxnu_kpi_alloc. Non-blocking ones (GFP_ATOMIC/NOWAIT)
 * made in atomic context come from a reserve ukc refills in thread context; when it is empty they fail with NULL,
 * which nvidia-uvm handles, as a GFP_ATOMIC allocation can fail on Linux. */
#ifndef UKC_SLAB_H
#define UKC_SLAB_H

#define ARCH_KMALLOC_MINALIGN 16
#define KMALLOC_MAX_SIZE      (1UL << 22)
#define ZERO_SIZE_PTR         ((void *)16)
#define ZERO_OR_NULL_PTR(x)   ((unsigned long)(x) <= (unsigned long)ZERO_SIZE_PTR)

void *ukc_kmalloc(size_t size, gfp_t flags);
void  ukc_kfree(const void *p);
void *ukc_krealloc(const void *p, size_t size, gfp_t flags);
size_t ukc_ksize(const void *p);
#define kmalloc(s, f)            ukc_kmalloc((s), (f))
#define kzalloc(s, f)            ukc_kmalloc((s), (f) | __GFP_ZERO)
#define kmalloc_node(s, f, n)    ukc_kmalloc((s), (f))
#define kzalloc_node(s, f, n)    ukc_kmalloc((s), (f) | __GFP_ZERO)
#define kfree(p)                 ukc_kfree(p)
#define kfree_sensitive(p)       ukc_kfree(p)
#define krealloc(p, s, f)        ukc_krealloc((p), (s), (f))
#define ksize(p)                 ukc_ksize(p)
static inline void *kmalloc_array(size_t n, size_t size, gfp_t f)
{ size_t b; if (check_mul_overflow(n, size, &b)) return NULL; return ukc_kmalloc(b, f); }
static inline void *kcalloc(size_t n, size_t size, gfp_t f) { return kmalloc_array(n, size, f | __GFP_ZERO); }
#define kcalloc_node(n, s, f, node) kcalloc((n), (s), (f))
static inline void *kmemdup(const void *src, size_t len, gfp_t f) { void *p = ukc_kmalloc(len, f); if (p) memcpy(p, src, len); return p; }
static inline char *kstrdup(const char *s, gfp_t f) { return s ? (char *)kmemdup(s, strlen(s) + 1, f) : NULL; }
#define kvmalloc(s, f)           ukc_kmalloc((s), (f))
#define kvzalloc(s, f)           ukc_kmalloc((s), (f) | __GFP_ZERO)
#define kvmalloc_array(n, s, f)  kmalloc_array((n), (s), (f))
#define kvcalloc(n, s, f)        kcalloc((n), (s), (f))
#define kvfree(p)                ukc_kfree(p)

#define SLAB_HWCACHE_ALIGN  0x00002000U
#define SLAB_PANIC          0x00040000U
#define SLAB_ACCOUNT        0x04000000U
#define SLAB_RECLAIM_ACCOUNT 0x00020000U
#define SLAB_TYPESAFE_BY_RCU 0x00080000U
struct kmem_cache;
struct kmem_cache *kmem_cache_create(const char *name, unsigned int size, unsigned int align, slab_flags_t flags,
                                     void (*ctor)(void *));
struct kmem_cache *kmem_cache_create_usercopy(const char *name, unsigned int size, unsigned int align,
                                              slab_flags_t flags, unsigned int useroffset, unsigned int usersize,
                                              void (*ctor)(void *));
void kmem_cache_destroy(struct kmem_cache *c);
void *kmem_cache_alloc(struct kmem_cache *c, gfp_t flags);
void kmem_cache_free(struct kmem_cache *c, void *p);
unsigned int kmem_cache_size(struct kmem_cache *c);
static inline void *kmem_cache_zalloc(struct kmem_cache *c, gfp_t f) { return kmem_cache_alloc(c, f | __GFP_ZERO); }
#define kmem_cache_alloc_node(c, f, n) kmem_cache_alloc((c), (f))
#define KMEM_CACHE(s, f) kmem_cache_create(#s, sizeof(struct s), __alignof__(struct s), (f), NULL)

/* ukc's own lifecycle: ukc_init before nvidia-uvm runs, ukc_exit after (src/ukc_init.c) */
int  ukc_init(void);
void ukc_exit(void);

#endif
