/* Linux x86-64 libc syscall() entry, NOT a native kernel forwarding layer.
 * Only reviewed numbers are dispatched; unknown calls return Linux ENOSYS.
 * Arguments are integer/pointer register slots under x86-64 SysV ABI. */
#include "guest_fd.h"
#include "system_bridge.h"
#include "signal_bridge.h"
#include <stdarg.h>
#include <stdint.h>
#include <unistd.h>
#include <errno.h>
#include <stdio.h>
#include <stdatomic.h>
#include "io_trace.h"
NVG_IO_ENABLE(nvg_syscall_trace_enable)
int *nvg_errno_location(void);
int nvg_clock_gettime(int,void*);
int nvg_gettimeofday(void*,void*);
int nvg_guest_ioctl_abi(int,unsigned long,...);
int nvg_sched_yield(void);
int nvg_nanosleep(const void*,void*);
static atomic_uint unknown;
unsigned nvg_worker_syscall_unknown_count(void){return atomic_load_explicit(&unknown,memory_order_relaxed);}
long nvg_worker_syscall(long nr,...){
    va_list ap;va_start(ap,nr);long rc=-1;
#define ARG() va_arg(ap,unsigned long)
    switch(nr){
        case 0:{int fd=(int)ARG();void *p=(void*)ARG();size_t n=ARG();rc=nvg_guest_read(fd,p,n);break;}
        case 1:{int fd=(int)ARG();const void *p=(const void*)ARG();size_t n=ARG();rc=nvg_guest_write(fd,p,n);break;}
        case 3:rc=nvg_guest_close((int)ARG());break;
        case 8:{int fd=(int)ARG();int64_t off=(int64_t)ARG();int whence=(int)ARG();rc=nvg_guest_lseek(fd,off,whence);break;}
        case 16:{int fd=(int)ARG();unsigned long req=ARG();void *p=(void*)ARG();rc=nvg_guest_ioctl_abi(fd,req,p);break;}
        case 24:rc=nvg_sched_yield();break;
        case 35:{const void *req=(const void*)ARG();void *rem=(void*)ARG();rc=nvg_nanosleep(req,rem);break;}
        case 39:rc=getpid();break;
        case 63:rc=nvg_uname((struct nvg_utsname*)ARG());break;
        case 96:{void *tv=(void*)ARG();void *tz=(void*)ARG();rc=nvg_gettimeofday(tv,tz);break;}
        case 102:rc=getuid();break;
        case 104:rc=getgid();break;
        case 107:rc=geteuid();break;
        case 108:rc=getegid();break;
        case 110:rc=getppid();break;
        case 228:{int id=(int)ARG();void *p=(void*)ARG();rc=nvg_clock_gettime(id,p);break;}
        case 319:{
            /* memfd_create: do not dereference an unvalidated guest name
             * or emulate sealing with an ordinary file. Capture flags. */
            unsigned long name=ARG();unsigned long flags=ARG();int saved=errno;
            fprintf(stderr,"NVG_MEMFD_INPUT diagnostic_only=1 name_present=%u flags=0x%lx\n",!!name,flags);errno=saved;
            atomic_fetch_add_explicit(&unknown,1,memory_order_relaxed);
            *nvg_errno_location()=38;break;
        }
        default:{
            unsigned n=atomic_fetch_add_explicit(&unknown,1,memory_order_relaxed);
            if(n<32){int saved=errno;fprintf(stderr,"NVG_SYSCALL_UNSUPPORTED nr=%ld\n",nr);errno=saved;}
            *nvg_errno_location()=38;break;
        }
    }
#undef ARG
    va_end(ap);nvg_io_log("syscall",NULL,0,rc,*nvg_errno_location(),(unsigned long)nr);return rc;
}
