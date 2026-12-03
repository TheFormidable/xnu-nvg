#ifndef NVG_RM_EVENT_H
#define NVG_RM_EVENT_H
#include <stdint.h>
/* Linux NV_ESC_ALLOC_OS_EVENT / NV_ESC_FREE_OS_EVENT (nv_ioctl_alloc_os_event_t,
 * nv_ioctl_free_os_event_t): the RM client, its device, the event file's fd and
 * the RM status. The fd names an RM file description, so on Darwin it is the
 * Fable connection identity (selector 2), never a guest fd number. */
#define NVG_ESC_ALLOC_OS_EVENT 0xceu
#define NVG_ESC_FREE_OS_EVENT 0xcfu
#define NVG_IOCTL_ALLOC_OS_EVENT UINT64_C(0xc01046ce)
#define NVG_IOCTL_FREE_OS_EVENT UINT64_C(0xc01046cf)
struct nvg_os_event {uint32_t client,device,fd,status;};
_Static_assert(sizeof(struct nvg_os_event)==16,"nv_ioctl_alloc_os_event_t");
/* Escape 0xce/0xcf on the event file's own connection. */
typedef int (*nvg_os_event_fn)(void *,uintptr_t,uint32_t,struct nvg_os_event *);
/* Fable selector 6: in seen count and sleep bound (us, 0 = read only);
 * out bits 0..31 the connection's event count, 32..39 the reason. */
typedef int (*nvg_event_wait_fn)(void *,uintptr_t,uint32_t,uint32_t,uint64_t *);
#define NVG_EVENT_WAIT_MAX_US 100000u
#define NVG_POLLIN 1
#define NVG_POLLPRI 2
#endif
