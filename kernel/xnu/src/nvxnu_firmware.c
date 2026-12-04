/*
 * XNU layer for NVIDIA's RM (K0e): GSP firmware and microcode files. Linux: kernel-open/nvidia/nv.c
 * (request_firmware). The file name comes from NVIDIA's own nv-firmware.h, which leaves the naming to the platform.
 *
 * Linux reads /lib/firmware/nvidia/<version>/<name>.bin. A kext ships such files in its bundle's Resources and asks
 * for them by name (the XNU side uses OSKextRequestResource). The firmware itself is NVIDIA's, from the driver package
 * of the same version (620.70.06); this repository does not carry it.
 */
#define NV_FIRMWARE_FOR_NAME(name) name ".bin"  /* before nv.h, which includes nv-firmware.h */
#include "os-interface.h"
#include "nv.h"
#include "nv-firmware.h"
#include "nvxnu_internal.h"


const void *NV_API_CALL nv_get_firmware(nv_state_t *nv, nv_firmware_type_t fw_type,
                                        nv_firmware_chip_family_t fw_chip_family, const void **fw_buf, NvU32 *fw_size)
{
    const char *name = nv_firmware_for_chip_family(fw_type, fw_chip_family);
    const void *data = NULL;
    unsigned int size = 0;
    void *h = NULL;

    (void)nv;
    if (name[0] == 0)
        return NULL;
    if (!nvxnu_may_sleep()) {  /* request_firmware sleeps; the RM only asks from thread context */
        nv_printf(NV_DBG_ERRORS, "NVRM: firmware %s requested from atomic context\n", name);
        return NULL;
    }
    if (nvxnu_kpi_firmware_load(name, &data, &size, &h) != 0) {
        nv_printf(NV_DBG_ERRORS, "NVRM: firmware %s not found in the kext's resources\n", name);
        return NULL;
    }
    *fw_buf = data;
    *fw_size = size;
    return h;
}

void NV_API_CALL nv_put_firmware(const void *fw_handle)
{
    if (fw_handle != NULL)
        nvxnu_kpi_firmware_release((void *)fw_handle);
}
