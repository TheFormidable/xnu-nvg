/* SPDX-License-Identifier: GPL-3.0-only
 *
 * NVGGL: the EGL vendor ABI that libEGL_nvidia.so's __egl_Main speaks (libglvnd's libeglabi.h, ABI 0.2), declared
 * here from its published layout so that this tree needs no EGL or glvnd headers. NVGGL plays the part of libEGL
 * (glvnd) for exactly one vendor: NVIDIA's, from the process's ELF runtime. Layout only; nothing is copied. */
#ifndef NVG_EGLABI_H
#define NVG_EGLABI_H
#include <stdint.h>

typedef void *EGLDisplay, *EGLContext, *EGLSurface, *EGLConfig, *EGLDeviceEXT;
typedef unsigned int EGLBoolean, EGLenum;
typedef int32_t EGLint;
typedef intptr_t EGLAttrib;
typedef void (*nvg_egl_fn)(void);

#define NVG_EGL_VENDOR_ABI_VERSION ((0u << 16) | 2u)
typedef struct nvg_egl_vendor nvg_egl_vendor;      /* glvnd's __EGLvendorInfo: opaque to the vendor */

typedef struct nvg_egl_api_exports {               /* __EGLapiExports: what the "libEGL" offers the vendor */
    void (*threadInit)(void);
    EGLenum (*getCurrentApi)(void);
    nvg_egl_vendor *(*getCurrentVendor)(void);
    EGLContext (*getCurrentContext)(void);
    EGLDisplay (*getCurrentDisplay)(void);
    EGLSurface (*getCurrentSurface)(EGLint readDraw);
    nvg_egl_fn (*fetchDispatchEntry)(nvg_egl_vendor *vendor, int index);
    void (*setEGLError)(EGLint errorCode);
    EGLBoolean (*setLastVendor)(nvg_egl_vendor *vendor);
    nvg_egl_vendor *(*getVendorFromDisplay)(EGLDisplay dpy);
    nvg_egl_vendor *(*getVendorFromDevice)(EGLDeviceEXT dev);
    EGLBoolean (*setVendorForDevice)(EGLDeviceEXT dev, nvg_egl_vendor *vendor);
} nvg_egl_api_exports;

typedef struct nvg_egl_api_imports {               /* __EGLapiImports: what the vendor fills in */
    EGLDisplay (*getPlatformDisplay)(EGLenum platform, void *nativeDisplay, const EGLAttrib *attrib_list);
    EGLBoolean (*getSupportsAPI)(EGLenum api);
    const char *(*getVendorString)(int name);
    void *(*getProcAddress)(const char *procName);
    void *(*getDispatchAddress)(const char *procName);
    void (*setDispatchIndex)(const char *procName, int index);
    unsigned char (*isPatchSupported)(int type, int stubSize);
    unsigned char (*initiatePatch)(int type, int stubSize, void *lookupStubOffset);
    void (*releasePatch)(void);
    void (*patchThreadAttach)(void);
    EGLenum (*findNativeDisplayPlatform)(void *nativeDisplay);
} nvg_egl_api_imports;

typedef EGLBoolean (*nvg_egl_main_fn)(uint32_t version, const nvg_egl_api_exports *exports, nvg_egl_vendor *vendor,
                                      nvg_egl_api_imports *imports);
#endif
