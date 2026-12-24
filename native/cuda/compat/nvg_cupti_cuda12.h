/* CUPTI 13 with the CUDA 12.9 toolkit: include this in place of <cupti.h>.
 *
 * NVIDIA's CUPTI 12.9.79, the last release of the CUDA 12 line, does not name the GB207 chip (RTX 5050); CUPTI 13 does,
 * and tools/cuda-toolkit.sh fetches 13.0.85 with NVG_TOOLKIT_CUPTI=13. The headers of CUPTI 13 describe the CUDA 13
 * API, so they name five types that CUDA 12.9 does not declare. Each one appears only in the parameter records of
 * functions that CUDA 13 added (the atomic capabilities of a device, the runtime's log callbacks), which a CUDA 12.9
 * runtime never calls. They are declared here so that those headers compile; no record of them ever arrives.
 * With CUPTI 12.9.79, or with a CUDA 13 toolkit, this header adds nothing to <cupti.h>. */
#ifndef NVG_CUPTI_CUDA12_H
#define NVG_CUPTI_CUDA12_H
#include <cuda.h>
#include <cuda_runtime_api.h>
#include <cupti_version.h>
#if CUPTI_API_VERSION >= 130000 && CUDA_VERSION < 13000
typedef enum CUatomicOperation_enum { NVG_CU_ATOMIC_OPERATION_NOT_IN_CUDA_12 } CUatomicOperation;
enum cudaAtomicOperation { nvgCudaAtomicOperationNotInCuda12 };
typedef void (CUDART_CB *cudaLogsCallback_t)(void *data, CUlogLevel logLevel, char *message, size_t length);
typedef struct CUlogsCallbackEntry_st *cudaLogsCallbackHandle;
typedef unsigned int cudaLogIterator;
#endif
#include <cupti.h>
#endif
