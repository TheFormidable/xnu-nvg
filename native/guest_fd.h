#ifndef NVG_GUEST_FD_H
#define NVG_GUEST_FD_H
#include <stddef.h>
#include <stdint.h>
#include <sys/types.h>
#include "rm_version.h"
#include "rm_card.h"
#include "rm_register.h"
#include "rm_root.h"
#include "rm_hierarchy.h"
#include "rm_event.h"
/* Separate guest integer namespace. Never use a returned integer in host libc.
 * Integer operations return -1 and set Linux errno on failure. */
int nvg_guest_import(int host_fd,int cloexec);
int nvg_guest_open_control(const char *path,int flags);
/* /dev/nvidia-uvm (uvm_fd.h). nvg_guest_uvm_token: 0, EBADF, or ENOTTY for another kind. */
int nvg_guest_open_uvm(int flags);
int nvg_guest_set_data_dir(const char *dir);   /* where /usr/share/nvidia/NAME is read from */
const char *nvg_guest_data_path(const char *path,char *out,size_t cap);
int nvg_guest_uvm_token(int fd,uint32_t *token);
int nvg_guest_device_role(int);
int nvg_guest_dup(int fd,int minimum,int cloexec);
int nvg_guest_getfd(int fd);
int nvg_guest_setfd(int fd,int flags);
int nvg_guest_close(int fd);
/* POSIX predicate: 0 plus Linux errno on failure. */
int nvg_guest_isatty(int fd);
/* Host-only, terminal never-threaded worker cleanup; no further guest calls. */
int nvg_guest_worker_close_rm(void);
ssize_t nvg_guest_read(int fd,void *buf,size_t n);
ssize_t nvg_guest_write(int fd,const void *buf,size_t n);
int nvg_guest_caps(int fd,uint64_t *out);
int nvg_guest_empty(void);
int nvg_guest_fork_allowed(void);
/* Host-only pin: caller closes returned native duplicate, never exposes it to guest. */
int nvg_guest_pin_native(int fd);
/* Host-only, poll/select: readiness pin (HOST and eventfd); see guest_fd.c. */
int nvg_guest_pin_ready(int fd,int *write_full);
/* Linux eventfd(2) with its own counter (guest_fd.c EVENT). */
int nvg_guest_eventfd(unsigned initval,int flags);
/* Linux timerfd (the eventfd counter fed by a timer thread) and POSIX shared memory objects as files. */
int nvg_guest_timerfd_create(int clockid,int flags);
int nvg_guest_timerfd_settime(int fd,int flags,const void *nv,void *old);
int nvg_guest_shm_open(const char *name,int oflag,unsigned mode);
int nvg_guest_shm_unlink(const char *name);
/* Internal worker snapshot. Native copies are CLOEXEC and above every
 * guest fd/action target. Caller closes every nonnegative pin. */
