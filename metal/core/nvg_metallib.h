/* SPDX-License-Identifier: GPL-3.0-only */
/* nvg-core: read a Metal library container (.metallib, or the bytes of -[MTLLibrary libraryDataContents]) without
 * Apple's frameworks: its functions, their kind and the AIR module of each, which NVGMetal hands to air2nvvm in
 * process (metal/shader/nvg_shader.h).
 *
 * Layout read (measured on macOS 26.7.3 25G342 system libraries, 2026-12-04):
 *  - an optional universal wrapper (0xCAFEBABE, big endian fat_arch entries): the AIR slice is cputype 0x01000017
 *    (CPU_TYPE_AIR64); the other slices are Mach-O binaries for Apple GPUs and are ignored;
 *  - "MTLB", then at offset 24 four (offset, size) u64 pairs: function list, public metadata, private metadata,
 *    bitcode; the function list size leaves out the u32 count that starts the list;
 *  - function list: u32 count, then per function a u32 entry size followed by tags (4 chars, u16 size, data) up to
 *    "ENDT": NAME (C string), TYPE (u8), HASH (32 B), OFFT (3 x u64; the third is the module's offset in the bitcode
 *    section), MDSZ (u64 module size), and others that are skipped;
 *  - each module is a wrapped bitcode file (0x0B17C0DE).
 * Every offset is checked against the buffer: a malformed container is refused with a reason, never guessed.
 *
 * Pure C11, tested on Linux (metal/core/test_metallib.c). */
#ifndef NVG_METALLIB_H
#define NVG_METALLIB_H
#include <stddef.h>
#include <stdint.h>

/* TYPE values of the container (not MTLFunctionType) */
enum nvg_mtlb_kind { NVG_MTLB_VERTEX = 0, NVG_MTLB_FRAGMENT = 1, NVG_MTLB_KERNEL = 2, NVG_MTLB_UNQUALIFIED = 3,
                     NVG_MTLB_VISIBLE = 4, NVG_MTLB_EXTERN = 5, NVG_MTLB_INTERSECTION = 6, NVG_MTLB_MESH = 7,
                     NVG_MTLB_OBJECT = 8 };

struct nvg_mtlb_function {
    const char *name;            /* points into the buffer (NUL-terminated inside its tag) */
    uint32_t kind;               /* enum nvg_mtlb_kind, or the raw value when unknown */
    uint8_t hash[32];
    const uint8_t *air;          /* wrapped bitcode of the function's module, inside the buffer */
    size_t air_size;
};
struct nvg_mtlb {
    const uint8_t *base;         /* the MTLB slice */
    size_t size;
    uint32_t count;
    struct nvg_mtlb_function *fn;  /* count entries; owned (free with nvg_mtlb_free) */
};
/* 0 on success; otherwise -1 and *why says what is wrong. The buffer must outlive the result. */
int nvg_mtlb_parse(const void *data, size_t size, struct nvg_mtlb *out, const char **why);
void nvg_mtlb_free(struct nvg_mtlb *m);
const struct nvg_mtlb_function *nvg_mtlb_find(const struct nvg_mtlb *m, const char *name);
/* MTLFunctionType for a container kind: vertex 1, fragment 2, kernel 3, visible 5, intersection 6, mesh 7, object 8;
 * 0 for kinds that are not callable entry points (unqualified, extern). */
uint32_t nvg_mtlb_function_type(uint32_t kind);

#endif
