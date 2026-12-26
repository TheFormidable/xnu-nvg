/* SPDX-License-Identifier: GPL-3.0-only */
/* native/inproc/rt_probe_cuda_img_abi.h against NVIDIA's cuda.h, at compile time: phase i of rt_probe fills CUDA's
 * descriptors through structures written by hand, and a size, an offset or a constant that is not NVIDIA's would send
 * the driver something else on the card. A difference does not compile; nothing here is linked or run
 * (native/tests/test_cuda_img_layout.sh). */
#include <stddef.h>
#include <cuda.h>
#include "rt_probe_cuda_img_abi.h"
#define SIZE(ours, theirs) _Static_assert(sizeof(struct ours) == sizeof(theirs), #ours " is not the size of " #theirs)
#define FIELD(ours, field, theirs, their_field) \
    _Static_assert(offsetof(struct ours, field) == offsetof(theirs, their_field), #ours "." #field " is not where " #theirs "." #their_field " is"); \
    _Static_assert(sizeof(((struct ours *)0)->field) == sizeof(((theirs *)0)->their_field), #ours "." #field " is not the size of " #theirs "." #their_field)
#define VALUE(ours, theirs) _Static_assert((long long)(ours) == (long long)(theirs), #ours " is not " #theirs)

SIZE(i_memdesc, CUDA_EXTERNAL_MEMORY_HANDLE_DESC);
FIELD(i_memdesc, type, CUDA_EXTERNAL_MEMORY_HANDLE_DESC, type); FIELD(i_memdesc, handle.fd, CUDA_EXTERNAL_MEMORY_HANDLE_DESC, handle.fd);
FIELD(i_memdesc, size, CUDA_EXTERNAL_MEMORY_HANDLE_DESC, size); FIELD(i_memdesc, flags, CUDA_EXTERNAL_MEMORY_HANDLE_DESC, flags);

SIZE(i_arraydesc, CUDA_ARRAY_DESCRIPTOR);
FIELD(i_arraydesc, width, CUDA_ARRAY_DESCRIPTOR, Width); FIELD(i_arraydesc, height, CUDA_ARRAY_DESCRIPTOR, Height);
FIELD(i_arraydesc, format, CUDA_ARRAY_DESCRIPTOR, Format); FIELD(i_arraydesc, channels, CUDA_ARRAY_DESCRIPTOR, NumChannels);

SIZE(i_array3d, CUDA_ARRAY3D_DESCRIPTOR);
FIELD(i_array3d, width, CUDA_ARRAY3D_DESCRIPTOR, Width); FIELD(i_array3d, height, CUDA_ARRAY3D_DESCRIPTOR, Height); FIELD(i_array3d, depth, CUDA_ARRAY3D_DESCRIPTOR, Depth);
FIELD(i_array3d, format, CUDA_ARRAY3D_DESCRIPTOR, Format); FIELD(i_array3d, channels, CUDA_ARRAY3D_DESCRIPTOR, NumChannels); FIELD(i_array3d, flags, CUDA_ARRAY3D_DESCRIPTOR, Flags);

SIZE(i_mipdesc, CUDA_EXTERNAL_MEMORY_MIPMAPPED_ARRAY_DESC);
FIELD(i_mipdesc, offset, CUDA_EXTERNAL_MEMORY_MIPMAPPED_ARRAY_DESC, offset); FIELD(i_mipdesc, array, CUDA_EXTERNAL_MEMORY_MIPMAPPED_ARRAY_DESC, arrayDesc);
FIELD(i_mipdesc, levels, CUDA_EXTERNAL_MEMORY_MIPMAPPED_ARRAY_DESC, numLevels);

SIZE(i_resdesc, CUDA_RESOURCE_DESC);
FIELD(i_resdesc, type, CUDA_RESOURCE_DESC, resType); FIELD(i_resdesc, res.array.array, CUDA_RESOURCE_DESC, res.array.hArray); FIELD(i_resdesc, flags, CUDA_RESOURCE_DESC, flags);

SIZE(i_texdesc, CUDA_TEXTURE_DESC);
FIELD(i_texdesc, address, CUDA_TEXTURE_DESC, addressMode); FIELD(i_texdesc, filter, CUDA_TEXTURE_DESC, filterMode); FIELD(i_texdesc, flags, CUDA_TEXTURE_DESC, flags);
FIELD(i_texdesc, anisotropy, CUDA_TEXTURE_DESC, maxAnisotropy); FIELD(i_texdesc, mipfilter, CUDA_TEXTURE_DESC, mipmapFilterMode); FIELD(i_texdesc, bias, CUDA_TEXTURE_DESC, mipmapLevelBias);
FIELD(i_texdesc, minclamp, CUDA_TEXTURE_DESC, minMipmapLevelClamp); FIELD(i_texdesc, maxclamp, CUDA_TEXTURE_DESC, maxMipmapLevelClamp); FIELD(i_texdesc, border, CUDA_TEXTURE_DESC, borderColor);

SIZE(i_copy2d, CUDA_MEMCPY2D);
FIELD(i_copy2d, src_x, CUDA_MEMCPY2D, srcXInBytes); FIELD(i_copy2d, src_y, CUDA_MEMCPY2D, srcY); FIELD(i_copy2d, src_type, CUDA_MEMCPY2D, srcMemoryType);
FIELD(i_copy2d, src_host, CUDA_MEMCPY2D, srcHost); FIELD(i_copy2d, src_dev, CUDA_MEMCPY2D, srcDevice); FIELD(i_copy2d, src_array, CUDA_MEMCPY2D, srcArray);
FIELD(i_copy2d, src_pitch, CUDA_MEMCPY2D, srcPitch);
FIELD(i_copy2d, dst_x, CUDA_MEMCPY2D, dstXInBytes); FIELD(i_copy2d, dst_y, CUDA_MEMCPY2D, dstY); FIELD(i_copy2d, dst_type, CUDA_MEMCPY2D, dstMemoryType);
FIELD(i_copy2d, dst_host, CUDA_MEMCPY2D, dstHost); FIELD(i_copy2d, dst_dev, CUDA_MEMCPY2D, dstDevice); FIELD(i_copy2d, dst_array, CUDA_MEMCPY2D, dstArray);
FIELD(i_copy2d, dst_pitch, CUDA_MEMCPY2D, dstPitch); FIELD(i_copy2d, width_bytes, CUDA_MEMCPY2D, WidthInBytes); FIELD(i_copy2d, height, CUDA_MEMCPY2D, Height);

SIZE(i_semdesc, CUDA_EXTERNAL_SEMAPHORE_HANDLE_DESC);
FIELD(i_semdesc, type, CUDA_EXTERNAL_SEMAPHORE_HANDLE_DESC, type); FIELD(i_semdesc, handle.fd, CUDA_EXTERNAL_SEMAPHORE_HANDLE_DESC, handle.fd);
FIELD(i_semdesc, flags, CUDA_EXTERNAL_SEMAPHORE_HANDLE_DESC, flags);
SIZE(i_semparams, CUDA_EXTERNAL_SEMAPHORE_SIGNAL_PARAMS); SIZE(i_semparams, CUDA_EXTERNAL_SEMAPHORE_WAIT_PARAMS);
FIELD(i_semparams, params, CUDA_EXTERNAL_SEMAPHORE_SIGNAL_PARAMS, params); FIELD(i_semparams, flags, CUDA_EXTERNAL_SEMAPHORE_SIGNAL_PARAMS, flags);
FIELD(i_semparams, params, CUDA_EXTERNAL_SEMAPHORE_WAIT_PARAMS, params); FIELD(i_semparams, flags, CUDA_EXTERNAL_SEMAPHORE_WAIT_PARAMS, flags);

SIZE(i_cig, CUctxCigParam);
FIELD(i_cig, type, CUctxCigParam, sharedDataType); FIELD(i_cig, data, CUctxCigParam, sharedData);
SIZE(i_ctxparams, CUctxCreateParams);
FIELD(i_ctxparams, affinity, CUctxCreateParams, execAffinityParams); FIELD(i_ctxparams, affinities, CUctxCreateParams, numExecAffinityParams);
FIELD(i_ctxparams, cig, CUctxCreateParams, cigParams);

VALUE(I_HANDLE_OPAQUE_FD, CU_EXTERNAL_MEMORY_HANDLE_TYPE_OPAQUE_FD); VALUE(I_MEMORY_DEDICATED, CUDA_EXTERNAL_MEMORY_DEDICATED);
VALUE(I_SEMAPHORE_OPAQUE_FD, CU_EXTERNAL_SEMAPHORE_HANDLE_TYPE_OPAQUE_FD);
VALUE(I_FORMAT_UINT8, CU_AD_FORMAT_UNSIGNED_INT8); VALUE(I_FORMAT_FLOAT, CU_AD_FORMAT_FLOAT); VALUE(I_ARRAY_COLOR_ATTACHMENT, CUDA_ARRAY3D_COLOR_ATTACHMENT);
VALUE(I_RESOURCE_ARRAY, CU_RESOURCE_TYPE_ARRAY); VALUE(I_ADDRESS_CLAMP, CU_TR_ADDRESS_MODE_CLAMP); VALUE(I_FILTER_POINT, CU_TR_FILTER_MODE_POINT);
VALUE(I_FILTER_LINEAR, CU_TR_FILTER_MODE_LINEAR); VALUE(I_READ_AS_INTEGER, CU_TRSF_READ_AS_INTEGER); VALUE(I_MEMORY_DEVICE, CU_MEMORYTYPE_DEVICE);
VALUE(I_MEMORY_ARRAY, CU_MEMORYTYPE_ARRAY); VALUE(I_CAPTURE_GLOBAL, CU_STREAM_CAPTURE_MODE_GLOBAL); VALUE(I_CAPTURE_NONE, CU_STREAM_CAPTURE_STATUS_NONE);
VALUE(I_CAPTURE_ACTIVE, CU_STREAM_CAPTURE_STATUS_ACTIVE); VALUE(I_CIG_NV_BLOB, CIG_DATA_TYPE_NV_BLOB); VALUE(I_ATTRIBUTE_VULKAN_CIG, CU_DEVICE_ATTRIBUTE_VULKAN_CIG_SUPPORTED);
VALUE(I_LIMIT_CIG_ENABLED, CU_LIMIT_CIG_ENABLED); VALUE(I_NOT_SUPPORTED, CUDA_ERROR_NOT_SUPPORTED);

/* every call the phase makes, with the types it passes by hand: they are the ones of NVIDIA's own declarations */
void nvg_cuda_img_layout_calls(void);
void nvg_cuda_img_layout_calls(void)
{
#define CALL(name, ...) do { CUresult (*f_)(__VA_ARGS__) = name; (void)f_; } while (0)
    CALL(cuInit, unsigned int);
    CALL(cuDeviceGet, CUdevice *, int);
    CALL(cuDeviceGetCount, int *);
    CALL(cuDeviceGetName, char *, int, CUdevice);
    CALL(cuDeviceGetUuid_v2, CUuuid *, CUdevice);
    CALL(cuDeviceGetAttribute, int *, CUdevice_attribute, CUdevice);
    CALL(cuGetErrorName, CUresult, const char **);
    CALL(cuGetErrorString, CUresult, const char **);
    CALL(cuDevicePrimaryCtxRetain, CUcontext *, CUdevice);
    CALL(cuDevicePrimaryCtxRelease_v2, CUdevice);
    CALL(cuCtxSetCurrent, CUcontext);
    CALL(cuCtxGetCurrent, CUcontext *);
    CALL(cuCtxPushCurrent_v2, CUcontext);
    CALL(cuCtxPopCurrent_v2, CUcontext *);
    CALL(cuCtxCreate_v4, CUcontext *, CUctxCreateParams *, unsigned int, CUdevice);
    CALL(cuCtxDestroy_v2, CUcontext);
    CALL(cuCtxGetLimit, size_t *, CUlimit);
    CALL(cuCtxSynchronize, void);
    CALL(cuModuleLoadData, CUmodule *, const void *);
    CALL(cuModuleGetFunction, CUfunction *, CUmodule, const char *);
    CALL(cuModuleUnload, CUmodule);
    CALL(cuMemAlloc_v2, CUdeviceptr *, size_t);
    CALL(cuMemFree_v2, CUdeviceptr);
    CALL(cuMemsetD32_v2, CUdeviceptr, unsigned int, size_t);
    CALL(cuMemcpyDtoH_v2, void *, CUdeviceptr, size_t);
    CALL(cuMemcpyDtoHAsync_v2, void *, CUdeviceptr, size_t, CUstream);
    CALL(cuMemcpyHtoD_v2, CUdeviceptr, const void *, size_t);
    CALL(cuLaunchKernel, CUfunction, unsigned int, unsigned int, unsigned int, unsigned int, unsigned int, unsigned int, unsigned int, CUstream, void **, void **);
    CALL(cuStreamCreate, CUstream *, unsigned int);
    CALL(cuStreamDestroy_v2, CUstream);
    CALL(cuStreamSynchronize, CUstream);
    CALL(cuEventCreate, CUevent *, unsigned int);
    CALL(cuEventRecord, CUevent, CUstream);
    CALL(cuEventSynchronize, CUevent);
    CALL(cuEventDestroy_v2, CUevent);
    CALL(cuGraphInstantiateWithFlags, CUgraphExec *, CUgraph, unsigned long long);
    CALL(cuGraphLaunch, CUgraphExec, CUstream);
    CALL(cuGraphExecDestroy, CUgraphExec);
    CALL(cuGraphDestroy, CUgraph);
    CALL(cuImportExternalMemory, CUexternalMemory *, const CUDA_EXTERNAL_MEMORY_HANDLE_DESC *);
    CALL(cuDestroyExternalMemory, CUexternalMemory);
    CALL(cuImportExternalSemaphore, CUexternalSemaphore *, const CUDA_EXTERNAL_SEMAPHORE_HANDLE_DESC *);
    CALL(cuSignalExternalSemaphoresAsync, const CUexternalSemaphore *, const CUDA_EXTERNAL_SEMAPHORE_SIGNAL_PARAMS *, unsigned int, CUstream);
    CALL(cuWaitExternalSemaphoresAsync, const CUexternalSemaphore *, const CUDA_EXTERNAL_SEMAPHORE_WAIT_PARAMS *, unsigned int, CUstream);
    CALL(cuDestroyExternalSemaphore, CUexternalSemaphore);
    CALL(cuEventElapsedTime_v2, float *, CUevent, CUevent);
    CALL(cuStreamBeginCapture_v2, CUstream, CUstreamCaptureMode);
    CALL(cuStreamIsCapturing, CUstream, CUstreamCaptureStatus *);
    CALL(cuStreamEndCapture, CUstream, CUgraph *);
    CALL(cuArrayCreate_v2, CUarray *, const CUDA_ARRAY_DESCRIPTOR *);
    CALL(cuArrayDestroy, CUarray);
    CALL(cuMemcpy2DAsync_v2, const CUDA_MEMCPY2D *, CUstream);
    CALL(cuTexObjectCreate, CUtexObject *, const CUDA_RESOURCE_DESC *, const CUDA_TEXTURE_DESC *, const CUDA_RESOURCE_VIEW_DESC *);
    CALL(cuTexObjectDestroy, CUtexObject);
    CALL(cuSurfObjectCreate, CUsurfObject *, const CUDA_RESOURCE_DESC *);
    CALL(cuSurfObjectDestroy, CUsurfObject);
    CALL(cuExternalMemoryGetMappedMipmappedArray, CUmipmappedArray *, CUexternalMemory, const CUDA_EXTERNAL_MEMORY_MIPMAPPED_ARRAY_DESC *);
    CALL(cuMipmappedArrayGetLevel, CUarray *, CUmipmappedArray, unsigned int);
    CALL(cuMipmappedArrayDestroy, CUmipmappedArray);
#undef CALL
}
_Static_assert(sizeof(CUtexObject) == 8 && sizeof(CUsurfObject) == 8 && sizeof(CUdeviceptr) == 8 && sizeof(CUdevice) == sizeof(int) && sizeof(CUresult) == sizeof(int) &&
               sizeof(CUuuid) == 16 && sizeof(CUdevice_attribute) == sizeof(int) && sizeof(CUlimit) == sizeof(int),
               "the scalar types the phase passes");
