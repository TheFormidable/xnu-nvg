// SPDX-License-Identifier: Apache-2.0
// NVGAccelerator, fase A2: when NVGA may attach. Mac SDK only (the host check compiles NVGAccelerator.cpp alone).
//
// NVGA matches the NVIDIA display function in the IOAccelerator match category (Info.plist), and probe() accepts it
// only if all of these hold, so that on the normal boot and on any boot without NVGRM it never attaches:
//   1. boot-arg nvga=1 (opt-in; the K1 USB entry adds it, the internal disk never does). The kext itself sits in the
//      auxiliary KC, which every boot sees (Info.plist.in), so this gate is what keeps the normal boot unaffected;
//   2. the running build is the one the family layer was generated for (kern.osversion == NVGA_IOFAM_BUILD): the
//      vtable table is per build, and a different build must regenerate it (tools/iofam_contract.py) first;
//   3. XnuNvgRM (NVGRM, K1) is attached to the same PCI function.
// Even then A2's start() does not start the family: the slots refuse until A3 connects them, so start() reports and
// returns false. Nothing is claimed to work.
#include "NVGAccelerator.h"
#include <IOKit/IOLib.h>
#include <sys/sysctl.h>
#include <string.h>

extern "C" boolean_t PE_parse_boot_argn(const char *arg_string, void *arg_ptr, int max_arg);

static bool nvga_build_matches(char *seen, size_t len)
{
    size_t n = len;
    if (sysctlbyname("kern.osversion", seen, &n, nullptr, 0) != 0)
        return false;
    seen[len - 1] = 0;
    return strcmp(seen, NVGA_IOFAM_BUILD) == 0;
}

static bool nvga_has_rm(IOService *provider)
{
    bool found = false;
    OSIterator *it = provider->getChildIterator(gIOServicePlane);
    if (!it)
        return false;
    while (OSObject *o = it->getNextObject()) {
        IOService *s = OSDynamicCast(IOService, o);
        if (s && s->metaCast("XnuNvgRM") && !s->isInactive()) {
            found = true;
            break;
        }
    }
    it->release();
    return found;
}

IOService *NVGAccelerator::probe(IOService *provider, SInt32 *score)
{
    int on = 0;
    char build[32] = {0};
    if (!PE_parse_boot_argn("nvga", &on, sizeof(on)) || on != 1)
        return nullptr;
    if (!nvga_build_matches(build, sizeof(build))) {
        IOLog("NVGA: macOS %s no es la build de la tabla (%s); regenerar la capa de la familia\n", build,
              NVGA_IOFAM_BUILD);
        return nullptr;
    }
    if (!nvga_has_rm(provider)) {
        IOLog("NVGA: XnuNvgRM no está sobre este dispositivo; NVGA no se adjunta\n");
        return nullptr;
    }
    return IOGraphicsAccelerator2::probe(provider, score);
}

bool NVGAccelerator::start(IOService *provider)
{
    IOLog("NVGA: A2 (build %s): capa de la familia compilada; las ranuras aún no están conectadas a NVGRM; no se "
          "arranca (A3)\n", NVGA_IOFAM_BUILD);
    (void) provider;
    return false;
}

void NVGAccelerator::stop(IOService *provider)
{
    IOGraphicsAccelerator2::stop(provider);
}
