/* Explicit standalone hardware probe; only NVRM type 0 and selector 7. */
#include "vfd.h"
#include "guest_fd.h"
#include <IOKit/IOKitLib.h>
#include <mach/mach.h>
#include <inttypes.h>
#include <stdio.h>
#include <unistd.h>
struct state {unsigned opened,closed;};
static int op(void *p,uintptr_t *out){
    struct state *s=p;
    CFMutableDictionaryRef match=IOServiceMatching("NVRM");
    if(!match)return 12;
    io_iterator_t it=IO_OBJECT_NULL;
    kern_return_t kr=IOServiceGetMatchingServices(kIOMainPortDefault,match,&it);
    if(kr!=KERN_SUCCESS)return 19;
    io_service_t svc=IOIteratorNext(it),extra=IOIteratorNext(it);
    IOObjectRelease(it);
    if(extra)IOObjectRelease(extra);
    if(!svc||extra){if(svc)IOObjectRelease(svc);return 19;}
    io_connect_t conn=IO_OBJECT_NULL;
    kr=IOServiceOpen(svc,mach_task_self(),0,&conn);
    IOObjectRelease(svc);
    if(kr!=KERN_SUCCESS){fprintf(stderr,"NVRM open error=0x%x\n",(unsigned)kr);return 13;}
    *out=conn;s->opened++;return 0;
}
static int caps(void *p,uintptr_t cookie,uint64_t *out){
    (void)p;uint32_t count=1;
    kern_return_t kr=IOConnectCallScalarMethod((io_connect_t)cookie,7,NULL,0,out,&count);
    if(kr!=KERN_SUCCESS||count!=1){fprintf(stderr,"NVRM caps error=0x%x count=%u\n",(unsigned)kr,count);return 5;}
    return 0;
}
static void cl(void *p,uintptr_t cookie){
    struct state *s=p;
    kern_return_t kr=IOServiceClose((io_connect_t)cookie);
    if(kr==KERN_SUCCESS)s->closed++;
    else fprintf(stderr,"NVRM close error=0x%x\n",(unsigned)kr);
}
int *nvg_errno_location(void);
int main(void){
    if(geteuid()==0){fputs("Do not run as root.\n",stderr);return 2;}
    struct state s={0};struct nvg_vfd_ops ops={op,caps,cl};
    int a=-1,b=-1,p[2]={-1,-1},rd=-1,wr=-1;uint64_t first=0,second=0;int rc=0;
    if((rc=nvg_vfd_init(&ops,&s)))goto done;
    if(pipe(p)){rc=5;goto done;}
    rd=nvg_guest_import(p[0],0);wr=nvg_guest_import(p[1],1);
    if(rd<0||wr<0){rc=*nvg_errno_location();goto done;}
    close(p[0]);close(p[1]);p[0]=p[1]=-1;
    a=nvg_guest_open_control("/dev/nvidiactl",2);
    if(a<0){rc=*nvg_errno_location();goto done;}
    if(nvg_guest_caps(a,&first)){rc=*nvg_errno_location();goto done;}
    char byte=0;
    if(nvg_guest_read(a,&byte,1)!=-1||*nvg_errno_location()!=95||
       nvg_guest_write(wr,"x",1)!=1||nvg_guest_read(rd,&byte,1)!=1||byte!='x'){
        rc=5;goto done;
    }
    b=nvg_guest_dup(a,3,1);
    if(b<0){rc=*nvg_errno_location();goto done;}
    if(nvg_guest_close(a)){rc=*nvg_errno_location();goto done;}
    a=-1;
    if(s.closed){rc=5;goto done;}
    if(nvg_guest_caps(b,&second)){rc=*nvg_errno_location();goto done;}
    if(first!=second||nvg_guest_getfd(b)!=1)rc=5;
done:
    if(a>=0&&nvg_guest_close(a))rc=5;
    if(b>=0&&nvg_guest_close(b))rc=5;
    if(rd>=0&&nvg_guest_close(rd))rc=5;
    if(wr>=0&&nvg_guest_close(wr))rc=5;
    if(p[0]>=0)close(p[0]);
    if(p[1]>=0)close(p[1]);
    if(!nvg_guest_empty()||nvg_vfd_shutdown())rc=5;
    if(s.opened!=1||s.closed!=1)rc=5;
    printf("NVRM_GUEST_FD_PROBE %s caps=0x%" PRIx64 " opened=%u closed=%u error=%d gpu_execution=false\n",
           rc?"REFUSED":"PASS",first,s.opened,s.closed,rc);
    return rc?2:0;
}