#define NVG_SPAWN_FD_LIMIT 1024
struct nvg_spawn_fd {int native,cloexec,virtual_fd;};
int nvg_guest_spawn_snapshot(struct nvg_spawn_fd *,int);
int nvg_guest_open(const char *,int,unsigned);
int nvg_guest_openat(int,const char *,int,unsigned);
int nvg_guest_dup2(int,int);
int nvg_guest_pipe2(int [2],int);
int64_t nvg_guest_lseek(int,int64_t,int);
int nvg_guest_ftruncate(int,int64_t);
int nvg_worker_lockf(int,int,int64_t);
int nvg_worker_fallocate64(int,int,int64_t,int64_t);
int nvg_worker_posix_fallocate(int,int64_t,int64_t);
int nvg_guest_fcntl(int,int,int);
int nvg_guest_lock(int fd,int cmd,void *linux_flock);
int nvg_guest_claim_native(int);
int nvg_guest_release_claim(int,int);
/* Internal import restricted to native socket descriptors. */
int nvg_guest_import_socket(int,int);
/* Stage 149: socket extras (guest_fd.c). */
#define NVG_SOCK_SEQPACKET 1u
int nvg_guest_import_socket_flags(int,int,unsigned);
int nvg_guest_sock_acquire(int,unsigned *);
void nvg_guest_sock_release(int);
void nvg_guest_sock_lock(int,int,int);
int nvg_guest_sock_bound(int,const char *,int);
void nvg_guest_seq_io_hook(ssize_t (*)(int,void*,size_t,int));
int nvg_guest_install_stdio_fd(int,int);
int nvg_guest_version(int,struct nvg_rm_version *);
int nvg_guest_ioctl_abi(int,unsigned long,...);
int nvg_guest_card(int,struct nvg_rm_card *,size_t);
/* NV_ESC_WAIT_OPEN_COMPLETE (0xda) on /dev/nvidiactl or /dev/nvidiaN: {int rc; uint32_t adapterStatus} */
struct nvg_wait_open {int32_t rc;uint32_t adapter_status;};
#define NVG_IOCTL_WAIT_OPEN_COMPLETE UINT64_C(0xc00846da)
int nvg_guest_wait_open(int,struct nvg_wait_open *);
/* Host-only diagnostic, not an ELF import. */
int nvg_guest_nvrm_index(int,uint32_t *);
int nvg_guest_register(int,const struct nvg_rm_register *);
int nvg_guest_numa_info(int,struct nvg_numa_info *);
int nvg_guest_os_event(int,int,struct nvg_os_event *);
int nvg_guest_alloc_event(int,struct nvg_rm_alloc *,uint64_t);
int nvg_guest_event_poll(const int *,const int16_t *,int16_t *,size_t,int);
int nvg_guest_root_alloc(int,struct nvg_rm_alloc *);
int nvg_guest_generic_alloc(int,struct nvg_rm_alloc *);
int nvg_guest_context_dma39(int,struct nvg_context_dma39 *);
int nvg_guest_root_free(int,struct nvg_rm_free *);
int nvg_guest_heap(int,struct nvg_heap32 *);
int nvg_guest_alloc_register_memory(int,struct nvg_linux_alloc_mem *);
int nvg_guest_alloc_system_memory(int,struct nvg_linux_alloc_mem *);
int nvg_guest_alloc_os_descriptor(int,struct nvg_linux_alloc_mem *);
int nvg_guest_map_prepare(int,struct nvg_linux_map_mem *);
int nvg_guest_map_claim(int,size_t,int,int,int64_t,uint64_t *);
/* MAP_SHARED|MAP_FIXED at a guest address (a range the guest holds): only for a NVG_MAP_FIXED_CUDA_FLAGS mapping */
int nvg_guest_map_claim_fixed(int,size_t,int,uint64_t,int64_t);
int nvg_guest_map_update(int,struct nvg_linux_update_map *);
int nvg_guest_map_unmap(int,struct nvg_linux_unmap_mem *);
int nvg_guest_map_munmap(uint64_t,size_t);
int nvg_guest_attach_gpus_fd(int,const struct nvg_attach_fd *);
int nvg_guest_va_dup(int,struct nvg_dup55 *);
int nvg_guest_rm_share(int,struct nvg_share57 *);
int nvg_guest_gpu_info(int,struct nvg_rm_control *);
#include "rm_map.h"
int nvg_guest_memory_roundtrip(int,uint32_t,struct nvg_map_result *);
int nvg_guest_memory_zero(int,uint32_t,struct nvg_map_result *);
int nvg_guest_notifier_read(int,struct nvg_notifier_result *);
int nvg_guest_userd_read(int,uint32_t *);
int nvg_guest_usermode_probe(int,struct nvg_map_result *);
int nvg_guest_packet_probe(int,struct nvg_map_result *);
int nvg_guest_submit_probe(int,struct nvg_submit_result *);
int nvg_guest_submit_series(int,struct nvg_submit_result *);
int nvg_guest_submit_stress(int,struct nvg_submit_result *);
int nvg_guest_submit_wrap(int,struct nvg_submit_result *);
int nvg_guest_submit_copy(int,struct nvg_submit_result *);
int nvg_guest_submit_vram(int,struct nvg_submit_result *);
#include "rm_dma.h"
int nvg_guest_dma_map(int,struct nvg_dma_map *);
int nvg_guest_dma_unmap(int,struct nvg_dma_unmap *);
int nvg_guest_surface_token(uint32_t,uint32_t,uint64_t);
int nvg_guest_surface_dirty(uint32_t,uint32_t,uint32_t,uint32_t *);
int nvg_guest_surface_refresh(uint32_t,uint32_t,uint64_t,uint32_t *,uint32_t *);
#endif
