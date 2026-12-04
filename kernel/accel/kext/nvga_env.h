// SPDX-License-Identifier: Apache-2.0
// NVGAccelerator build environment: the macOS SDK on the Mac, or the cloud's host stubs (-DNVGA_HOST_STUBS=1), where
// the kext's translation units are compiled only to check their vtables (tools/check_vtable_obj.py), never run.
#pragma once
#include "gen/iofam2_25G342.h"

#if NVGA_HOST_STUBS
extern "C" void IOLog(const char *, ...) __attribute__((format(printf, 1, 2)));
#define OSDefineMetaClassAndStructors(c, s) \
    c::c(const OSMetaClass *m) : s(m) {} \
    c::~c() {} \
    const OSMetaClass *c::getMetaClass() const { return nullptr; }
#define OSTypeAlloc(c) ((c *) nullptr)
#else
#include <IOKit/IOLib.h>
#endif

// One log line per method and boot: an A2 slot that the family reaches before A3 implements it is a finding, and a
// loud one, but must not flood the log.
#define NVGA_NOT_YET(what) do { \
        static bool _nvga_said; \
        if (!_nvga_said) { _nvga_said = true; IOLog("NVGA: %s: sin implementar en A2 (A3+); se rechaza\n", what); } \
    } while (0)
