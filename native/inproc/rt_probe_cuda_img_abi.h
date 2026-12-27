/* SPDX-License-Identifier: GPL-3.0-only */
/* What phase i of rt_probe (rt_probe_cuda_img.h) takes from NVIDIA's cuda.h, written by hand under our names so that
 * the probe builds where that header is not: descriptors and constants of the CUDA driver API. Wherever the toolkit's
 * headers are, native/tests/test_cuda_img_layout.sh compares every size, offset and value with cuda.h. */
#ifndef NVG_RT_PROBE_CUDA_IMG_ABI_H
#define NVG_RT_PROBE_CUDA_IMG_ABI_H
#include <stddef.h>
enum {
    I_HANDLE_OPAQUE_FD = 1,                                   /* CU_EXTERNAL_MEMORY_HANDLE_TYPE_OPAQUE_FD */
    I_SEMAPHORE_OPAQUE_FD = 1,                                /* CU_EXTERNAL_SEMAPHORE_HANDLE_TYPE_OPAQUE_FD */
    I_MEMORY_DEDICATED = 1,                                   /* CUDA_EXTERNAL_MEMORY_DEDICATED */
    I_FORMAT_UINT8 = 0x01, I_FORMAT_FLOAT = 0x20,             /* CU_AD_FORMAT_UNSIGNED_INT8, CU_AD_FORMAT_FLOAT */
    I_ARRAY_COLOR_ATTACHMENT = 0x20,                          /* CUDA_ARRAY3D_COLOR_ATTACHMENT */
    I_RESOURCE_ARRAY = 0,                                     /* CU_RESOURCE_TYPE_ARRAY */
    I_ADDRESS_CLAMP = 1,                                      /* CU_TR_ADDRESS_MODE_CLAMP */
    I_FILTER_POINT = 0, I_FILTER_LINEAR = 1,                  /* CU_TR_FILTER_MODE_POINT, CU_TR_FILTER_MODE_LINEAR */
    I_READ_AS_INTEGER = 0x01,                                 /* CU_TRSF_READ_AS_INTEGER */
    I_MEMORY_DEVICE = 2, I_MEMORY_ARRAY = 3,                  /* CU_MEMORYTYPE_DEVICE, CU_MEMORYTYPE_ARRAY */
    I_CAPTURE_GLOBAL = 0,                                     /* CU_STREAM_CAPTURE_MODE_GLOBAL */
    I_CAPTURE_NONE = 0, I_CAPTURE_ACTIVE = 1,                 /* CU_STREAM_CAPTURE_STATUS_NONE, CU_STREAM_CAPTURE_STATUS_ACTIVE */
    I_CIG_NV_BLOB = 2,                                        /* CIG_DATA_TYPE_NV_BLOB */
    I_ATTRIBUTE_VULKAN_CIG = 138,                             /* CU_DEVICE_ATTRIBUTE_VULKAN_CIG_SUPPORTED */
    I_LIMIT_CIG_ENABLED = 8,                                  /* CU_LIMIT_CIG_ENABLED */
    I_NOT_SUPPORTED = 801                                     /* CUDA_ERROR_NOT_SUPPORTED */
};
/* CUDA_EXTERNAL_MEMORY_HANDLE_DESC */
struct i_memdesc { int type; int pad; union { int fd; struct { void *h; const void *n; } win32; const void *sci; } handle; unsigned long long size; unsigned flags; unsigned reserved[16]; };
/* CUDA_ARRAY_DESCRIPTOR, CUDA_ARRAY3D_DESCRIPTOR, CUDA_EXTERNAL_MEMORY_MIPMAPPED_ARRAY_DESC */
struct i_arraydesc { size_t width, height; int format; unsigned channels; };
struct i_array3d { size_t width, height, depth; int format; unsigned channels, flags; };
struct i_mipdesc { unsigned long long offset; struct i_array3d array; unsigned levels; unsigned reserved[16]; };
/* CUDA_RESOURCE_DESC, CUDA_TEXTURE_DESC */
struct i_resdesc { int type; union { struct { void *array; } array; int reserved[32]; } res; unsigned flags; };
struct i_texdesc { int address[3]; int filter; unsigned flags, anisotropy; int mipfilter; float bias, minclamp, maxclamp, border[4]; int reserved[12]; };
/* CUDA_MEMCPY2D */
struct i_copy2d { size_t src_x, src_y; int src_type; const void *src_host; unsigned long long src_dev; void *src_array; size_t src_pitch;
                  size_t dst_x, dst_y; int dst_type; void *dst_host; unsigned long long dst_dev; void *dst_array; size_t dst_pitch;
                  size_t width_bytes, height; };
/* CUDA_EXTERNAL_SEMAPHORE_HANDLE_DESC; CUDA_EXTERNAL_SEMAPHORE_SIGNAL_PARAMS and CUDA_EXTERNAL_SEMAPHORE_WAIT_PARAMS, whose
 * 72 bytes of parameters stay zero for a semaphore that came as an opaque fd */
struct i_semdesc { int type; int pad; union { int fd; struct { void *h; const void *n; } win32; const void *sci; } handle; unsigned flags; unsigned reserved[16]; };
struct i_semparams { unsigned long long params[9]; unsigned flags; unsigned reserved[16]; };
/* CUctxCigParam, CUctxCreateParams */
struct i_cig { int type; void *data; };
struct i_ctxparams { void *affinity; int affinities; struct i_cig *cig; };
#endif
