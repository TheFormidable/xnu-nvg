#ifndef NVG_THREAD_BRIDGE_H
#define NVG_THREAD_BRIDGE_H
#include <stdint.h>
#include <stddef.h>
int nvg_pthread_once(int32_t *,void (*)(void));
uint64_t nvg_pthread_self(void);
int nvg_pthread_create(uint64_t *,const void *,void *(*)(void *),void *);
int nvg_pthread_join(uint64_t,void **);
int nvg_pthread_detach(uint64_t);
int nvg_pthread_key_create(uint32_t *,void (*)(void *));
int nvg_pthread_key_delete(uint32_t);
int nvg_pthread_setspecific(uint32_t,const void *);
void *nvg_pthread_getspecific(uint32_t);
int nvg_pthread_attr_init(void *);
int nvg_pthread_attr_destroy(void *);
int nvg_pthread_attr_setstacksize(void *,size_t);
int nvg_pthread_equal(uint64_t,uint64_t);
int nvg_pthread_attr_getstacksize(const void *,size_t *);
int nvg_pthread_attr_getdetachstate(const void *,int *);
int nvg_pthread_attr_setdetachstate(void *,int);
_Noreturn void nvg_worker_pthread_exit(void *);
int nvg_worker_pthread_setname_np(uint64_t,const char *);
int nvg_worker_pthread_setaffinity_np(uint64_t,size_t,const void *);
int nvg_worker_pthread_getcpuclockid(uint64_t,int32_t *);
#endif
