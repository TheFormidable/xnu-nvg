#ifndef NVG_SEM_BRIDGE_H
#define NVG_SEM_BRIDGE_H
#include <stdint.h>
struct nvg_sem_timespec {int64_t sec,nsec;};
_Static_assert(sizeof(struct nvg_sem_timespec)==16,"Linux timespec");
int nvg_sem_init(void *,int,unsigned);
int nvg_sem_destroy(void *);
int nvg_sem_post(void *);
int nvg_sem_wait(void *);
int nvg_sem_trywait(void *);
int nvg_sem_timedwait(void *,const struct nvg_sem_timespec *);
int nvg_sem_getvalue(void *,int *);
/* Host diagnostic only; never an ELF import. */
int nvg_sem_waiters(void *);
#endif
