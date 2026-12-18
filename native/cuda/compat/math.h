/* Placed ahead of the macOS SDK on CUDA compiles (clang -x cuda). clang's CUDA wrapper header defines the host
 * function `double __signbitd(double)` on Apple because NVIDIA's math_functions.hpp calls it; newer macOS SDKs
 * declare `int __signbitd(double)` in math.h and the two collide. The SDK's declaration gets another name here,
 * so the one the CUDA headers use is clang's. Nothing in the SDK's own inline code calls it. */
#define __signbitd __nvg_sdk_signbitd
#include_next <math.h>
#undef __signbitd
