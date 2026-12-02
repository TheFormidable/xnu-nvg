#ifndef NVG_GUEST_FD_H
#define NVG_GUEST_FD_H
#include <stddef.h>
#include <stdint.h>
#include <sys/types.h>
/* Separate guest integer namespace. Never use a returned integer in host libc.
 * Integer operations return -1 and set Linux errno on failure. */
int nvg_guest_import(int host_fd,int cloexec);
int nvg_guest_open_control(const char *path,int flags);
int nvg_guest_dup(int fd,int minimum,int cloexec);
int nvg_guest_getfd(int fd);
int nvg_guest_setfd(int fd,int flags);
int nvg_guest_close(int fd);
ssize_t nvg_guest_read(int fd,void *buf,size_t n);
ssize_t nvg_guest_write(int fd,const void *buf,size_t n);
int nvg_guest_caps(int fd,uint64_t *out);
int nvg_guest_empty(void);
#endif
