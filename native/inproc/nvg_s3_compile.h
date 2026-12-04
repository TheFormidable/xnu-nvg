/* SPDX-License-Identifier: Apache-2.0
 *
 * S3's compile step: a GLVC (air2nvvm --glvc, with the pipeline's state keys from metal/core nvg_glvc_state) to the
 * NVuc NVIDIA's own compiler makes of it, called directly in NVGMetal's process: GLVDeserializeGLVC +
 * GLVCompileNVVMIRToUCode of the unmodified 620.70.06 libraries (libnvidia-glvkspirv, libnvidia-gpucomp), the
 * same calls the interposer made inside the ICD (S2) and the CPU harness makes (research/nvvm_graphics/harness/
 * probe_stages.c), with no SPIR-V, no hook and no driver GLVC. The NVuc goes into nvg_s3_blob_build(_graphics).
 *
 * The two entry points come from the caller: on the Mac from the in-process runtime's vendor images, on Linux
 * (test_s3_compile.c) from dlopen of the same libraries. Nothing here reads or patches the libraries' code.
 *
 * Request words (probe_stages.c, pb6: the CPU compile is byte-identical to the Mac's): req+0 the allocator table
 * (alloc, free), req+0x200 the SPIR-V compiler interface (nvGetCompilerInterface 'GLSPIRVC' v1.1), req+0x208 the
 * mode (3: SOLID complete, what air2nvvm writes). GLVDeserializeGLVC({glvc, len}, interface, {req, creq}) fills
 * req and creq from the GLVC; GLVCompileNVVMIRToUCode(req, creq, res) leaves the NVuc at *(res+0), its size at
 * NVuc+0x18. Each compile is wrapped as the ICD wraps its own (pb35's trace of every GLV* call):
 * GLVCreateGLVCompilerInstance(req) first and GLVDestroyGLVCompilerInstance(req) last, on the same request; the NVuc
 * is copied out before the destroy, and the request blocks and the GLVC copy are freed after it. */
#ifndef NVG_S3_COMPILE_H
#define NVG_S3_COMPILE_H
#include <stddef.h>
#include <stdint.h>

typedef void *(*nvg_s3_lookup_fn)(const char *name);                                  /* glvkspirv __nvvm_p9Q27wN5qg */
typedef int (*nvg_s3_getif_fn)(uint64_t id, const uint64_t *version, void **iface);   /* gpucomp nvGetCompilerInterface */

struct nvg_s3_compiler;

/* NULL when an entry point is missing or the interface is refused */
struct nvg_s3_compiler *nvg_s3_compiler_create(nvg_s3_lookup_fn lookup, nvg_s3_getif_fn getif);
void nvg_s3_compiler_destroy(struct nvg_s3_compiler *c);

enum { NVG_S3_COMPILE_OK = 0, NVG_S3_COMPILE_BAD_GLVC = 1, NVG_S3_COMPILE_DESERIALIZE = 2, NVG_S3_COMPILE_FAILED = 3,
       NVG_S3_COMPILE_NO_NVUC = 4, NVG_S3_COMPILE_NO_MEMORY = 5 };

/* The NVuc of glvc, copied into *nvuc (malloc'd, the caller frees it) with its size in *nvuc_len, normalized
 * (nvg_s3_nvuc_normalize: section pointers as offsets, so equal compiles give equal bytes in any process). Serialized: the
 * compiler's thread safety outside the ICD's own locking has not been measured. */
int nvg_s3_compile(struct nvg_s3_compiler *c, const uint8_t *glvc, size_t len, uint8_t **nvuc, size_t *nvuc_len);

#endif
