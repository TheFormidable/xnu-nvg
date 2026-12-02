#ifndef NVG_VFD_H
#define NVG_VFD_H
#include <stdint.h>
/* Internal tokens, not Linux int file descriptors. Backend callbacks return
 * positive Linux errno on failure; caller owns backend context for registry lifetime. */
typedef uint64_t nvg_vfd;
struct nvg_vfd_ops {
    int (*open_control)(void *,uintptr_t *);
    int (*caps)(void *,uintptr_t,uint64_t *);
    void (*close)(void *,uintptr_t);
};
int nvg_vfd_init(const struct nvg_vfd_ops *,void *);
int nvg_vfd_open(const char *,int,nvg_vfd *);
int nvg_vfd_dup(nvg_vfd,nvg_vfd *);
int nvg_vfd_caps(nvg_vfd,uint64_t *);
int nvg_vfd_close(nvg_vfd);
int nvg_vfd_shutdown(void);
#endif
