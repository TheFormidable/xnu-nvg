#ifndef NVG_RM_EVENT_H
#define NVG_RM_EVENT_H
#include <stdint.h>
/* Linux NV_ESC_ALLOC_OS_EVENT / NV_ESC_FREE_OS_EVENT (nv_ioctl_alloc_os_event_t,
 * nv_ioctl_free_os_event_t): the RM client, its device, the event file's fd and
 * the RM status. The fd names an RM file description, so on Darwin it is the
 * reference-driver connection identity (selector 2), never a guest fd number. */
#define NVG_ESC_ALLOC_OS_EVENT 0xceu
#define NVG_ESC_FREE_OS_EVENT 0xcfu
#define NVG_IOCTL_ALLOC_OS_EVENT UINT64_C(0xc01046ce)
#define NVG_IOCTL_FREE_OS_EVENT UINT64_C(0xc01046cf)
struct nvg_os_event {uint32_t client,device,fd,status;};
_Static_assert(sizeof(struct nvg_os_event)==16,"nv_ioctl_alloc_os_event_t");
/* Escape 0xce/0xcf on the event file's own connection. */
typedef int (*nvg_os_event_fn)(void *,uintptr_t,uint32_t,struct nvg_os_event *);
/* reference-driver selector 6: in seen count and sleep bound (us, 0 = read only);
 * out bits 0..31 the connection's event count, 32..39 the reason. */
typedef int (*nvg_event_wait_fn)(void *,uintptr_t,uint32_t,uint32_t,uint64_t *);
#define NVG_EVENT_WAIT_MAX_US 100000u
/* NV01_EVENT_OS_EVENT with NV0005_ALLOC_PARAMETERS: parent client, source
 * resource (zero or the parent), class 0x79, notify index with NV01_EVENT_* flags and
 * data, which on Linux is the fd of an event file that holds an OS event for
 * the same client. On Darwin data is that file's reference-driver connection identity. */
#define NVG_RM_OS_EVENT 0x79u
/* NV01_EVENT (0x5) with hClass NV01_EVENT_OS_EVENT is the same object. */
#define NVG_RM_EVENT 0x5u
struct nvg_rm_event_params {uint32_t client,resource,cls,index;uint64_t data;};
_Static_assert(sizeof(struct nvg_rm_event_params)==24,"NV0005_ALLOC_PARAMETERS");
/* SUBDEVICE_SPECIFIC | WITHOUT_EVENT_DATA | NONSTALL_INTR (nvos.h). */
#define NVG_RM_EVENT_FLAGS 0x38000000u
#define NVG_RM_EVENT_INDEX_MAX 0x400u
/* NV2080_CTRL_CMD_EVENT_SET_NOTIFICATION: event (notify index), action
 * (0 disable, 1 single, 2 repeat), bNotifyState, info32, info16. */
#define NVG_EVENT_SET_NOTIFICATION 0x20800301u
struct nvg_event_set_notification {uint32_t event,action;uint8_t notify_state,pad[3];uint32_t info32;uint16_t info16,pad2;};
_Static_assert(sizeof(struct nvg_event_set_notification)==20,"NV2080_CTRL_EVENT_SET_NOTIFICATION_PARAMS");
/* NV2080_CTRL_CMD_EVENT_SET_TRIGGER_FIFO: notify the HOST non-stall event
 * list. hEvent 0 would notify every client's HOST events on the GPU, so only
 * an owned, named event is forwarded (translated to its native handle). */
#define NVG_EVENT_SET_TRIGGER_FIFO 0x20800308u
#define NVG_POLLIN 1
#define NVG_POLLPRI 2
#endif
