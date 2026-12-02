#ifndef NVG_RM_REGISTER_H
#define NVG_RM_REGISTER_H
#include <stdint.h>
#define NVG_ESC_REGISTER_FD 201u
#define NVG_IOCTL_REGISTER_FD UINT64_C(0xc00446c9)
struct nvg_rm_register {int32_t ctl_fd;};
_Static_assert(sizeof(struct nvg_rm_register)==4,"Linux register fd ABI");
typedef int (*nvg_register_fn)(void *,uintptr_t,uint32_t);
#endif
