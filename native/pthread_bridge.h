#ifndef NVG_PTHREAD_BRIDGE_H
#define NVG_PTHREAD_BRIDGE_H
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
#endif
