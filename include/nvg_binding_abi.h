/* SPDX-License-Identifier: GPL-3.0-only
 *
 * NVG Binding ABI v2: the resource layout every shader handed to NVIDIA's compiler is built against, whatever produced
 * it (air2nvvm today, the AIR -> SPIR-V oracle while it exists). nvg-core lays out descriptors with it, air2nvvm emits
 * against it and the GLVC contract names its version, so a mismatch is a pipeline-creation error, never a silent one.
 *
 * The binding numbers are the layout the proprietary route already runs on the RTX 5050 (informe consolidado §7, log
 * of run p25) and that air2nvvm targets (CONTRACT.md); this header only states them as one versioned contract.
 * Design: 2508c38b:docs/historico/diseno/02-modelo-ejecucion.md §3.
 *
 * Plain C11, no includes beyond stdint, usable from the plugin, the runtime and host tests. */
#ifndef NVG_BINDING_ABI_H
#define NVG_BINDING_ABI_H
#include <stdint.h>

#define NVG_BINDING_ABI_VERSION_MAJOR 2u
#define NVG_BINDING_ABI_VERSION_MINOR 0u
#define NVG_BINDING_ABI_VERSION ((NVG_BINDING_ABI_VERSION_MAJOR << 16) | NVG_BINDING_ABI_VERSION_MINOR)

/* Set 0: per pipeline, the Metal argument table. Each band is [first, first + count). */
#define NVG_SET_ARGS                 0u
#define NVG_BIND_BUFFER_FIRST        0u    /* [[buffer(n)]]                     -> binding n           */
#define NVG_BIND_BUFFER_COUNT        32u
#define NVG_BIND_TEXTURE_FIRST       32u   /* [[texture(n)]], sampled           -> binding 32 + n      */
#define NVG_BIND_TEXTURE_COUNT       128u
#define NVG_BIND_SAMPLER_FIRST       160u  /* [[sampler(n)]]                    -> binding 160 + n     */
#define NVG_BIND_SAMPLER_COUNT       32u
#define NVG_BIND_STORAGE_FIRST       480u  /* [[texture(n)]], read_write/write  -> binding 480 + n     */
#define NVG_BIND_STORAGE_COUNT       128u
#define NVG_BIND_ADDRESS_TABLE       640u  /* uniform block: u64 device address of each buffer slot     */
#define NVG_ADDRESS_TABLE_ENTRIES    31u
#define NVG_PUSH_CONSTANT_BYTES      48u

/* Set 2: one per device, created once and never moved. Indices are MTLResourceID values. */
#define NVG_SET_HEAP                 2u
#define NVG_HEAP_SAMPLED_IMAGES      131072u
#define NVG_HEAP_SAMPLERS            2048u
#define NVG_HEAP_STORAGE_IMAGES      131072u
#define NVG_HEAP_UNIFORM_TEXELS      131072u
#define NVG_HEAP_STORAGE_TEXELS      131072u
/* v2: no slot of the heap is reserved for typed dummies (the reference driver reserves 1-5); index 0 is "no resource". */
#define NVG_HEAP_NULL_INDEX          0u

static inline int nvg_binding_band_ok(uint32_t first, uint32_t count, uint32_t next_first)
{
    return first + count <= next_first;
}
#endif
