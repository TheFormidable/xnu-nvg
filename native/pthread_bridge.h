#ifndef NVG_PTHREAD_BRIDGE_H
#define NVG_PTHREAD_BRIDGE_H
#include <stdint.h>
/* Guest Linux x86-64 mutex = 40 bytes; attr = 4 bytes. Native objects stay out of guest storage. */
int nvg_pthread_mutex_init(void *, const void *);
int nvg_pthread_mutex_destroy(void *);
int nvg_pthread_mutex_lock(void *);
int nvg_pthread_mutex_trylock(void *);
int nvg_pthread_mutex_unlock(void *);
int nvg_pthread_mutexattr_init(void *);
int nvg_pthread_mutexattr_destroy(void *);
int nvg_pthread_mutexattr_settype(void *,int);
int nvg_pthread_mutexattr_setprotocol(void *,int);

int nvg_pthread_condattr_init(void *);
int nvg_pthread_condattr_destroy(void *);
int nvg_pthread_condattr_setclock(void *,int);
int nvg_pthread_cond_init(void *,const void *);
int nvg_pthread_cond_destroy(void *);
int nvg_pthread_cond_wait(void *,void *);
int nvg_pthread_cond_timedwait(void *,void *,const int64_t *);
int nvg_pthread_cond_signal(void *);
int nvg_pthread_cond_broadcast(void *);
int nvg_pthread_rwlock_init(void *,const void *);
int nvg_pthread_rwlock_destroy(void *);
int nvg_pthread_rwlock_rdlock(void *);
int nvg_pthread_rwlock_wrlock(void *);
int nvg_pthread_rwlock_unlock(void *);
int nvg_pthread_mutexattr_gettype(const void *,int *);
int nvg_pthread_mutexattr_getprotocol(const void *,int *);
int nvg_pthread_mutexattr_getpshared(const void *,int *);
int nvg_pthread_mutexattr_setpshared(void *,int);
int nvg_pthread_condattr_getclock(const void *,int *);
int nvg_pthread_condattr_getpshared(const void *,int *);
int nvg_pthread_condattr_setpshared(void *,int);
int nvg_pthread_rwlock_tryrdlock(void *);
int nvg_pthread_rwlock_timedrdlock(void *,const int64_t *);
int nvg_pthread_rwlock_timedwrlock(void *,const int64_t *);
int nvg_pthread_rwlock_trywrlock(void *);
#endif
