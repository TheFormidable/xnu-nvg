#ifndef NVG_RM_VERSION_H
#define NVG_RM_VERSION_H
#include <stdint.h>
#include <stddef.h>
/* NVIDIA OGKM 620.70.06 and 620.85.02: nv-ioctl.h and nv-ioctl-numbers.h
 * have identical upstream blobs for this ABI. Linux _IOWR('F',210,72), not Darwin ioctl encoding. */
#define NVG_ESC_CHECK_VERSION 210u
#define NVG_IOCTL_CHECK_VERSION UINT64_C(0xc04846d2)
#define NVG_VERSION_STRICT 0u
#define NVG_VERSION_RELAXED 49u /* deliberately not accepted by this profile */
#define NVG_VERSION_QUERY 50u
struct nvg_rm_version {uint32_t cmd,reply;char version[64];};
_Static_assert(sizeof(struct nvg_rm_version)==72&&offsetof(struct nvg_rm_version,version)==8,"Linux RM version ABI");
typedef int (*nvg_version_query_fn)(void *,uintptr_t,struct nvg_rm_version *);
#endif
