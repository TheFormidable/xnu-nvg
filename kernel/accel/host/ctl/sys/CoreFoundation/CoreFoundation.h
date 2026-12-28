/* SPDX-License-Identifier: GPL-3.0-only
 * Host test only (host/ctl): the part of CoreFoundation nvga_ctl uses, over the fake objects of fake_mac.c. */
#ifndef NVGA_FAKE_CF_H
#define NVGA_FAKE_CF_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
typedef const void *CFTypeRef;
typedef const struct nvga_fake_cf *CFStringRef, *CFNumberRef, *CFBooleanRef, *CFDictionaryRef, *CFAllocatorRef;
typedef struct nvga_fake_cf *CFMutableDictionaryRef;
typedef long CFIndex;
typedef unsigned long CFTypeID;
typedef uint32_t CFStringEncoding;
typedef int CFNumberType;
typedef struct { int unused; } CFDictionaryKeyCallBacks, CFDictionaryValueCallBacks;
#define kCFAllocatorDefault ((CFAllocatorRef) 0)
#define kCFStringEncodingUTF8 0x08000100u
#define kCFStringEncodingASCII 0x0600u
enum { kCFNumberSInt32Type = 3, kCFNumberSInt64Type = 4, kCFNumberLongLongType = 11 };
extern const CFDictionaryKeyCallBacks kCFTypeDictionaryKeyCallBacks;
extern const CFDictionaryValueCallBacks kCFTypeDictionaryValueCallBacks;
extern const CFBooleanRef kCFBooleanTrue, kCFBooleanFalse;
CFStringRef nvga_fake_cfstr(const char *s);   /* interned, never freed: CFSTR */
#define CFSTR(s) nvga_fake_cfstr(s)
CFStringRef CFStringCreateWithCString(CFAllocatorRef a, const char *s, CFStringEncoding e);
bool CFStringGetCString(CFStringRef s, char *buf, CFIndex len, CFStringEncoding e);
CFNumberRef CFNumberCreate(CFAllocatorRef a, CFNumberType t, const void *v);
bool CFNumberGetValue(CFNumberRef n, CFNumberType t, void *v);
bool CFBooleanGetValue(CFBooleanRef b);
CFMutableDictionaryRef CFDictionaryCreateMutable(CFAllocatorRef a, CFIndex cap, const CFDictionaryKeyCallBacks *k,
                                                 const CFDictionaryValueCallBacks *v);
CFDictionaryRef CFDictionaryCreate(CFAllocatorRef a, const void **keys, const void **values, CFIndex n,
                                   const CFDictionaryKeyCallBacks *k, const CFDictionaryValueCallBacks *v);
void CFDictionarySetValue(CFMutableDictionaryRef d, const void *k, const void *v);
const void *CFDictionaryGetValue(CFDictionaryRef d, const void *k);
CFIndex CFDictionaryGetCount(CFDictionaryRef d);
void CFDictionaryGetKeysAndValues(CFDictionaryRef d, const void **keys, const void **values);
CFTypeID CFGetTypeID(CFTypeRef o);
CFTypeID CFStringGetTypeID(void);
CFTypeID CFNumberGetTypeID(void);
CFTypeID CFBooleanGetTypeID(void);
CFTypeID CFDictionaryGetTypeID(void);
CFTypeRef CFRetain(CFTypeRef o);
void CFRelease(CFTypeRef o);
#endif
