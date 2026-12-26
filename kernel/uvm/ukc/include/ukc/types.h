/* SPDX-License-Identifier: GPL-3.0-only */
/* ukc: basic types (linux/types.h, linux/stddef.h, linux/stdarg.h, linux/limits.h). LP64, x86_64. */
#ifndef UKC_TYPES_H
#define UKC_TYPES_H

typedef signed char        s8;
typedef unsigned char      u8;
typedef signed short       s16;
typedef unsigned short     u16;
typedef signed int         s32;
typedef unsigned int       u32;
typedef signed long long   s64;
typedef unsigned long long u64;
typedef s8  __s8;
typedef u8  __u8;
typedef s16 __s16;
typedef u16 __u16;
typedef s32 __s32;
typedef u32 __u32;
typedef s64 __s64;
typedef u64 __u64;
typedef u16 __le16;
typedef u32 __le32;
typedef u64 __le64;
typedef u16 __be16;
typedef u32 __be32;
typedef u64 __be64;

typedef s8  int8_t;
typedef u8  uint8_t;
typedef s16 int16_t;
typedef u16 uint16_t;
typedef s32 int32_t;
typedef u32 uint32_t;
typedef s64 int64_t;
typedef u64 uint64_t;
typedef u8  u_int8_t;
typedef u16 u_int16_t;
typedef u32 u_int32_t;
typedef u64 u_int64_t;

typedef unsigned long      size_t;
typedef long               ssize_t;
typedef long               ptrdiff_t;
typedef long               intptr_t;
typedef unsigned long      uintptr_t;
typedef long long          loff_t;
typedef long               off_t;
typedef unsigned long      pgoff_t;
typedef u64                phys_addr_t;
typedef u64                dma_addr_t;
typedef u64                resource_size_t;
typedef unsigned int       gfp_t;
typedef unsigned int       fmode_t;
typedef unsigned short     umode_t;
typedef int                pid_t;
typedef unsigned int       uid_t;
typedef unsigned int       gid_t;
typedef u32                dev_t;
typedef s64                ktime_t;
typedef s64                time64_t;
typedef long               __kernel_long_t;
typedef unsigned long      __kernel_ulong_t;
typedef unsigned long      uintmax_t;
typedef long               intmax_t;
typedef unsigned short     wchar_t;   /* -fshort-wchar, as NVIDIA's Kbuild */
typedef unsigned int       vm_fault_t;
typedef unsigned long      vm_flags_t;
typedef u64                sector_t;
typedef unsigned int       slab_flags_t;
typedef unsigned int       __poll_t;
typedef int                clockid_t;
typedef unsigned long      ulong;
typedef unsigned int       uint;
typedef unsigned short     ushort;
typedef unsigned char      uchar;

typedef _Bool bool;
enum { false = 0, true = 1 };

#define NULL ((void *)0)
#define offsetof(t, m) __builtin_offsetof(t, m)

typedef __builtin_va_list va_list;
#define va_start(ap, last) __builtin_va_start(ap, last)
#define va_arg(ap, type)   __builtin_va_arg(ap, type)
#define va_end(ap)         __builtin_va_end(ap)
#define va_copy(d, s)      __builtin_va_copy(d, s)

#define CHAR_BIT   8
#define SCHAR_MAX  127
#define SCHAR_MIN  (-128)
#define UCHAR_MAX  255
#define SHRT_MAX   ((short)(~0U >> 17))
#define SHRT_MIN   (-SHRT_MAX - 1)
#define USHRT_MAX  ((unsigned short)~0U)
#define INT_MAX    ((int)(~0U >> 1))
#define INT_MIN    (-INT_MAX - 1)
#define UINT_MAX   (~0U)
#define LONG_MAX   ((long)(~0UL >> 1))
#define LONG_MIN   (-LONG_MAX - 1)
#define ULONG_MAX  (~0UL)
#define LLONG_MAX  ((long long)(~0ULL >> 1))
#define LLONG_MIN  (-LLONG_MAX - 1)
#define ULLONG_MAX (~0ULL)
#define SIZE_MAX   (~(size_t)0)
#define SSIZE_MAX  LONG_MAX
#define U8_MAX     ((u8)~0U)
#define S8_MAX     ((s8)(U8_MAX >> 1))
#define S8_MIN     ((s8)(-S8_MAX - 1))
#define U16_MAX    ((u16)~0U)
#define S16_MAX    ((s16)(U16_MAX >> 1))
#define S16_MIN    ((s16)(-S16_MAX - 1))
#define U32_MAX    ((u32)~0U)
#define S32_MAX    ((s32)(U32_MAX >> 1))
#define S32_MIN    ((s32)(-S32_MAX - 1))
#define U64_MAX    ((u64)~0ULL)
#define S64_MAX    ((s64)(U64_MAX >> 1))
#define S64_MIN    ((s64)(-S64_MAX - 1))
#define INT8_MAX   S8_MAX
#define INT16_MAX  S16_MAX
#define INT32_MAX  S32_MAX
#define INT64_MAX  S64_MAX
#define UINT8_MAX  U8_MAX
#define UINT16_MAX U16_MAX
#define UINT32_MAX U32_MAX
#define UINT64_MAX U64_MAX
#define UINTPTR_MAX ULONG_MAX

#define BITS_PER_BYTE      8
#define BITS_PER_LONG      64
#define BITS_PER_LONG_LONG 64

typedef struct { int counter; } atomic_t;
typedef struct { s64 counter; } atomic64_t;
typedef atomic64_t atomic_long_t;

struct list_head { struct list_head *next, *prev; };
struct hlist_head { struct hlist_node *first; };
struct hlist_node { struct hlist_node *next, **pprev; };

struct callback_head { struct callback_head *next; void (*func)(struct callback_head *head); };
#define rcu_head callback_head

struct timespec64 { time64_t tv_sec; long tv_nsec; };

#endif
