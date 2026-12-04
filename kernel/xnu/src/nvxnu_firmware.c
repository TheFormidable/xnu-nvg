/*
 * XNU layer for NVIDIA's RM: GSP firmware and microcode files. Linux: kernel-open/nvidia/nv.c (request_firmware). The
 * file name comes from NVIDIA's own nv-firmware.h, which leaves the naming to the platform.
 *
 * K1 (D-K20). Linux reads /lib/firmware/nvidia/<version>/<name>.bin. K0e asked for the files as kext resources
 * (OSKextRequestResource), but a kext that OpenCore injects has no bundle on disk for the kext daemon to read them
 * from, and gsp_ga10x.bin plus ucodes_ga10x.bin are 74 MB together. So the files are read from one fixed directory on
 * disk, NVXNU_FW_DIR, the way Linux reads its firmware directory:
 *   - only the four files NVIDIA's 620.70.06 Linux package ships (firmware/ in NVIDIA-Linux-x86_64-620.70.06.run,
 *     sha256 29118e3a...afd4b1), each checked for its exact size and SHA-1 before the RM sees a byte of it. The GPU
 *     checks the signature of what it boots itself; this check only makes sure the file on disk is NVIDIA's file of
 *     this version and not a partial copy, another version or anything else;
 *   - any other name the RM asks for (gsp_log_*, bindata_image) is not shipped by that package, so the answer is "no
 *     file", as request_firmware gives on Linux, without touching the disk;
 *   - the RM asks while it initialises the adapter, which in K1 happens on the first open of the GPU from a process,
 *     after every volume is mounted (D-K21). The XNU side reads on a kernel thread of its own, with the kernel's
 *     credentials, so a sandboxed caller cannot make the read fail.
 * The files are NVIDIA's; this repository does not carry them. kernel/k1/install_firmware.sh puts them in place from
 * NVIDIA's package and checks the same sizes and digests.
 */
#define NV_FIRMWARE_FOR_NAME(name) name ".bin"  /* before nv.h, which includes nv-firmware.h */
#include "os-interface.h"
#include "nv.h"
#include "nv-firmware.h"
#include "nvxnu_internal.h"
#include "nvxnu_state.h"

/* What NVIDIA's 620.70.06 package ships under firmware/ (measured from the .run, 2026-12-04). */
static const struct nvxnu_fw_file nvxnu_fw_files[] = {
    { "gsp_ga10x.bin",    18266264u, "6af82922e1a09b7dc4a8ce4c321fbb9d2f81894b" },
    { "gsp_tu10x.bin",    16692112u, "e16ff38dd2f9db6958b02dea4582dc5dff9b21cc" },
    { "ucodes_ga10x.bin", 56128512u, "62e74fcdd2c22765993a36a796cec536eb2eed4b" },
    { "ucodes_tu10x.bin", 12532480u, "5ccef0d210a2cdc1f1a1becb3ff50dbad19c332b" },
};

const struct nvxnu_fw_file *nvxnu_fw_lookup(const char *name)
{
    unsigned int i;

    for (i = 0; i < sizeof(nvxnu_fw_files) / sizeof(nvxnu_fw_files[0]); i++)
        if (os_string_compare(name, nvxnu_fw_files[i].name) == 0)
            return &nvxnu_fw_files[i];
    return NULL;
}

/* 1 when data is exactly the file NVIDIA shipped under that name. */
int nvxnu_fw_matches(const struct nvxnu_fw_file *f, const void *data, unsigned int size)
{
    static const char hex[] = "0123456789abcdef";
    unsigned char digest[20];
    unsigned int i;

    if (f == NULL || data == NULL || size != f->size)
        return 0;
    nvxnu_kpi_sha1(data, size, digest);
    for (i = 0; i < 20; i++)
        if (f->sha1[2 * i] != hex[digest[i] >> 4] || f->sha1[2 * i + 1] != hex[digest[i] & 15])
            return 0;
    return 1;
}

const void *NV_API_CALL nv_get_firmware(nv_state_t *nv, nv_firmware_type_t fw_type,
                                        nv_firmware_chip_family_t fw_chip_family, const void **fw_buf, NvU32 *fw_size)
{
    const char *name = nv_firmware_for_chip_family(fw_type, fw_chip_family);
    const struct nvxnu_fw_file *f;
    char path[160];
    const void *data = NULL;
    unsigned int size = 0;
    void *h = NULL;
    int err;

    if (name[0] == 0)
        return NULL;
    if (!nvxnu_may_sleep()) {  /* request_firmware sleeps; the RM only asks from thread context */
        nv_printf(NV_DBG_ERRORS, "NVRM: firmware %s requested from atomic context\n", name);
        return NULL;
    }
    f = nvxnu_fw_lookup(name);
    if (f == NULL) {  /* not in NVIDIA's package: Linux's request_firmware finds no file either */
        nv_printf(NV_DBG_INFO, "NVRM: firmware %s is not part of NVIDIA's 620.70.06 package\n", name);
        return NULL;
    }
    if (os_snprintf(path, sizeof(path), "%s%s", NVXNU_FW_DIR, name) >= (int)sizeof(path))
        return NULL;
    nvxnu_kpi_crumb("fw-read", (long long)f->size);
    err = nvxnu_kpi_file_read(path, f->size, &data, &size, &h);
    if (err != 0) {
        nv_printf(NV_DBG_ERRORS, "NVRM: firmware %s: cannot read %s (errno %d)\n", name, path, err);
        nvxnu_kpi_crumb("fw-missing", err);
        return NULL;
    }
    if (!nvxnu_fw_matches(f, data, size)) {
        nv_printf(NV_DBG_ERRORS, "NVRM: firmware %s: %u bytes on disk are not NVIDIA's 620.70.06 file (%u bytes, "
                  "sha1 %s); refusing it\n", name, size, f->size, f->sha1);
        nvxnu_kpi_file_release(h);
        nvxnu_kpi_crumb("fw-mismatch", (long long)size);
        return NULL;
    }
    nv_printf(NV_DBG_INFO, "NVRM: firmware %s: %u bytes, NVIDIA 620.70.06\n", name, size);
    nvxnu_kpi_crumb("fw-ok", (long long)size);
    /* RmFetchGspRmImages asks for the GSP image, then the ucodes; with both, the start goes on to boot the GSP-RM. */
    if (nv != NULL && fw_type == NV_FIRMWARE_TYPE_UCODES)
        ((nvxnu_gpu_t *)nv)->gsp_fw_given = NV_TRUE;  /* nv_state_t is nvxnu_gpu_t's first member */
    *fw_buf = data;
    *fw_size = size;
    return h;
}

void NV_API_CALL nv_put_firmware(const void *fw_handle)
{
    if (fw_handle != NULL)
        nvxnu_kpi_file_release((void *)fw_handle);
}
