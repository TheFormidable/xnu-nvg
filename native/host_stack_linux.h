/* The Linux build of the runtime is for the host tests only (the runtime itself runs on macOS). Darwin's
 * pthread_get_stackaddr_np/pthread_get_stacksize_np have no glibc spelling; this gives the same bounds of the calling
 * thread's stack from glibc's pthread_getattr_np, or [0,0) when glibc cannot say, so a frame walk then reads nothing. */
#ifndef NVG_HOST_STACK_LINUX_H
#define NVG_HOST_STACK_LINUX_H
#ifndef __APPLE__
#include <pthread.h>
#include <stdint.h>
extern int pthread_getattr_np(pthread_t, pthread_attr_t *);
extern int pthread_attr_getstack(const pthread_attr_t *, void **, size_t *);
static inline void nvg_linux_stack(pthread_t t, uintptr_t *bottom, uintptr_t *top) {
    pthread_attr_t a; void *base = 0; size_t n = 0;
    *bottom = *top = 0;
    if (pthread_getattr_np(t, &a)) return;
    if (!pthread_attr_getstack(&a, &base, &n)) { *bottom = (uintptr_t)base; *top = (uintptr_t)base + n; }
    pthread_attr_destroy(&a);
}
#endif
#endif
