/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef UKC_MATH64_H
#define UKC_MATH64_H

#include <ukc/types.h>

/*
 * Linux <linux/math64.h>: unsigned 64-bit dividend and divisor.
 *
 * XNU's x86_64 compiler emits the native 64-bit divide for this operation.
 * As with Linux div64_u64(), callers must provide a non-zero divisor. Keep
 * the operation in an inline helper so the unmodified NVIDIA UVM source sees
 * the same API without depending on a host libc or runtime helper.
 */
static inline u64 div64_u64(u64 dividend, u64 divisor)
{
    return dividend / divisor;
}

#endif /* UKC_MATH64_H */
