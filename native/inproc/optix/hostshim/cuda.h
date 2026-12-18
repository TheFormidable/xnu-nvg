/* Stand-in for the CUDA toolkit's cuda.h: only the three types the OptiX host headers name (no toolkit on the Mac). */
#pragma once
typedef struct CUctx_st *CUcontext;
typedef struct CUstream_st *CUstream;
typedef unsigned long long CUdeviceptr;
