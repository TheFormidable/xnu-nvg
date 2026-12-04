/*
 * XNU layer for NVIDIA's RM (K0e): RM capabilities. Linux: kernel-open/nvidia/nv-caps.c (behaviour observed).
 *
 * On Linux a capability is a procfs file (/proc/driver/nvidia/capabilities/...); a process proves it holds one by
 * passing an open fd of that file, which nv_cap_validate_and_dup_fd checks and duplicates. macOS has no procfs and
 * this layer exposes no capability files yet, so the tree exists (the RM builds it at start-up: MIG, IMEX, profiler)
 * but no descriptor can prove a capability: validation fails, and the RM answers NV_ERR_INSUFFICIENT_PERMISSIONS,
 * leaving only its administrator paths. How capabilities reach user space (an RMT selector) is K1 work.
 */
#include "os-interface.h"
#include "nv.h"
#include "nv-caps.h"
#include "nvxnu_internal.h"

struct nv_cap {
    struct nv_cap *parent;
    int            mode;
    char           name[64];
};

nv_cap_t *nvidia_caps_root = NULL;

static nv_cap_t *cap_new(nv_cap_t *parent, const char *name, int mode)
{
    nv_cap_t *c;

    if (name == NULL || os_alloc_mem((void **)&c, sizeof(*c)) != NV_OK)
        return NULL;
    c->parent = parent;
    c->mode = mode;
    os_string_copy(c->name, "");
    if (os_string_length(name) >= sizeof(c->name)) {
        os_free_mem(c);
        return NULL;
    }
    os_string_copy(c->name, name);
    return c;
}

nv_cap_t *NV_API_CALL os_nv_cap_create_dir_entry(nv_cap_t *parent_cap, const char *name, int mode)
{
    if (parent_cap == NULL)
        return NULL;
    return cap_new(parent_cap, name, mode);
}

nv_cap_t *NV_API_CALL os_nv_cap_create_file_entry(nv_cap_t *parent_cap, const char *name, int mode)
{
    if (parent_cap == NULL)
        return NULL;
    return cap_new(parent_cap, name, mode);
}

void NV_API_CALL os_nv_cap_destroy_entry(nv_cap_t *cap)
{
    if (cap != NULL)
        os_free_mem(cap);
}

int NV_API_CALL os_nv_cap_validate_and_dup_fd(const nv_cap_t *cap, int fd)
{
    (void)cap; (void)fd;
    return -1;
}

void NV_API_CALL os_nv_cap_close_fd(int fd)
{
    (void)fd;
}

/* The root, Linux's "driver/nvidia" (nv.c, at module load). */
int nvxnu_caps_init(void)
{
    if (nvidia_caps_root == NULL)
        nvidia_caps_root = cap_new(NULL, "driver/nvidia", 0555)  /* OS_RUGO | OS_XUGO */;
    return nvidia_caps_root != NULL ? 0 : -1;
}

void nvxnu_caps_fini(void)
{
    os_nv_cap_destroy_entry(nvidia_caps_root);
    nvidia_caps_root = NULL;
}
