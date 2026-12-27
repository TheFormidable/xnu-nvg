/* SPDX-License-Identifier: GPL-3.0-only
 * Host test only (host/ctl): the part of IOSurface nvga_ctl uses. A CPU lock of a surface whose plane NVGA's device
 * cache owns runs the page-off decision of kext/nvga_cache_model.h against the real NVGA core (fake_mac.c). */
#ifndef NVGA_FAKE_IOSURFACE_H
#define NVGA_FAKE_IOSURFACE_H
#include <IOKit/IOKitLib.h>
typedef struct nvga_fake_cf *IOSurfaceRef;
typedef uint32_t IOSurfaceID;
#define kIOSurfaceLockReadOnly 1u
extern const CFStringRef kIOSurfaceWidth, kIOSurfaceHeight, kIOSurfaceBytesPerElement, kIOSurfaceBytesPerRow,
    kIOSurfacePixelFormat;
IOSurfaceRef IOSurfaceCreate(CFDictionaryRef props);
IOSurfaceID IOSurfaceGetID(IOSurfaceRef s);
size_t IOSurfaceGetAllocSize(IOSurfaceRef s);
size_t IOSurfaceGetBytesPerRow(IOSurfaceRef s);
void *IOSurfaceGetBaseAddress(IOSurfaceRef s);
IOReturn IOSurfaceLock(IOSurfaceRef s, uint32_t opts, uint32_t *seed);
IOReturn IOSurfaceUnlock(IOSurfaceRef s, uint32_t opts, uint32_t *seed);
#endif
