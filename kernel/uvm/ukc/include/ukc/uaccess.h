/* SPDX-License-Identifier: GPL-3.0-only */
/* ukc: user memory access (linux/uaccess.h). The "user" address space is the XNU task of the thread making the
 * XnuNvgUVM call; copyin/copyout fault-check as Linux's do. Return value: bytes NOT copied (0 on success). */
#ifndef UKC_UACCESS_H
#define UKC_UACCESS_H

unsigned long _copy_from_user(void *to, const void __user *from, unsigned long n);
unsigned long _copy_to_user(void __user *to, const void *from, unsigned long n);
static inline unsigned long copy_from_user(void *to, const void __user *from, unsigned long n) { return _copy_from_user(to, from, n); }
static inline unsigned long copy_to_user(void __user *to, const void *from, unsigned long n) { return _copy_to_user(to, from, n); }
#define __copy_from_user copy_from_user
#define __copy_to_user   copy_to_user
bool ukc_access_ok(const void __user *addr, unsigned long size);
#define access_ok(addr, size) ukc_access_ok((const void __user *)(addr), (size))
#define get_user(x, ptr) ({ __typeof__(*(ptr)) __v; int __e = copy_from_user(&__v, (ptr), sizeof(__v)) ? -EFAULT : 0; \
                            (x) = __e ? (__typeof__(*(ptr)))0 : __v; __e; })
#define put_user(x, ptr) ({ __typeof__(*(ptr)) __v = (x); copy_to_user((ptr), &__v, sizeof(__v)) ? -EFAULT : 0; })
static inline unsigned long clear_user(void __user *to, unsigned long n)
{
    static const char z[256];
    while (n) { unsigned long c = n < sizeof(z) ? n : sizeof(z); if (copy_to_user(to, z, c)) return n; to = (char __user *)to + c; n -= c; }
    return 0;
}

#endif
